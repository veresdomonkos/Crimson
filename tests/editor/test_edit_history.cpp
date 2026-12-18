#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <crimson/editor/edit_history.hpp>

using crimson::editor::EditChange;
using crimson::editor::EditHistory;
using crimson::editor::EditSource;

namespace
{
    using Log = std::vector<std::string>;

    // Holds a number, and makes a change of it going from the value at the last collect to the value now
    class FakeSource final : public EditSource
    {
    public:
        FakeSource(std::string name, Log& log) : m_name(std::move(name)), m_log(log) {}

        void Collect(std::vector<std::unique_ptr<EditChange>>& changes) override
        {
            if (Value != m_collected)
                changes.push_back(std::make_unique<Change>(m_name, m_log));

            m_collected = Value;
        }

        void Discard() override
        {
            ++Discarded;
            m_collected = Value;
        }

        int Value = 0;
        int Discarded = 0;
    private:
        class Change final : public EditChange
        {
        public:
            Change(const std::string& name, Log& log) : m_name(name), m_log(log) {}

            void Undo() override { m_log.push_back("undo " + m_name); }
            void Redo() override { m_log.push_back("redo " + m_name); }
        private:
            std::string m_name;
            Log& m_log;
        };

        std::string m_name;
        Log& m_log;
        int m_collected = 0;
    };

    struct Fixture
    {
        Log Entries;
        FakeSource First{ "first", Entries };
        FakeSource Second{ "second", Entries };
        EditHistory History;

        Fixture()
        {
            History.AddSource(First);
            History.AddSource(Second);
        }
    };
}

TEST_CASE_METHOD(Fixture, "Nothing changed is no step", "[edit history]")
{
    CHECK_FALSE(History.Commit());
    CHECK_FALSE(History.CanUndo());
    CHECK_FALSE(History.Undo());
}

TEST_CASE_METHOD(Fixture, "Changes from two sources form one step", "[edit history]")
{
    First.Value = 1;
    Second.Value = 1;
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Entries == Log{ "undo second", "undo first" });
    CHECK_FALSE(History.CanUndo());

    Entries.clear();
    REQUIRE(History.Redo());
    CHECK(Entries == Log{ "redo first", "redo second" });
    CHECK_FALSE(History.CanRedo());
}

TEST_CASE_METHOD(Fixture, "Steps are undone in the order they were made", "[edit history]")
{
    First.Value = 1;
    History.Commit();
    Second.Value = 1;
    History.Commit();
    First.Value = 2;
    History.Commit();

    REQUIRE(History.Undo());
    REQUIRE(History.Undo());
    REQUIRE(History.Undo());
    CHECK(Entries == Log{ "undo first", "undo second", "undo first" });

    Entries.clear();
    REQUIRE(History.Redo());
    REQUIRE(History.Redo());
    REQUIRE(History.Redo());
    CHECK(Entries == Log{ "redo first", "redo second", "redo first" });
}

TEST_CASE_METHOD(Fixture, "A new step drops what could be redone", "[edit history]")
{
    First.Value = 1;
    History.Commit();
    REQUIRE(History.Undo());
    REQUIRE(History.CanRedo());

    Second.Value = 1;
    REQUIRE(History.Commit());

    CHECK_FALSE(History.CanRedo());
    CHECK_FALSE(History.Redo());
}

TEST_CASE_METHOD(Fixture, "Only the latest steps are kept", "[edit history]")
{
    for (size_t i = 0; i < EditHistory::kMaxSteps + 10; ++i)
    {
        ++First.Value;
        REQUIRE(History.Commit());
    }

    size_t undone = 0;
    while (History.Undo())
        ++undone;

    CHECK(undone == EditHistory::kMaxSteps);
}

TEST_CASE_METHOD(Fixture, "Clear forgets the steps and what the sources recorded", "[edit history]")
{
    First.Value = 1;
    History.Commit();
    Second.Value = 1;

    History.Clear();

    CHECK_FALSE(History.CanUndo());
    CHECK_FALSE(History.CanRedo());
    CHECK(First.Discarded == 1);
    CHECK(Second.Discarded == 1);
    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "A position comes back after undo and redo, and a commit makes a new one", "[edit history]")
{
    const uint64_t start = History.Position();

    First.Value = 1;
    REQUIRE(History.Commit());
    const uint64_t first = History.Position();
    CHECK(first != start);

    First.Value = 2;
    REQUIRE(History.Commit());
    const uint64_t second = History.Position();
    CHECK(second != first);

    REQUIRE(History.Undo());
    CHECK(History.Position() == first);

    REQUIRE(History.Undo());
    CHECK(History.Position() == start);

    REQUIRE(History.Redo());
    REQUIRE(History.Redo());
    CHECK(History.Position() == second);

    // What isn't a step has no position of its own
    CHECK_FALSE(History.Commit());
    CHECK(History.Position() == second);
}

TEST_CASE_METHOD(Fixture, "A step that cut off what could be redone never gets that position again", "[edit history]")
{
    First.Value = 1;
    REQUIRE(History.Commit());
    const uint64_t cutOff = History.Position();

    REQUIRE(History.Undo());
    const uint64_t start = History.Position();

    First.Value = 5;
    REQUIRE(History.Commit());

    CHECK(History.Position() != cutOff);
    CHECK(History.Position() != start);

    REQUIRE(History.Undo());
    CHECK(History.Position() == start);
    CHECK(History.Position() != cutOff);
}

TEST_CASE_METHOD(Fixture, "Clearing starts over with a position of its own", "[edit history]")
{
    const uint64_t before = History.Position();

    First.Value = 1;
    REQUIRE(History.Commit());
    const uint64_t step = History.Position();

    History.Clear();

    CHECK(History.Position() != before);
    CHECK(History.Position() != step);
}

TEST_CASE_METHOD(Fixture, "When the oldest steps are dropped, undo stops at the position they left", "[edit history]")
{
    for (size_t i = 0; i < EditHistory::kMaxSteps + 5; ++i)
    {
        ++First.Value;
        REQUIRE(History.Commit());
    }

    const uint64_t last = History.Position();

    size_t undone = 0;
    while (History.Undo())
        ++undone;

    CHECK(undone == EditHistory::kMaxSteps);

    // The state after the steps that were dropped, which is not the last one
    CHECK(History.Position() != last);
    REQUIRE(History.Redo());
}
