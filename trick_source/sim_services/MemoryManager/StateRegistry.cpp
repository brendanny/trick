#include "StateRegistry.hh"

#include <cstdlib>
#include <cstring>

namespace Trick
{
    StateRegistry::Record::~Record()
    {
        std::free(name);
        std::free(user_type_name);
    }

    StateRegistry::~StateRegistry()
    {
        for (auto& entry : by_address)
        {
            delete static_cast<Record*>(entry.second);
        }
    }

    std::unique_ptr<StateRegistry::Record> StateRegistry::make_record(const std::string& name, const char* type_name)
    {
        std::unique_ptr<Record> record(new (std::nothrow) Record);
        if (!record)
        {
            return nullptr;
        }
        if (!name.empty() && !(record->name = strdup(name.c_str())))
        {
            return nullptr;
        }
        if (type_name && !(record->user_type_name = strdup(type_name)))
        {
            return nullptr;
        }
        return record;
    }

    StateRegistry::Record* StateRegistry::named(const std::string& name) const
    {
        auto it = by_name.find(name);
        return it == by_name.end() ? nullptr : static_cast<Record*>(it->second);
    }

    StateRegistry::Record* StateRegistry::at(void* address) const
    {
        auto it = by_address.find(address);
        return it == by_address.end() ? nullptr : static_cast<Record*>(it->second);
    }

    StateRegistry::Record* StateRegistry::containing(void* address) const
    {
        // Descending keys find the closest base at or below the requested address.
        auto it = by_address.lower_bound(address);
        if (it == by_address.end())
        {
            return nullptr;
        }
        auto* record = static_cast<Record*>(it->second);
        std::less<void*> less;
        return less(address, record->start) || less(record->end, address) ? nullptr : record;
    }

    bool StateRegistry::bind(void* base, std::unique_ptr<Record>& record)
    try
    {
        auto guard  = lock();
        auto result = by_address.emplace(base, record.get());
        if (!result.second)
        {
            return false;
        }
        try
        {
            if (record->name && !by_name.emplace(record->name, record.get()).second)
            {
                by_address.erase(result.first);
                return false;
            }
        }
        catch (...)
        {
            by_address.erase(result.first);
            throw;
        }
        record->id         = record->stcl == TRICK_LOCAL ? next_local_id++ : next_extern_id++;
        record->generation = next_generation++;
        record.release();
        return true;
    }
    catch (const std::bad_alloc&)
    {
        return false;
    }

    std::unique_ptr<StateRegistry::Record> StateRegistry::detach_locked(Record* record)
    {
        if (record)
        {
            by_address.erase(static_cast<char*>(record->start) - record->sentinel_bytes);
            if (record->name)
            {
                by_name.erase(record->name);
            }
        }
        return std::unique_ptr<Record>(record);
    }

    std::unique_ptr<StateRegistry::Record> StateRegistry::detach(void* base)
    {
        auto guard = lock();
        return detach_locked(at(base));
    }

    std::unique_ptr<StateRegistry::Record> StateRegistry::detach(const std::string& name)
    {
        auto guard = lock();
        return detach_locked(named(name));
    }

    void StateRegistry::unname_locked(ALLOC_INFO& record)
    {
        if (record.name)
        {
            by_name.erase(record.name);
            std::free(record.name);
            record.name = nullptr;
        }
    }

    bool StateRegistry::rename(void* base, const char* name)
    {
        auto guard   = lock();
        auto* record = at(base);
        if (!record || !name || named(name))
        {
            return false;
        }
        std::unique_ptr<char, decltype(&std::free)> copy(strdup(name), &std::free);
        if (!copy)
        {
            return false;
        }
        by_name.emplace(name, record);
        unname_locked(*record);
        record->name       = copy.release();
        record->generation = next_generation++;
        return true;
    }

    bool StateRegistry::relocate_locked(Record& record, void* address, int count, int rank, const int* dims)
    try
    {
        if (!by_address.emplace(address, &record).second)
        {
            return false;
        }
        by_address.erase(record.start);
        record.start = address;
        record.end   = static_cast<char*>(address) + static_cast<std::size_t>(count) * record.size - 1;
        record.num   = count;
        for (int ii = 0; ii < rank; ++ii)
        {
            record.index[ii] = dims[ii];
        }
        record.generation = next_generation++;
        return true;
    }
    catch (const std::bad_alloc&)
    {
        return false;
    }

    void StateRegistry::invalidate_locked()
    {
        for (auto& entry : by_address)
        {
            static_cast<Record*>(entry.second)->generation = next_generation++;
        }
    }

    void StateRegistry::reset_local_ids()
    {
        auto guard    = lock();
        next_local_id = first_local_id;
        invalidate_locked();
    }
}
