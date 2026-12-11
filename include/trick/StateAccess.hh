/*
    PURPOSE: (Kernel access to simulation state.)
    ICG: (No)
*/
#ifndef TRICK_STATE_ACCESS_HH
#define TRICK_STATE_ACCESS_HH

#include "trick/parameter_types.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace Trick
{
    class MemoryManager;
    class StateRegistry;
    struct StateRun;

    enum class StateStatus
    {
        pending,
        ok,
        not_found,
        invalid_path,
        out_of_range,
        unsupported,
        denied,
        stale,
        busy,
        queue_full,
        closed
    };

#ifndef SWIG
    struct StateResult
    {
            StateStatus status;
            double value = 0; // In declared units. Only meaningful for a successful read.
    };

    /**
     * Kernel capability for the executing owner of a field. The registry
     * serializes binding changes. The scheduler must exclude model writers.
     * The manager must outlive this object.
     */
    class StateAccess
    {
        public:
            explicit StateAccess(MemoryManager& manager);

            // Immediate model/job access.
            StateResult read(const std::string& path) const;
            StateResult write(const std::string& path, double value) const;

            // An owned operation contains no model addresses or descriptor pointers.
            // Preparation consults only registration and immutable type metadata.
            class Operation
            {
                public:
                    StateStatus status() const { return validation; }

                private:
                    friend class StateAccess;
                    Operation() = default;

                    std::shared_ptr<const StateRun> identity;
                    std::string root;
                    std::uint64_t generation = 0;
                    std::size_t offset       = 0;
                    TRICK_TYPE type          = TRICK_VOID;
                    StateStatus validation   = StateStatus::invalid_path;
                    bool writing             = false;
                    double value             = 0;
            };

            Operation prepare_read(const std::string& path) const;
            Operation prepare_write(const std::string& path, double value) const;

            // Kernel only. Revalidate the binding and copy exactly one scalar.
            StateResult apply(const Operation& operation) const;
            // A frame-boundary dispatcher must not wait for a worker preparing another request.
            StateResult try_apply(const Operation& operation) const;

        private:
            Operation prepare(const std::string& path, bool writing, double value) const;
            StateResult apply_locked(const Operation& operation) const;
            StateRegistry& registry;
    };
#endif
}

#endif
