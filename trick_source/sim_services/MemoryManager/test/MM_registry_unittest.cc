#include "trick/MemoryManager.hh"

#include <gtest/gtest.h>
#include <iterator>
#include <sstream>

TEST(MM_registry, failed_bind_and_rename_preserve_both_indexes)
{
    int first  = 3;
    int second = 7;
    Trick::MemoryManager mm;
    ASSERT_EQ(&first, mm.declare_extern_var(&first, "int first"));
    ASSERT_EQ(&second, mm.declare_extern_var(&second, "int second"));
    const auto generation = mm.root_generation("first");
    ASSERT_NE(0u, generation);

    EXPECT_EQ(nullptr, mm.declare_extern_var(&first, "int alias"));
    EXPECT_EQ(nullptr, mm.declare_var("int first"));
    EXPECT_EQ(-1, mm.set_name_at(&first, "second"));
    EXPECT_EQ(0u, mm.root_generation("alias"));
    EXPECT_EQ(generation, mm.root_generation("first"));
    ASSERT_NE(nullptr, mm.get_alloc_info_at(&first));
    EXPECT_STREQ("first", mm.get_alloc_info_at(&first)->name);
    EXPECT_EQ(2, std::distance(mm.alloc_info_map_begin(), mm.alloc_info_map_end()));
    EXPECT_EQ(2, std::distance(mm.variable_map_begin(), mm.variable_map_end()));

    ASSERT_EQ(0, mm.set_name_at(&first, "renamed"));
    EXPECT_EQ(0u, mm.root_generation("first"));
    EXPECT_NE(generation, mm.root_generation("renamed"));
    EXPECT_EQ(0, mm.delete_extern_var("renamed"));
    EXPECT_EQ(nullptr, mm.get_alloc_info_at(&first));
    EXPECT_EQ(0u, mm.root_generation("renamed"));
    EXPECT_NE(nullptr, mm.get_alloc_info_at(&second));
    EXPECT_EQ(3, first);
}

TEST(MM_registry, reusing_an_external_address_and_name_creates_a_new_binding)
{
    double value = 2.5;
    Trick::MemoryManager mm;
    ASSERT_EQ(&value, mm.declare_extern_var(&value, "double value"));
    const auto before = mm.root_generation("value");
    ASSERT_EQ(0, mm.delete_extern_var(&value));
    EXPECT_EQ(0u, mm.root_generation("value"));
    ASSERT_EQ(&value, mm.declare_extern_var(&value, "double value"));
    EXPECT_NE(before, mm.root_generation("value"));
    EXPECT_DOUBLE_EQ(2.5, value);
}

TEST(MM_registry, resize_reindexes_one_root_and_preserves_checkpoint_order)
{
    Trick::MemoryManager mm;
    auto* original = static_cast<int*>(mm.declare_var("int[2]"));
    ASSERT_NE(nullptr, original);
    ASSERT_EQ(0, mm.set_name_at(original, "samples"));
    ASSERT_NE(nullptr, mm.declare_var("int other"));
    const auto other  = mm.root_generation("other");
    const auto before = mm.root_generation("samples");
    const auto id     = mm.get_alloc_info_at(original)->id;

    EXPECT_EQ(nullptr, mm.resize_array("samples", 0));
    EXPECT_EQ(before, mm.root_generation("samples"));
    auto* resized = static_cast<int*>(mm.resize_array("samples", 4));
    ASSERT_NE(nullptr, resized);
    EXPECT_NE(before, mm.root_generation("samples"));
    EXPECT_EQ(other, mm.root_generation("other"));
    auto* record = mm.get_alloc_info_at(resized);
    ASSERT_NE(nullptr, record);
    EXPECT_EQ(id, record->id);
    EXPECT_EQ(record, mm.get_alloc_info_of(&resized[3]));
    EXPECT_EQ(nullptr, mm.get_alloc_info_at(&resized[3]));
    EXPECT_EQ(2, std::distance(mm.alloc_info_map_begin(), mm.alloc_info_map_end()));
}

TEST(MM_registry, reset_and_restore_invalidate_surviving_bindings)
{
    int external = 4;
    Trick::MemoryManager mm;
    ASSERT_EQ(&external, mm.declare_extern_var(&external, "int external"));
    ASSERT_NE(nullptr, mm.declare_var("int local"));
    const auto first = mm.root_generation("external");
    const auto local = mm.root_generation("local");
    mm.reset_memory();

    EXPECT_EQ(0u, mm.root_generation("local"));
    ASSERT_NE(nullptr, mm.declare_var("int local"));
    EXPECT_NE(local, mm.root_generation("local"));
    const auto second = mm.root_generation("external");
    ASSERT_NE(0u, second);
    EXPECT_NE(first, second);
    EXPECT_EQ(4, external);
    ASSERT_EQ(0, mm.read_checkpoint_from_string("external = 11;"));
    EXPECT_EQ(11, external);
    EXPECT_NE(second, mm.root_generation("external"));
}

TEST(MM_registry, checkpoint_cleanup_only_removes_temporary_names)
{
    Trick::MemoryManager mm;
    auto* named = mm.declare_var("int trick_anon_local_named");
    ASSERT_NE(nullptr, named);
    auto* anonymous = mm.declare_var("int");
    ASSERT_NE(nullptr, anonymous);

    std::ostringstream output;
    mm.write_checkpoint(output);
    EXPECT_EQ(nullptr, mm.get_alloc_info_at(anonymous)->name);
    EXPECT_STREQ("trick_anon_local_named", mm.get_alloc_info_at(named)->name);
    EXPECT_EQ(0, mm.delete_var(named));
    EXPECT_EQ(0u, mm.root_generation("trick_anon_local_named"));
}

TEST(MM_registry, manager_teardown_clears_the_legacy_pointer)
{
    {
        Trick::MemoryManager mm;
        ASSERT_EQ(&mm, trick_MM);
    }
    EXPECT_EQ(nullptr, trick_MM);
}
