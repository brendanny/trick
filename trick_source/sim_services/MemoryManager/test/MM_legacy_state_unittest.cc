#include "trick/MemoryManager.hh"

#include "trick/LegacyStateAccess.hh"
#include "trick/UdUnits.hh"

#include <gtest/gtest.h>

namespace
{
    using Trick::LegacyStateAccess::assign;
    using Trick::LegacyStateAccess::exists;
    using Trick::LegacyStateAccess::Status;

    TEST(LegacyStateAccess, ResolvesIndexedPathsAndWritesImmediately)
    {
        long long samples[2] {};
        Trick::MemoryManager manager;
        ASSERT_NE(nullptr, manager.declare_extern_var(samples, "long long samples[2]"));
        EXPECT_TRUE(exists("samples[1]"));
        EXPECT_FALSE(exists("samples[2]"));
        EXPECT_FALSE(exists(nullptr));

        V_DATA value {};
        value.type     = TRICK_LONG_LONG;
        value.value.ll = 9007199254740993LL; // A conversion through double would lose precision.
        EXPECT_EQ(Status::success, assign("samples[1]", value));
        EXPECT_EQ(0, samples[0]);
        EXPECT_EQ(value.value.ll, samples[1]);
        EXPECT_EQ(Status::not_found, assign("missing", value));
    }

    TEST(LegacyStateAccess, PreservesStringAndPointerAssignments)
    {
        char label[8]   = "old";
        double sample   = 1.5;
        double* current = nullptr;
        Trick::MemoryManager manager;
        ASSERT_NE(nullptr, manager.declare_extern_var(label, "char label[8]"));
        ASSERT_NE(nullptr, manager.declare_extern_var(&current, "double *current"));

        char text[] = "new";
        V_DATA value {};
        value.type     = TRICK_STRING;
        value.value.cp = text;
        EXPECT_EQ(Status::success, assign("label", value));
        EXPECT_STREQ("new", label);
        char too_long[] = "too long";
        value.value.cp  = too_long;
        EXPECT_EQ(Status::assignment_failed, assign("label", value));
        EXPECT_STREQ("new", label);

        value.type     = TRICK_VOID_PTR;
        value.value.vp = &sample;
        EXPECT_EQ(Status::success, assign("current", value));
        EXPECT_EQ(&sample, current);
    }

    TEST(LegacyStateAccess, ConvertsUnitsAndReportsConversionFailure)
    {
        Trick::UdUnits units;
        ASSERT_EQ(0, units.read_default_xml());
        double fraction = 0;
        Trick::MemoryManager manager;
        ASSERT_NE(nullptr, manager.declare_extern_var(&fraction, "double fraction"));

        V_DATA value {};
        value.type    = TRICK_DOUBLE;
        value.value.d = 25;
        EXPECT_EQ(Status::success, assign("fraction", value, "%"));
        EXPECT_DOUBLE_EQ(0.25, fraction);
        EXPECT_EQ(Status::assignment_failed, assign("fraction", value, "m"));
        EXPECT_DOUBLE_EQ(0.25, fraction);
    }
}
