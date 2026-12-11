#include "trick/StateService.hh"

#include <atomic>
#include <mutex>
#include <utility>
#include <vector>

namespace Trick
{
    struct StateTicket::Completion
    {
            std::atomic<bool> ready { false };
            StateResponse response;
    };

    StateTicket::StateTicket() = default;

    StateResponse StateTicket::poll() const
    {
        if (!completion)
        {
            return { StateStatus::closed };
        }
        if (!completion->ready.load(std::memory_order_acquire))
        {
            return {};
        }
        return completion->response;
    }

    void StateTicket::complete(StateResponse response)
    {
        completion->response = response;
        completion->ready.store(true, std::memory_order_release);
    }

    struct StateRequests::Queue
    {
            struct Request
            {
                    StateAccess::Operation operation;
                    StateTicket ticket;
            };

            Queue(MemoryManager& manager, std::size_t limit)
                : access(manager)
                , capacity(limit)
            {
                pending.reserve(capacity);
                batch.reserve(capacity);
            }

            StateAccess access;
            const std::size_t capacity;
            std::mutex mutex;
            bool closed = false;
            std::vector<Request> pending;
            std::vector<Request> batch; // Used only by the Executive.
    };

    StateRequests::StateRequests(MemoryManager& manager, std::size_t capacity)
        : queue(new Queue(manager, capacity))
    {
    }
    StateRequests::~StateRequests() = default;

    StateTicket StateRequests::read(const std::string& path) { return submit(queue->access.prepare_read(path)); }

    StateTicket StateRequests::write(const std::string& path, double value)
    {
        return submit(queue->access.prepare_write(path, value));
    }

    StateTicket StateRequests::submit(StateAccess::Operation operation)
    {
        StateTicket ticket;
        ticket.completion = std::make_shared<StateTicket::Completion>();
        std::lock_guard<std::mutex> lock(queue->mutex);
        if (queue->closed)
        {
            ticket.complete({ StateStatus::closed });
        }
        else if (operation.status() != StateStatus::ok)
        {
            ticket.complete({ operation.status() });
        }
        else if (queue->pending.size() == queue->capacity)
        {
            ticket.complete({ StateStatus::queue_full });
        }
        else
        {
            queue->pending.push_back({ std::move(operation), ticket });
        }
        return ticket;
    }

    StateService::StateService(MemoryManager& manager, std::size_t capacity)
        : input(manager, capacity)
    {
    }

    StateService::~StateService() { shutdown(); }

    void StateService::synchronize(StatePhase phase, long long tick, bool quiescent)
    {
        auto& queue = *input.queue;
        ++sequence;
        {
            // Take only the requests present at this cut. A busy producer delays
            // the batch until the next boundary, never the simulation thread.
            std::unique_lock<std::mutex> lock(queue.mutex, std::try_to_lock);
            if (!lock || queue.pending.empty())
            {
                return;
            }
            queue.batch.swap(queue.pending);
        }
        for (auto& request : queue.batch)
        {
            const auto result = quiescent && phase != StatePhase::none ? queue.access.try_apply(request.operation)
                                                                       : StateResult { StateStatus::busy };
            request.ticket.complete({ result.status, result.value, phase, tick, sequence });
        }
        queue.batch.clear();
    }

    int StateService::shutdown()
    {
        auto& queue = *input.queue;
        std::lock_guard<std::mutex> lock(queue.mutex);
        queue.closed = true;
        for (auto& request : queue.pending)
        {
            request.ticket.complete({ StateStatus::closed });
        }
        queue.pending.clear();
        return 0;
    }
}
