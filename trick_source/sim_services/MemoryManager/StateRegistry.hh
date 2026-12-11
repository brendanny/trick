#ifndef TRICK_STATE_REGISTRY_HH
#define TRICK_STATE_REGISTRY_HH

#include "trick/io_alloc.h"

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>

namespace Trick
{
    // Identity only. A plan can outlive this run without keeping any allocations alive.
    struct StateRun
    {
    };

    // Kernel binding table for one run. Records describe local or borrowed objects.
    // The compatibility allocator releases local storage after both indexes have been detached.
    class StateRegistry
    {
        public:
            // Access plans may retain this token across teardown, never the registry or its objects.
            const std::shared_ptr<const StateRun> identity = std::make_shared<const StateRun>();

            // Keep the C descriptor and legacy iterator types unchanged. Every record in either
            // index is created here with an additional lifetime identity independent of checkpoint IDs.
            struct Record final : ALLOC_INFO
            {
                    Record()
                        : ALLOC_INFO {}
                    {
                    }
                    ~Record();
                    Record(const Record&)            = delete;
                    Record& operator=(const Record&) = delete;

                    std::uint64_t generation = 0;
            };

            ~StateRegistry();
            static std::unique_ptr<Record> make_record(const std::string& name, const char* type_name);

            using AddressIndex = std::map<void*, ALLOC_INFO*, std::greater<void*>>;
            using NameIndex    = std::map<std::string, ALLOC_INFO*>;

            // Hold the lock across a compound operation. It protects metadata, not model writes.
            std::unique_lock<std::mutex> lock() const { return std::unique_lock<std::mutex>(mutex); }

            std::unique_lock<std::mutex> try_lock() const
            {
                return std::unique_lock<std::mutex>(mutex, std::try_to_lock);
            }

            // Borrowed views require a lock or exclusive execution for their full use.
            const AddressIndex& addresses() const { return by_address; }
            const NameIndex& names() const { return by_name; }
            Record* named(const std::string& name) const;
            Record* at(void* address) const;
            Record* containing(void* address) const;

            // These operations acquire the registry lock internally. bind takes ownership on success.
            bool bind(void* base, std::unique_ptr<Record>& record);
            std::unique_ptr<Record> detach(void* base);
            std::unique_ptr<Record> detach(const std::string& name);
            bool rename(void* base, const char* name);
            void reset_local_ids();

            // Caller holds the registry lock while updating a binding and its associated storage.
            bool relocate_locked(Record& record, void* address, int count, int rank, const int* dims);
            void unname_locked(ALLOC_INFO& record);
            void invalidate_locked();

        private:
            std::unique_ptr<Record> detach_locked(Record* record);

            // External declarations precede local allocations in classic checkpoint order.
            static constexpr unsigned int first_local_id = 100000000;
            unsigned int next_local_id                   = first_local_id;
            unsigned int next_extern_id                  = 0;
            std::uint64_t next_generation                = 1;
            mutable std::mutex mutex;
            AddressIndex by_address;
            NameIndex by_name;
    };
}

#endif
