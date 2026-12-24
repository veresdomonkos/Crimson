#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <crimson/editor/edit_history.hpp>

using crimson::AssetID;
using crimson::editor::EditChange;
using crimson::editor::EditHistory;

namespace
{
    using Log = std::vector<std::string>;

    // A number that is set, which belongs to a document, or to none
    struct Number
    {
        std::string Name;
        AssetID Document;
        int Value = 0;
        bool Gone = false;
    };

    // One number from a value to another, which logs what is done with it
    class NumberChange final : public EditChange
    {
    public:
        NumberChange(Log& log, Number& number, int before, int after) : m_log(log), m_number(number), m_before(before), m_after(after) {}

        bool Undo() override { return Apply("undo ", m_before); }
        bool Redo() override { return Apply("redo ", m_after); }

        bool Merge(EditChange& later) override
        {
            auto* same = dynamic_cast<NumberChange*>(&later);
            if (!same || &same->m_number != &m_number)
                return false;

            m_after = same->m_after;
            return true;
        }

        bool SetsValue() const override { return true; }
        bool IsNoOp() const override { return m_before == m_after; }
        AssetID Document() const override { return m_number.Document; }
    private:
        bool Apply(const char* verb, int value)
        {
            if (m_number.Gone)
                return false;

            m_log.push_back(verb + m_number.Name);
            m_number.Value = value;
            return true;
        }

        Log& m_log;
        Number& m_number;
        int m_before;
        int m_after;
    };

    // Something with an order, like a move, which never merges
    class OrderedChange final : public EditChange
    {
    public:
        bool Undo() override { return true; }
        bool Redo() override { return true; }
        bool Merge(EditChange&) override { return false; }
        bool SetsValue() const override { return false; }
        bool IsNoOp() const override { return false; }
        AssetID Document() const override { return {}; }
    };

    // A change that can be refused, and otherwise does nothing
    class RefusableChange final : public EditChange
    {
    public:
        explicit RefusableChange(const bool& refused) : m_refused(refused) {}

        bool CanUndo() override { return !m_refused; }
        bool CanRedo() override { return !m_refused; }
        bool Undo() override { return true; }
        bool Redo() override { return true; }
        bool Merge(EditChange&) override { return false; }
        bool SetsValue() const override { return false; }
        bool IsNoOp() const override { return false; }
        AssetID Document() const override { return {}; }
    private:
        const bool& m_refused;
    };

    AssetID Doc(std::uint8_t number)
    {
        AssetID id;
        id.Bytes[0] = number;
        return id;
    }

    struct Recorder
    {
        Log Entries;
        EditHistory History;

        // Sets it and records that, as an editor does
        void Set(Number& number, int value, std::string label = "Edit")
        {
            const int before = std::exchange(number.Value, value);
            History.Record(std::make_unique<NumberChange>(Entries, number, before, value), std::move(label));
        }
    };

    struct Fixture : Recorder
    {
        Number First{ "first", {} };
        Number Second{ "second", {} };
    };
}

TEST_CASE_METHOD(Fixture, "Nothing changed is no step", "[edit history]")
{
    CHECK_FALSE(History.Commit());
    CHECK_FALSE(History.CanUndo());
    CHECK_FALSE(History.Undo());
}

TEST_CASE_METHOD(Fixture, "Changes of two things form one step", "[edit history]")
{
    Set(First, 1);
    Set(Second, 1);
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
    Set(First, 1);
    History.Commit();
    Set(Second, 1);
    History.Commit();
    Set(First, 2);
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
    Set(First, 1);
    History.Commit();
    REQUIRE(History.Undo());
    REQUIRE(History.CanRedo());

    Set(Second, 1);
    REQUIRE(History.Commit());

    CHECK_FALSE(History.CanRedo());
    CHECK_FALSE(History.Redo());
}

TEST_CASE_METHOD(Fixture, "Only the latest steps are kept", "[edit history]")
{
    for (size_t i = 0; i < EditHistory::kMaxSteps + 10; ++i)
    {
        Set(First, First.Value + 1);
        REQUIRE(History.Commit());
    }

    size_t undone = 0;
    while (History.Undo())
        ++undone;

    CHECK(undone == EditHistory::kMaxSteps);
}

TEST_CASE_METHOD(Fixture, "Clear forgets the steps and what is being recorded", "[edit history]")
{
    Set(First, 1);
    History.Commit();
    Set(Second, 1);

    History.Clear();

    CHECK_FALSE(History.CanUndo());
    CHECK_FALSE(History.CanRedo());
    CHECK_FALSE(History.Commit());

    // What was done stays done
    CHECK(First.Value == 1);
    CHECK(Second.Value == 1);
}

TEST_CASE_METHOD(Fixture, "Values that are set in turn keep one change each", "[edit history]")
{
    // Like two fields that one drag changes
    for (int i = 1; i <= 3; ++i)
    {
        Set(First, i);
        Set(Second, i * 10);
    }

    REQUIRE(History.Commit());
    REQUIRE(History.Undo());

    CHECK(Entries == Log{ "undo second", "undo first" });
    CHECK(First.Value == 0);
    CHECK(Second.Value == 0);

    REQUIRE(History.Redo());
    CHECK(First.Value == 3);
    CHECK(Second.Value == 30);
}

TEST_CASE_METHOD(Fixture, "A value isn't merged across something that has an order", "[edit history]")
{
    Set(First, 1);
    History.Record(std::make_unique<OrderedChange>(), "Move");
    Set(First, 2);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Entries == Log{ "undo first", "undo first" });
    CHECK(First.Value == 0);

    REQUIRE(History.Redo());
    CHECK(First.Value == 2);
}

TEST_CASE_METHOD(Fixture, "A value that is set back before the step ends is no step", "[edit history]")
{
    Set(First, 1);
    History.Commit();
    REQUIRE(History.Undo());

    Set(First, 5);
    Set(First, 0);
    CHECK_FALSE(History.Commit());

    // Nothing changed, so what was undone can be redone still
    CHECK(History.CanRedo());
}

TEST_CASE_METHOD(Fixture, "A position comes back after undo and redo, and a commit makes a new one", "[edit history]")
{
    const uint64_t start = History.Position();

    Set(First, 1);
    REQUIRE(History.Commit());
    const uint64_t first = History.Position();
    CHECK(first != start);

    Set(First, 2);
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
    Set(First, 1);
    REQUIRE(History.Commit());
    const uint64_t cutOff = History.Position();

    REQUIRE(History.Undo());
    const uint64_t start = History.Position();

    Set(First, 5);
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

    Set(First, 1);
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
        Set(First, First.Value + 1);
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

namespace
{
    // Two documents, each with a number of its own
    struct Documents : Recorder
    {
        AssetID A = Doc(1);
        AssetID B = Doc(2);
        Number Scene{ "scene", A };
        Number Asset{ "asset", B };

        // A step that changes the number
        void Edit(Number& number, std::string label = "Edit")
        {
            Set(number, number.Value + 1, std::move(label));
            REQUIRE(History.Commit());
        }
    };
}

TEST_CASE_METHOD(Documents, "A step makes the documents it touched unsaved, and leaves the others saved", "[edit history]")
{
    CHECK_FALSE(History.IsUnsaved(A));
    CHECK_FALSE(History.HasUnsaved());

    Edit(Scene);

    CHECK(History.IsUnsaved(A));
    CHECK_FALSE(History.IsUnsaved(B));
    CHECK(History.Unsaved() == std::vector{ A });

    // Saved, the position is where it is now
    History.MarkSaved(A);
    CHECK_FALSE(History.IsUnsaved(A));
    CHECK_FALSE(History.HasUnsaved());

    Edit(Scene);
    CHECK(History.IsUnsaved(A));

    // Back at the saved position it is as saved, and redone it isn't
    REQUIRE(History.Undo());
    CHECK_FALSE(History.IsUnsaved(A));

    REQUIRE(History.Redo());
    CHECK(History.IsUnsaved(A));
}

TEST_CASE_METHOD(Documents, "Undoing before the first step puts a document back as saved", "[edit history]")
{
    Edit(Scene);
    REQUIRE(History.IsUnsaved(A));

    REQUIRE(History.Undo());
    CHECK_FALSE(History.IsUnsaved(A));

    REQUIRE(History.Redo());
    CHECK(History.IsUnsaved(A));
}

TEST_CASE_METHOD(Documents, "A step that only touches another document leaves a saved one saved", "[edit history]")
{
    Edit(Scene);
    History.MarkSaved(A);

    // The exact case a position alone gets wrong: steps of an asset after the scene was saved
    Edit(Asset);
    Edit(Asset);

    CHECK_FALSE(History.IsUnsaved(A));
    CHECK(History.IsUnsaved(B));

    REQUIRE(History.Undo());
    REQUIRE(History.Undo());
    CHECK_FALSE(History.IsUnsaved(A));
    CHECK_FALSE(History.IsUnsaved(B));

    // Back past the scene's own step
    REQUIRE(History.Undo());
    CHECK(History.IsUnsaved(A));
}

TEST_CASE_METHOD(Documents, "A document marked unsaved stays so until it is saved", "[edit history]")
{
    Edit(Asset);
    History.MarkSaved(B);

    History.MarkUnsaved(B);
    CHECK(History.IsUnsaved(B));

    REQUIRE(History.Undo());
    CHECK(History.IsUnsaved(B));

    REQUIRE(History.Redo());
    CHECK(History.IsUnsaved(B));

    History.MarkSaved(B);
    CHECK_FALSE(History.IsUnsaved(B));

    // A document the history never heard of is saved until it is marked
    CHECK_FALSE(History.IsUnsaved(Doc(9)));
    History.MarkUnsaved(Doc(9));
    CHECK(History.IsUnsaved(Doc(9)));
}

TEST_CASE_METHOD(Documents, "A document saved among the steps that are cut off is saved at the fork if none of them up to it touched it", "[edit history]")
{
    Edit(Scene);            // 1, touches A
    History.MarkSaved(B);   // at 1, which no step touched it up to
    Edit(Asset);            // 2, touches B

    REQUIRE(History.Undo());
    REQUIRE(History.Undo());

    // A step of the scene cuts off 1 and 2
    Edit(Scene);

    // B was as saved before them, which is where the history forks, and it is as it was there
    CHECK_FALSE(History.IsUnsaved(B));
    CHECK(History.IsUnsaved(A));

    REQUIRE(History.Undo());
    CHECK_FALSE(History.IsUnsaved(B));
}

TEST_CASE_METHOD(Documents, "A document saved among the steps that are cut off is unsaved if one of them up to it touched it", "[edit history]")
{
    Edit(Asset);            // 1, touches B
    History.MarkSaved(B);   // at 1

    REQUIRE(History.Undo());

    // What it was saved as can't be got to any more
    Edit(Scene);

    CHECK(History.IsUnsaved(B));

    REQUIRE(History.Undo());
    CHECK(History.IsUnsaved(B));
}

TEST_CASE_METHOD(Documents, "A document saved at the base is as saved after the oldest step is dropped, if that step didn't touch it", "[edit history]")
{
    History.MarkSaved(A);

    for (size_t i = 0; i < EditHistory::kMaxSteps + 1; ++i)
        Edit(Asset);

    CHECK_FALSE(History.IsUnsaved(A));
    CHECK(History.IsUnsaved(B));

    while (History.Undo()) {}
    CHECK_FALSE(History.IsUnsaved(A));
}

TEST_CASE_METHOD(Documents, "A document saved at the base is unsaved after the oldest step is dropped, if that step touched it", "[edit history]")
{
    Edit(Scene);

    for (size_t i = 0; i < EditHistory::kMaxSteps; ++i)
        Edit(Asset);

    // The scene's step is gone, and with it the way back to where it was saved
    while (History.Undo()) {}
    CHECK(History.IsUnsaved(A));
}

TEST_CASE_METHOD(Documents, "Clearing keeps what is unsaved as unsaved and drops the rest", "[edit history]")
{
    Edit(Scene);
    Edit(Asset);
    History.MarkSaved(B);

    REQUIRE(History.IsUnsaved(A));
    REQUIRE_FALSE(History.IsUnsaved(B));

    History.Clear();

    CHECK(History.IsUnsaved(A));
    CHECK_FALSE(History.IsUnsaved(B));

    // No step can return it to saved
    Edit(Scene);
    REQUIRE(History.Undo());
    CHECK(History.IsUnsaved(A));
}

TEST_CASE_METHOD(Documents, "Forgetting a document drops it", "[edit history]")
{
    Edit(Scene);
    REQUIRE(History.IsUnsaved(A));

    History.Forget(A);
    CHECK_FALSE(History.IsUnsaved(A));
}

TEST_CASE_METHOD(Documents, "No step from before a document's file was read leads to what the file says", "[edit history]")
{
    Edit(Asset);
    History.MarkSaved(B);

    History.MarkRead(B);
    CHECK_FALSE(History.IsUnsaved(B));

    REQUIRE(History.Undo());
    CHECK(History.IsUnsaved(B));
    REQUIRE(History.Redo());
    CHECK(History.IsUnsaved(B));

    // A step of another document has nothing to do with it
    History.MarkRead(B);
    Edit(Scene);
    REQUIRE(History.Undo());
    CHECK_FALSE(History.IsUnsaved(B));

    // One from after it does lead back
    Edit(Asset);
    CHECK(History.IsUnsaved(B));
    REQUIRE(History.Undo());
    CHECK_FALSE(History.IsUnsaved(B));
}

TEST_CASE_METHOD(Documents, "A step of a document that is gone leaves nothing unsaved, and does again once it is back", "[edit history]")
{
    Edit(Asset);
    Asset.Gone = true;
    History.Forget(B);

    REQUIRE(History.Undo());
    CHECK_FALSE(History.HasUnsaved());

    Asset.Gone = false;
    REQUIRE(History.Redo());
    CHECK(History.IsUnsaved(B));
}

TEST_CASE_METHOD(Documents, "What is being recorded makes its document unsaved, unless it ends where it started", "[edit history]")
{
    Set(Scene, 1);
    CHECK(History.IsUnsaved(A));
    CHECK(History.HasUnsaved());
    CHECK(History.Unsaved() == std::vector{ A });

    Set(Scene, 0);
    CHECK_FALSE(History.Commit());
    CHECK_FALSE(History.IsUnsaved(A));
    CHECK_FALSE(History.HasUnsaved());
    CHECK(History.Unsaved().empty());
}

TEST_CASE_METHOD(Documents, "Clearing keeps the document of what is being recorded unsaved", "[edit history]")
{
    Set(Scene, 1);
    History.Clear();

    CHECK(History.IsUnsaved(A));
    CHECK_FALSE(History.CanUndo());
}

TEST_CASE_METHOD(Documents, "Forgetting a document drops what is being recorded of it, and nothing else", "[edit history]")
{
    Set(Scene, 1);
    Set(Asset, 1);
    History.Forget(A);

    CHECK_FALSE(History.IsUnsaved(A));
    CHECK(History.IsUnsaved(B));

    REQUIRE(History.Commit());
    REQUIRE(History.Undo());
    CHECK(Entries == Log{ "undo asset" });
}

TEST_CASE_METHOD(Documents, "A step is called what the first change that is left in it is", "[edit history]")
{
    CHECK(History.UndoLabel().empty());
    CHECK(History.RedoLabel().empty());

    Set(Scene, 1, "Rename");
    Edit(Asset, "Move");

    CHECK(History.UndoLabel() == "Rename");
    CHECK(History.RedoLabel().empty());

    // The first one ends where it started, so it isn't in the step
    Set(Scene, 5, "Rename");
    Set(Asset, 5, "Assign");
    Set(Scene, 1, "Rename");
    REQUIRE(History.Commit());
    CHECK(History.UndoLabel() == "Assign");

    REQUIRE(History.Undo());
    CHECK(History.UndoLabel() == "Rename");
    CHECK(History.RedoLabel() == "Assign");

    REQUIRE(History.Undo());
    CHECK(History.UndoLabel().empty());
    CHECK(History.RedoLabel() == "Rename");
}

TEST_CASE_METHOD(Documents, "A step with a change that is refused is neither undone nor redone in part", "[edit history]")
{
    bool refused = false;
    History.Record(std::make_unique<RefusableChange>(refused), "Unpack");
    Set(Scene, 1);
    REQUIRE(History.Commit());

    refused = true;
    CHECK_FALSE(History.Undo());
    CHECK(History.CanUndo());
    CHECK(Scene.Value == 1);
    CHECK(Entries.empty());

    refused = false;
    REQUIRE(History.Undo());

    refused = true;
    CHECK_FALSE(History.Redo());
    CHECK(History.CanRedo());
    CHECK(Scene.Value == 0);

    refused = false;
    REQUIRE(History.Redo());
    CHECK(Scene.Value == 1);
}

TEST_CASE_METHOD(Fixture, "A branch without steps gives back undo and redo as they were", "[edit history]")
{
    Set(First, 1, "One");
    History.Commit();
    Set(First, 2, "Two");
    History.Commit();
    REQUIRE(History.Undo());
    const uint64_t position = History.Position();

    History.BeginBranch();
    CHECK_FALSE(History.CanUndo());
    CHECK_FALSE(History.CanRedo());
    CHECK(History.Position() == position);
    History.EndBranch();

    CHECK(History.Position() == position);
    CHECK(History.UndoLabel() == "One");
    CHECK(History.RedoLabel() == "Two");
}

TEST_CASE_METHOD(Documents, "The steps of a branch follow the older ones, with what is saved", "[edit history]")
{
    Edit(Scene, "Before");
    History.MarkSaved(A);
    Edit(Asset, "Cut off");
    REQUIRE(History.Undo());

    History.BeginBranch();
    Edit(Asset, "Meanwhile");

    // Nothing from before is reached
    REQUIRE(History.Undo());
    CHECK_FALSE(History.CanUndo());
    CHECK_FALSE(History.IsUnsaved(B));
    REQUIRE(History.Redo());
    History.EndBranch();

    CHECK(History.UndoLabel() == "Meanwhile");
    CHECK_FALSE(History.CanRedo());
    CHECK(History.IsUnsaved(B));
    CHECK_FALSE(History.IsUnsaved(A));

    REQUIRE(History.Undo());
    CHECK(History.UndoLabel() == "Before");
    CHECK_FALSE(History.IsUnsaved(B));
    REQUIRE(History.Undo());
    CHECK(History.IsUnsaved(A));
}

TEST_CASE_METHOD(Fixture, "A branch pushes out the oldest steps only once it ends", "[edit history]")
{
    for (size_t i = 0; i < EditHistory::kMaxSteps; ++i)
    {
        Set(First, First.Value + 1);
        History.Commit();
    }

    History.BeginBranch();
    Set(Second, 1);
    History.Commit();
    History.EndBranch();

    size_t undone = 0;
    while (History.Undo())
        ++undone;

    CHECK(undone == EditHistory::kMaxSteps);
    CHECK(First.Value == 1);
}

TEST_CASE_METHOD(Fixture, "A branch that dropped a step of its own leaves no gap after the older ones", "[edit history]")
{
    Set(First, 1);
    History.Commit();

    History.BeginBranch();
    for (int i = 1; i <= static_cast<int>(EditHistory::kMaxSteps) + 1; ++i)
    {
        Set(Second, i);
        History.Commit();
    }

    // Undone and edited, so that the older step would fit in again
    for (int i = 0; i < 10; ++i)
        REQUIRE(History.Undo());

    Set(First, 2);
    History.Commit();
    History.EndBranch();

    while (History.Undo())
    {
    }

    // The older step would take back First and leave Second at what its dropped step made it
    CHECK(First.Value == 1);
    CHECK(Second.Value == 1);
}

TEST_CASE_METHOD(Fixture, "Clearing in a branch forgets what was set aside too", "[edit history]")
{
    Set(First, 1);
    History.Commit();

    History.BeginBranch();
    History.Clear();
    History.EndBranch();

    CHECK_FALSE(History.CanUndo());
}
