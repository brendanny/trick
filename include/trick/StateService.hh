/*
    PURPOSE: (Nonblocking service access to simulation state at synchronization points.)
    ICG: (No)
*/
#ifndef TRICK_STATE_SERVICE_HH
#define TRICK_STATE_SERVICE_HH

#include "trick/StateAccess.hh"

#include <memory>
#include <string>

namespace Trick
{
    enum class StatePhase
    {
        none,
        initialization,
        end_of_frame,
        freeze
    };

    struct StateResponse
    {
            StateStatus status          = StateStatus::pending;
            double value                = 0;
            StatePhase phase            = StatePhase::none;
            long long tick              = 0;
            unsigned long long sequence = 0;
    };

    /** Copyable receipt. Results remain valid after the service and model go away. */
    class StateTicket
    {
        public:
            StateTicket();
            StateResponse poll() const;

        private:
            friend class StateRequests;
            friend class StateService;
            struct Completion;
            std::shared_ptr<Completion> completion;
            void complete(StateResponse response);
    };

    /** Pass this submission interface to workers. It cannot run the queue. */
    class StateRequests
    {
        public:
            StateTicket read(const std::string& path);
            StateTicket write(const std::string& path, double value);

        private:
            friend class StateService;
            StateRequests(MemoryManager& manager, std::size_t capacity);
            ~StateRequests();
            struct Queue;
            std::unique_ptr<Queue> queue;
#ifndef SWIG
            StateTicket submit(StateAccess::Operation operation);
#endif
    };

    /** Assembly-owned. Only the Executive calls the lifecycle methods. */
    class StateService
    {
        public:
            StateRequests& requests() { return input; }

#ifndef SWIG
            explicit StateService(MemoryManager& manager, std::size_t capacity = 128);
            ~StateService();
            StateService(const StateService&)            = delete;
            StateService& operator=(const StateService&) = delete;

            int initialization();
            int end_of_frame();
            int freeze();
            int shutdown();

            // A custom scheduler must establish exclusive access before passing true.
            void synchronize(StatePhase phase, long long tick, bool quiescent);
#else
        private:
            StateService();
            ~StateService();
#endif

        private:
            StateRequests input;
            unsigned long long sequence = 0;
    };
}

#endif
