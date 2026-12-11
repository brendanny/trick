#include "trick/Executive.hh"

#include "trick/CommandLineArguments.hh"
#include "trick/GetTimeOfDayClock.hh"
#include "trick/MemoryManager.hh"
#include "trick/MessagePublisher.hh"
#include "trick/SimObject.hh"
#include "trick/StateService.hh"

#include <gtest/gtest.h>

namespace
{
    using Trick::StatePhase;
    using Trick::StateStatus;

    struct StateJobs : Trick::SimObject
    {
            Trick::Executive exec;
            Trick::CommandLineArguments args;
            Trick::GetTimeOfDayClock clock;
            Trick::MessagePublisher messages;
            double field = 0;
            Trick::MemoryManager mm;
            Trick::StateService state { mm };
            Trick::StateTicket frame_write, frozen_read;

            enum Job
            {
                initialize,
                advance,
                before,
                frame,
                after,
                frozen,
                finish,
                child
            };

            StateJobs()
            {
                clock.set_global_clock();
                messages.init();
                exec.add_scheduled_job_class("system_advance_sim_time");
                add_job(0, initialize, "initialization", nullptr, 1, "state.initialization", "", 65533);
                add_job(0, advance, "system_advance_sim_time", nullptr, 1, "advance");
                // Bracket the phase 1 jobs from default_trick_sys.sm with observations.
                add_job(0, before, "end_of_frame", nullptr, 1, "before", "", 0);
                add_job(0, frame, "end_of_frame", nullptr, 1, "state.end_of_frame", "", 1);
                add_job(0, after, "end_of_frame", nullptr, 1, "after", "", 2);
                add_job(0, frozen, "freeze", nullptr, 1, "state.freeze", "", 1);
                add_job(0, finish, "freeze", nullptr, 1, "finish", "", 2);
            }

            int call_function(Trick::JobData* job) override
            {
                switch (job->id)
                {
                case initialize:
                    return state.initialization();
                case advance:
                    return exec.advance_sim_time();
                case before:
                    EXPECT_EQ(0, field);
                    EXPECT_EQ(StateStatus::pending, frame_write.poll().status);
                    return 0;
                case frame:
                    return state.end_of_frame();
                case after:
                    EXPECT_EQ(42, field);
                    EXPECT_EQ(StateStatus::ok, frame_write.poll().status);
                    frozen_read = state.requests().read("field");
                    EXPECT_EQ(StateStatus::pending, frozen_read.poll().status);
                    exec.freeze();
                    return exec.async_freeze_to_exec_command();
                case frozen:
                    return state.freeze();
                case finish:
                    return exec.stop();
                default:
                    return -1;
                }
            }

            double call_function_double(Trick::JobData*) override { return 0; }
    };

    TEST(StateServiceJobs, InitializationAppliesInputBeforeTheFirstFrame)
    {
        StateJobs sim;
        ASSERT_EQ(&sim.field, sim.mm.declare_extern_var(&sim.field, "double field"));
        ASSERT_EQ(0, sim.exec.add_sim_object(&sim, "sim"));
        auto write = sim.state.requests().write("field", 7);
        EXPECT_EQ(0, sim.field);
        ASSERT_EQ(0, sim.exec.init());
        EXPECT_EQ(StatePhase::initialization, write.poll().phase);
        EXPECT_EQ(StateStatus::ok, write.poll().status);
        EXPECT_EQ(7, sim.field);
    }

    TEST(StateServiceJobs, EndOfFrameAndFreezeAreDistinctBoundariesAtTheSameTick)
    {
        StateJobs sim;
        ASSERT_EQ(&sim.field, sim.mm.declare_extern_var(&sim.field, "double field"));
        ASSERT_EQ(0, sim.exec.add_sim_object(&sim, "sim"));
        ASSERT_EQ(0, sim.exec.check_all_jobs_handled());
        sim.exec.set_terminate_time(1.0); // Bound the run if the freeze request is missed.
        ASSERT_EQ(0, sim.exec.init());
        sim.frame_write = sim.state.requests().write("field", 42);
        ASSERT_EQ(0, sim.exec.loop());

        const auto frame  = sim.frame_write.poll();
        const auto frozen = sim.frozen_read.poll();
        EXPECT_EQ(StatePhase::end_of_frame, frame.phase);
        EXPECT_EQ(sim.exec.get_time_tic_value(), frame.tick);
        EXPECT_EQ(StatePhase::freeze, frozen.phase);
        EXPECT_EQ(StateStatus::ok, frozen.status);
        EXPECT_EQ(42, frozen.value);
        EXPECT_EQ(frame.tick, frozen.tick);
        EXPECT_LT(frame.sequence, frozen.sequence);
    }

    TEST(StateServiceJobs, RejectsPotentiallyConcurrentWritersAtBothBoundaries)
    {
        StateJobs sim;
        ASSERT_EQ(&sim.field, sim.mm.declare_extern_var(&sim.field, "double field"));
        sim.exec.add_scheduled_job_class("scheduled");
        sim.add_job(1, StateJobs::child, "scheduled", nullptr, 1, "child");
        ASSERT_EQ(0, sim.exec.add_sim_object(&sim, "sim"));
        // Admission depends on the thread configuration, even if this child has not started.
        for (auto type : { Trick::PROCESS_TYPE_ASYNC_CHILD, Trick::PROCESS_TYPE_AMF_CHILD })
        {
            ASSERT_EQ(0, sim.exec.set_thread_process_type(1, type));
            auto write = sim.state.requests().write("field", 42);
            sim.state.end_of_frame();
            EXPECT_EQ(StateStatus::busy, write.poll().status);
            EXPECT_EQ(0, sim.field);
            auto read = sim.state.requests().read("field");
            sim.state.freeze();
            EXPECT_EQ(StateStatus::busy, read.poll().status);
        }
        ASSERT_EQ(0, sim.exec.set_thread_process_type(1, Trick::PROCESS_TYPE_SCHEDULED));
        auto read = sim.state.requests().read("field");
        sim.state.freeze();
        EXPECT_EQ(StateStatus::ok, read.poll().status);
    }
}
