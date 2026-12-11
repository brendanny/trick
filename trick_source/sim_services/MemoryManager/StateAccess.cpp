#include "trick/MemoryManager.hh"

#include "StateRegistry.hh"

#include "trick/StateAccess.hh"

#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>
#include <string_view>
#include <type_traits>

namespace
{
    using Trick::StateResult;
    using Trick::StateStatus;

    // Only paths whose offsets depend exclusively on the schema can be
    // prepared without touching live state. Never follow a pointer here.
    StateStatus resolve(const ALLOC_INFO& root, std::string_view path, int permission, std::size_t& offset,
                        TRICK_TYPE& type)
    {
        if (root.size <= 0 || root.num <= 0 || root.num_index < 0 || root.num_index > TRICK_MAX_INDEX
            || static_cast<std::size_t>(root.num) > std::numeric_limits<std::size_t>::max() / root.size)
        {
            return StateStatus::unsupported;
        }

        // Named roots have the same permissions as make_reference_attr().
        ATTRIBUTES top {};
        top.type      = root.type;
        top.size      = root.size;
        top.attr      = root.attr;
        top.num_index = root.num_index;
        top.io        = TRICK_VAR_INPUT | TRICK_VAR_OUTPUT;
        for (int i = 0; i < root.num_index; ++i)
        {
            top.index[i].size = root.index[i];
        }

        const ATTRIBUTES* field = &top;
        std::size_t available   = static_cast<std::size_t>(root.num) * root.size;
        for (;;)
        {
            if (!(field->io & permission))
            {
                return StateStatus::denied;
            }
            // C++ references and static members can escape this allocation.
            if ((field->mods & 3) || field->offset < 0 || field->size <= 0 || field->num_index < 0
                || field->num_index > TRICK_MAX_INDEX || static_cast<std::size_t>(field->offset) > available)
            {
                return StateStatus::unsupported;
            }
            offset    += field->offset;
            available -= field->offset;

            const std::size_t size = field->size;
            std::size_t element    = 0;
            for (int dim = 0; dim < field->num_index; ++dim)
            {
                const int extent = field->index[dim].size;
                if (extent <= 0)
                {
                    return StateStatus::unsupported;
                }
                if (path.empty() || path.front() != '[')
                {
                    return StateStatus::invalid_path;
                }
                const char* end = path.data() + path.size();
                std::size_t index;
                const auto parsed = std::from_chars(path.data() + 1, end, index);
                if (parsed.ec != std::errc {} || parsed.ptr == end || *parsed.ptr != ']')
                {
                    return StateStatus::invalid_path;
                }
                if (index >= static_cast<std::size_t>(extent)
                    || element > (std::numeric_limits<std::size_t>::max() - index) / extent)
                {
                    return StateStatus::out_of_range;
                }
                element = element * extent + index;
                path.remove_prefix(parsed.ptr + 1 - path.data());
            }
            if (element >= available / size)
            {
                return StateStatus::out_of_range;
            }
            offset    += element * size;
            available  = size;

            if (path.empty())
            {
                type = field->type;
                switch (type)
                {
                case TRICK_DOUBLE:
                    return size == sizeof(double) ? StateStatus::ok : StateStatus::unsupported;
                case TRICK_FLOAT:
                    return size == sizeof(float) ? StateStatus::ok : StateStatus::unsupported;
                case TRICK_INTEGER:
                    return size == sizeof(int) ? StateStatus::ok : StateStatus::unsupported;
                case TRICK_UNSIGNED_INTEGER:
                    return size == sizeof(unsigned int) ? StateStatus::ok : StateStatus::unsupported;
                case TRICK_BOOLEAN:
                    return size == sizeof(bool) ? StateStatus::ok : StateStatus::unsupported;
                default:
                    return StateStatus::unsupported;
                }
            }

            if (path.front() != '.' || field->type != TRICK_STRUCTURED || !field->attr)
            {
                return StateStatus::invalid_path;
            }
            path.remove_prefix(1);
            const auto member = path.substr(0, path.find_first_of(".["));
            if (member.empty())
            {
                return StateStatus::invalid_path;
            }
            path.remove_prefix(member.size());
            field = static_cast<const ATTRIBUTES*>(field->attr);
            while (field->name && *field->name && member != field->name)
            {
                ++field;
            }
            if (!field->name || !*field->name)
            {
                return StateStatus::not_found;
            }
        }
    }

    template <typename T> StateResult transfer(char* address, bool writing, double value)
    {
        if (!writing)
        {
            T copy;
            std::memcpy(&copy, address, sizeof(copy));
            return { StateStatus::ok, static_cast<double>(copy) };
        }
        if (!std::isfinite(value) || value < std::numeric_limits<T>::lowest() || value > std::numeric_limits<T>::max()
            || (std::is_integral<T>::value && std::trunc(value) != value))
        {
            return { StateStatus::out_of_range };
        }
        const auto copy = static_cast<T>(value);
        std::memcpy(address, &copy, sizeof(copy));
        return { StateStatus::ok };
    }
}

namespace Trick
{
    StateAccess::StateAccess(MemoryManager& manager)
        : registry(*manager.registry)
    {
    }

    StateAccess::Operation StateAccess::prepare(const std::string& path, bool writing, double value) const
    {
        Operation operation;
        if (path.empty() || path.size() > 512 || path.find('\0') != std::string::npos)
        {
            return operation;
        }
        operation.root    = path.substr(0, path.find_first_of(".["));
        operation.writing = writing;
        operation.value   = value;

        const auto guard = registry.lock();
        const auto* root = registry.named(operation.root);
        if (!root)
        {
            operation.validation = StateStatus::not_found;
            return operation;
        }
        operation.identity   = registry.identity;
        operation.generation = root->generation;
        operation.validation = resolve(*root, std::string_view(path).substr(operation.root.size()),
                                       writing ? TRICK_VAR_INPUT : TRICK_VAR_OUTPUT, operation.offset, operation.type);
        return operation;
    }

    StateAccess::Operation StateAccess::prepare_read(const std::string& path) const { return prepare(path, false, 0); }

    StateAccess::Operation StateAccess::prepare_write(const std::string& path, double value) const
    {
        return prepare(path, true, value);
    }

    StateResult StateAccess::apply(const Operation& operation) const
    {
        const auto guard = registry.lock();
        return apply_locked(operation);
    }

    StateResult StateAccess::try_apply(const Operation& operation) const
    {
        const auto guard = registry.try_lock();
        return guard ? apply_locked(operation) : StateResult { StateStatus::busy };
    }

    StateResult StateAccess::apply_locked(const Operation& operation) const
    {
        if (operation.status() != StateStatus::ok)
        {
            return { operation.status() };
        }
        const auto* root = registry.named(operation.root);
        if (operation.identity != registry.identity || !root || root->generation != operation.generation)
        {
            return { StateStatus::stale };
        }

        auto* address = static_cast<char*>(root->start) + operation.offset;
        switch (operation.type)
        {
        case TRICK_DOUBLE:
            return transfer<double>(address, operation.writing, operation.value);
        case TRICK_FLOAT:
            return transfer<float>(address, operation.writing, operation.value);
        case TRICK_INTEGER:
            return transfer<int>(address, operation.writing, operation.value);
        case TRICK_UNSIGNED_INTEGER:
            return transfer<unsigned int>(address, operation.writing, operation.value);
        case TRICK_BOOLEAN:
            return transfer<bool>(address, operation.writing, operation.value);
        default:
            return { StateStatus::unsupported };
        }
    }

    StateResult StateAccess::read(const std::string& path) const { return apply(prepare_read(path)); }

    StateResult StateAccess::write(const std::string& path, double value) const
    {
        return apply(prepare_write(path, value));
    }
}
