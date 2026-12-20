#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <crimson/editor/edit_history.hpp>

using crimson::AssetID;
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
        // The changes it makes write the document, or none
        FakeSource(std::string name, Log& log, AssetID document = {}) : m_name(std::move(name)), m_log(log), m_document(document) {}

        void Collect(std::vector<std::unique_ptr<EditChange>>& changes) override
        {
            if (Value != m_collected)
                changes.push_back(std::make_unique<Change>(m_name, m_log, m_document));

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
            Change(const std::string& name, Log& log, AssetID document) : m_name(name), m_log(log), m_document(document) {}

            void Undo() override { m_log.push_back("undo " + m_name); }
            void Redo() override { m_log.push_back("redo " + m_name); }

            AssetID Document() const override { return m_document; }
        private:
            std::string m_name;
            Log& m_log;
            AssetID m_document;
        };

        std::string m_name;
        Log& m_log;
        AssetID m_document;
        int m_collected = 0;
    };

    AssetID Doc(std::uint8_t number)
    {
        AssetID id;
        id.Bytes[0] = number;
        return id;
    }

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

namespace
{
    // Two documents, each with a source of its own
    struct Documents
    {
        Log Entries;
        AssetID A = Doc(1);
        AssetID B = Doc(2);
        FakeSource Scene{ "scene", Entries, A };
        FakeSource Asset{ "asset", Entries, B };
        EditHistory History;

        Documents()
        {
            History.AddSource(Scene);
            History.AddSource(Asset);
        }

        // A step that changes the document's source
        void Edit(FakeSource& source)
        {
            ++source.Value;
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
    CHECK(History.Knows(Doc(9)));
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
    CHECK_FALSE(History.Knows(B));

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
    CHECK_FALSE(History.Knows(A));
}

TEST_CASE_METHOD(Documents, "A step is named by the last label before it is committed", "[edit history]")
{
    CHECK(History.UndoLabel().empty());
    CHECK(History.RedoLabel().empty());

    History.Label("Rename");
    History.Label("Move");
    Edit(Scene);

    // Without one
    Edit(Asset);

    CHECK(History.UndoLabel().empty());
    REQUIRE(History.Undo());

    CHECK(History.UndoLabel() == "Move");
    CHECK(History.RedoLabel().empty());

    REQUIRE(History.Undo());
    CHECK(History.RedoLabel() == "Move");

    REQUIRE(History.Redo());
    CHECK(History.UndoLabel() == "Move");
}

TEST_CASE_METHOD(Documents, "A commit that makes no step drops the label", "[edit history]")
{
    History.Label("Nothing");
    CHECK_FALSE(History.Commit());

    Edit(Scene);
    CHECK(History.UndoLabel().empty());
}
