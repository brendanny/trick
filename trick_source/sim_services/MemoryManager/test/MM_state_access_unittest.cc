#include "trick/MemoryManager.hh"

#include "trick/StateService.hh"

#include <cstddef>
#include <gtest/gtest.h>
#include <limits>
#include <thread>

using Trick::StateAccess;
using Trick::StatePhase;
using Trick::StateService;
using Trick::StateStatus;
using Trick::StateTicket;

// Supply the same descriptor symbols as generated code so this fixture can
// specify independent variable/checkpoint permissions on each member.
struct StateModel
{
        double pos[2];
        int command;
        bool ready;
        double* pointer;
};

extern "C"
{
    ATTRIBUTES attrStateModel[5] {};

    std::size_t io_src_sizeof_StateModel() { return sizeof(StateModel); }

    void init_attrStateModel_c_intf()
    {
        auto field = [](ATTRIBUTES& attr, const char* name, TRICK_TYPE type, int size, long offset, int io)
        {
            attr.name   = name;
            attr.type   = type;
            attr.size   = size;
            attr.offset = offset;
            attr.io     = io;
        };
        field(attrStateModel[0], "pos", TRICK_DOUBLE, sizeof(double), offsetof(StateModel, pos),
              TRICK_VAR_INPUT | TRICK_VAR_OUTPUT);
        attrStateModel[0].num_index     = 1;
        attrStateModel[0].index[0].size = 2;
        field(attrStateModel[1], "command", TRICK_INTEGER, sizeof(int), offsetof(StateModel, command),
              TRICK_VAR_INPUT | TRICK_CHKPNT_OUTPUT);
        field(attrStateModel[2], "ready", TRICK_BOOLEAN, sizeof(bool), offsetof(StateModel, ready),
              TRICK_VAR_OUTPUT | TRICK_CHKPNT_INPUT);
        field(attrStateModel[3], "pointer", TRICK_DOUBLE, sizeof(double), offsetof(StateModel, pointer),
              TRICK_VAR_INPUT | TRICK_VAR_OUTPUT);
        attrStateModel[3].num_index = 1;
        attrStateModel[4].name      = "";
    }
}

TEST(StateAccess, ImmediateAndQueuedAccessRespectTheSameFieldPermissions)
{
    StateModel model[2] {};
    Trick::MemoryManager mm;
    ASSERT_NE(nullptr, mm.declare_extern_var(model, "StateModel dyn[2]"));
    StateAccess kernel(mm);
    StateService service(mm);
    auto& requests = service.requests();

    EXPECT_EQ(StateStatus::ok, kernel.write("dyn[1].pos[1]", 4.5).status);
    EXPECT_EQ(4.5, model[1].pos[1]);
    EXPECT_EQ(4.5, kernel.read("dyn[1].pos[1]").value);
    EXPECT_EQ(StateStatus::denied, kernel.write("dyn[0].ready", 1).status);
    EXPECT_EQ(StateStatus::denied, kernel.read("dyn[0].command").status);
    EXPECT_EQ(StateStatus::denied, requests.write("dyn[0].ready", 1).poll().status);
    EXPECT_EQ(StateStatus::denied, requests.read("dyn[0].command").poll().status);
    EXPECT_EQ(StateStatus::unsupported, requests.read("dyn[0].pointer[0]").poll().status);
    EXPECT_EQ(StateStatus::not_found, kernel.read("dyn[1].missing").status);
    auto write = requests.write("dyn[0].command", 9);
    auto read  = requests.read("dyn[1].pos[1]");
    ASSERT_EQ(0, model[0].command);
    model[1].pos[1] = 8.5;
    service.synchronize(StatePhase::end_of_frame, 14, true);
    EXPECT_EQ(StateStatus::ok, write.poll().status);
    EXPECT_EQ(9, model[0].command);
    EXPECT_EQ(8.5, read.poll().value);
    EXPECT_FALSE(model[0].ready);
}

TEST(StateAccess, ChecksShapeAndNumericConversionsBeforeWriting)
{
    int a[2][3] {};
    float b        = 0;
    bool c         = false;
    unsigned int d = 2;
    Trick::MemoryManager mm;
    StateAccess kernel(mm);
    ASSERT_NE(nullptr, mm.declare_extern_var(a, "int a[2][3]"));
    ASSERT_NE(nullptr, mm.declare_extern_var(&b, "float b"));
    ASSERT_NE(nullptr, mm.declare_extern_var(&c, "bool c"));
    ASSERT_NE(nullptr, mm.declare_extern_var(&d, "unsigned int d"));
    EXPECT_EQ(StateStatus::ok, kernel.write("a[1][2]", 15).status);
    EXPECT_EQ(15, a[1][2]);
    for (const char* path :
         { "a", "a[0]", "a[-1][1]", "a[0]x[1]", "a[0][1][2]", "a[0][1].x", "a[9999999999999999999999][1]" })
    {
        EXPECT_EQ(StateStatus::invalid_path, kernel.write(path, 9).status) << path;
    }
    EXPECT_EQ(StateStatus::out_of_range, kernel.write("a[0][3]", 1).status);
    EXPECT_EQ(StateStatus::out_of_range, kernel.write("a[1][2]", 1.5).status);
    EXPECT_EQ(StateStatus::out_of_range, kernel.write("a[1][2]", 2147483648.0).status);
    EXPECT_EQ(StateStatus::out_of_range, kernel.write("b", std::numeric_limits<double>::max()).status);
    EXPECT_EQ(StateStatus::out_of_range, kernel.write("b", std::numeric_limits<double>::quiet_NaN()).status);
    EXPECT_EQ(StateStatus::out_of_range, kernel.write("c", 2).status);
    EXPECT_EQ(StateStatus::out_of_range, kernel.write("d", -1).status);
    EXPECT_EQ(15, a[1][2]);
    EXPECT_EQ(0, b);
    EXPECT_FALSE(c);
    EXPECT_EQ(2u, d);
}

TEST(StateAccess, CannotReplayAnOperationOnAnotherRun)
{
    int target     = 0;
    auto operation = [&]()
    {
        Trick::MemoryManager mm;
        mm.declare_extern_var(&target, "int target");
        return StateAccess(mm).prepare_write("target", 10);
    }();
    ASSERT_EQ(StateStatus::ok, operation.status());
    Trick::MemoryManager mm;
    ASSERT_NE(nullptr, mm.declare_extern_var(&target, "int target"));
    EXPECT_EQ(StateStatus::stale, StateAccess(mm).apply(operation).status);
    EXPECT_EQ(0, target);
}

TEST(StateService, PublishesOwnedSnapshotsInSubmissionOrder)
{
    int sample = 1;
    Trick::MemoryManager mm;
    ASSERT_NE(nullptr, mm.declare_extern_var(&sample, "int sample"));
    StateService service(mm);
    auto& requests = service.requests();
    StateTicket before, write, after;
    std::thread producer(
        [&]()
        {
            std::string name = "sample";
            before           = requests.read(name);
            write            = requests.write(name, 3);
            after            = requests.read(name);
        });
    producer.join();

    EXPECT_EQ(StateStatus::pending, write.poll().status);
    EXPECT_EQ(1, sample);
    sample = 2;
    service.synchronize(StatePhase::end_of_frame, 50, true);
    EXPECT_EQ(3, sample);
    sample = 4;
    EXPECT_EQ(2, before.poll().value);
    EXPECT_EQ(3, after.poll().value);
    EXPECT_EQ(StateStatus::ok, write.poll().status);
    EXPECT_EQ(50, after.poll().tick);
    EXPECT_EQ(StatePhase::end_of_frame, after.poll().phase);
    EXPECT_EQ(before.poll().sequence, after.poll().sequence);

    auto frozen = requests.read("sample");
    service.synchronize(StatePhase::freeze, 50, true);
    auto next = requests.write("sample", 5);
    service.synchronize(StatePhase::freeze, 50, true);
    EXPECT_EQ(StatePhase::freeze, frozen.poll().phase);
    EXPECT_EQ(4, frozen.poll().value);
    EXPECT_EQ(5, sample);
    EXPECT_EQ(frozen.poll().tick, next.poll().tick);
    EXPECT_LT(frozen.poll().sequence, next.poll().sequence);
}

TEST(StateService, RejectsCommandsAfterRebindResizeOrRestore)
{
    int external = 5;
    Trick::MemoryManager mm;
    ASSERT_NE(nullptr, mm.declare_extern_var(&external, "int external"));
    ASSERT_NE(nullptr, mm.declare_var("double a[2]"));
    StateService service(mm);
    auto& requests    = service.requests();
    auto old_external = requests.write("external", 42);
    auto old_array    = requests.write("a[0]", 42);
    ASSERT_EQ(0, mm.delete_extern_var("external"));
    ASSERT_NE(nullptr, mm.declare_extern_var(&external, "int external"));
    auto* resized = static_cast<double*>(mm.resize_array("a", 3));
    ASSERT_NE(nullptr, resized);
    service.synchronize(StatePhase::end_of_frame, 1, true);
    EXPECT_EQ(StateStatus::stale, old_external.poll().status);
    EXPECT_EQ(StateStatus::stale, old_array.poll().status);
    EXPECT_EQ(5, external);
    EXPECT_EQ(0, resized[0]);

    auto old_write = requests.write("external", 23);
    ASSERT_EQ(0, mm.read_checkpoint_from_string("external = 11;"));
    auto fresh = requests.read("external");
    service.synchronize(StatePhase::freeze, 2, true);
    EXPECT_EQ(StateStatus::stale, old_write.poll().status);
    EXPECT_EQ(11, external);
    EXPECT_EQ(11, fresh.poll().value);
}

TEST(StateService, RejectsBackpressureAndUnquiescedAccessAndClosesPendingTickets)
{
    int target = 4;
    Trick::MemoryManager mm;
    ASSERT_NE(nullptr, mm.declare_extern_var(&target, "int target"));
    StateTicket pending;
    {
        StateService service(mm, 2);
        auto& requests = service.requests();
        EXPECT_EQ(StateStatus::not_found, requests.read("missing").poll().status);
        auto first = requests.write("target", 55);
        auto read  = requests.read("target");
        EXPECT_EQ(StateStatus::queue_full, requests.write("target", 5).poll().status);
        service.synchronize(StatePhase::end_of_frame, 1, false);
        EXPECT_EQ(StateStatus::busy, first.poll().status);
        EXPECT_EQ(StateStatus::busy, read.poll().status);
        EXPECT_EQ(4, target);
        pending = requests.write("target", 90);
        service.shutdown();
        EXPECT_EQ(StateStatus::closed, requests.read("target").poll().status);
    }
    EXPECT_EQ(StateStatus::closed, pending.poll().status);
    EXPECT_EQ(4, target);
}
