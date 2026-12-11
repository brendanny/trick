#include "trick/StateService.hh"
#include "trick/exec_proto.h"
#include "trick/exec_proto.hh"

namespace
{
    // Scheduled children finish before time advances. Async and must-finish
    // jobs may still be writing at a frame boundary, even with time frozen.
    bool scheduled_children_only()
    {
        const auto count = exec_get_num_threads();
        for (unsigned int i = 1; i < count; ++i)
        {
            const auto* thread = exec_get_thread(i);
            if (!thread || thread->process_type != Trick::PROCESS_TYPE_SCHEDULED)
            {
                return false;
            }
        }
        return count != 0;
    }
}

int Trick::StateService::initialization()
{
    // The default assembly schedules this before create_threads().
    synchronize(StatePhase::initialization, exec_get_time_tics(), true);
    return 0;
}

int Trick::StateService::end_of_frame()
{
    synchronize(StatePhase::end_of_frame, exec_get_time_tics(), scheduled_children_only());
    return 0;
}

int Trick::StateService::freeze()
{
    synchronize(StatePhase::freeze, exec_get_time_tics(), scheduled_children_only());
    return 0;
}
