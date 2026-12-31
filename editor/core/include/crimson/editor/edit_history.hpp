#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <crimson/reflection/asset_id.hpp>
#include <crimson/reflection/type_info.hpp>

namespace crimson::editor
{
    // One thing a step did, which can be undone and redone. It is recorded right after it was done.
    class EditChange
    {
    public:
        virtual ~EditChange() = default;

        // Whether it can be done now. False for one that can't although what it is of is there, like a file it needs being
        // away, which is logged. Asked of every change of a step before any of them is done, so it can't go by what the
        // others do.
        [[nodiscard]] virtual bool CanUndo() { return true; }
        [[nodiscard]] virtual bool CanRedo() { return true; }

        // Return false if they did nothing, as what the change is of is gone
        virtual bool Undo() = 0;
        virtual bool Redo() = 0;

        // Takes in a change that was made after it, if both are of the same thing, by ending where that one ends. Returns
        // whether it did, and then the other isn't needed.
        virtual bool Merge(EditChange& later) = 0;

        // Whether it only gives something a value, so that the order of it and another such change doesn't matter
        [[nodiscard]] virtual bool SetsValue() const = 0;

        // Whether it ends where it started, or has nothing left to change
        [[nodiscard]] virtual bool IsNoOp() const = 0;

        // The asset whose file this change makes differ, or an empty id for a change that writes no document, like a file
        // operation. Pure, so a change that forgot to say would not silently touch no document.
        [[nodiscard]] virtual AssetID Document() const = 0;
    };

    // Undo and redo for whatever records its changes here (SceneEditor, AssetEditor). One step is what was recorded between
    // two commits, and undoing it undoes its changes in reverse.
    //
    // It also knows what is unsaved. Each content a document has had is a state with an id, and the history keeps which one it
    // is in and which one its file says. It is unsaved when the two differ, or when something of it is recorded and not a
    // step yet. This is all that changes them:
    // - Each change of a step gives its document a new state. Undoing it leads back to the state before it, redoing it to
    //   the one after, so what was saved is as saved again when its state comes back. A change of what is gone leaves the
    //   state, and a step with a change that is refused stays where it is with every state as it was.
    // - Saving makes the state it is in the one its file says (MarkSaved).
    // - Reading the file makes a new state, which the file says (MarkRead). No older step knows it, so none leads to it.
    // - A file whose change was ignored, to keep an edit, says none of the states (MarkUnsaved).
    // A changed file that doesn't import changes neither, as the asset stays the last version that did, and saving that would
    // write over what somebody may still be editing.
    //
    // What a change refers to has to be there while it can be undone or redone.
    class EditHistory
    {
    public:
        static constexpr size_t kMaxSteps = 100;

        // Adds a change that was just made to the step being recorded, or merges it into the one it goes on from, so a long
        // drag is one change. A step is called what the first of its changes is.
        void Record(std::unique_ptr<EditChange> change, std::string label);

        // Ends the step being recorded, which is kept if any of it really changed something. Returns whether it was.
        bool Commit();

        // Put everything back to before the last step, or after the next one. What is being recorded has to be committed first.
        // Returns false if there is no such step, or one of its changes is refused, and then nothing happened.
        bool Undo();
        bool Redo();

        [[nodiscard]] bool CanUndo() const { return m_now.Done > 0; }
        [[nodiscard]] bool CanRedo() const { return m_now.Done < m_now.Steps.size(); }

        // Where undo stands, as the id of the last step that is done, or of what came before the first one. A
        // position is never given twice, so a step that was cut off with the rest of what could be redone never matches.
        [[nodiscard]] uint64_t Position() const { return m_now.Position(); }

        // Sets the steps aside until EndBranch, so they can't be undone or redone meanwhile, and starts over without any
        void BeginBranch();

        // Puts the steps since BeginBranch after those from before it. Without any, those are as they were. If there were
        // so many that the first of them was dropped, those from before go too.
        void EndBranch();

        // Forgets every step and what is being recorded, also those BeginBranch set aside, like when another scene is
        // opened. What is unsaved stays unsaved, but no step can return it to saved.
        void Clear();

        // The document's file was written, and says what the document is
        void MarkSaved(AssetID document);

        // The document was replaced by what its file says
        void MarkRead(AssetID document);

        // The document's file says something it never was, so it is unsaved until MarkSaved, whatever is undone or redone
        void MarkUnsaved(AssetID document);

        [[nodiscard]] bool IsUnsaved(AssetID document) const;
        [[nodiscard]] std::vector<AssetID> Unsaved() const;
        [[nodiscard]] bool HasUnsaved() const;

        // Drops what is being recorded of the document, for one that was removed. Nothing of it is unsaved, and if it comes
        // back, it is as its file says then.
        void Forget(AssetID document);

        // The names of the step undo would undo and the step redo would redo, empty without one
        [[nodiscard]] std::string_view UndoLabel() const { return CanUndo() ? std::string_view(m_now.Steps[m_now.Done - 1].Label) : std::string_view(); }
        [[nodiscard]] std::string_view RedoLabel() const { return CanRedo() ? std::string_view(m_now.Steps[m_now.Done].Label) : std::string_view(); }
    private:
        // A change of the step being recorded
        struct Recorded
        {
            std::unique_ptr<EditChange> Change;
            std::string Label;
        };

        // A change of a step, and the states of its document that it leads between, which are 0 without one
        struct StepChange
        {
            std::unique_ptr<EditChange> Change;
            uint64_t Before = 0;
            uint64_t After = 0;
        };

        struct Step
        {
            uint64_t Id = 0;
            std::vector<StepChange> Changes;
            std::string Label;
        };

        struct DocumentState
        {
            uint64_t Current = 0;
            std::optional<uint64_t> Saved = 0; // none if the file says none of its states

            [[nodiscard]] bool IsSaved() const { return Saved == Current; }
        };

        // Steps one after another, and where undo stands in them
        struct Timeline
        {
            std::deque<Step> Steps;
            size_t Done = 0; // the steps before this are done, the rest can be redone
            uint64_t BaseId = 0; // the position before the first step, which is the one that came before it if the oldest was dropped

            [[nodiscard]] uint64_t Position() const { return Done > 0 ? Steps[Done - 1].Id : BaseId; }
        };

        void DropOldest(); // over kMaxSteps

        // Whether what is being recorded touches the document
        [[nodiscard]] bool IsRecording(AssetID document) const;

        std::vector<Recorded> m_recording;
        Timeline m_now;
        std::optional<Timeline> m_before; // set aside from BeginBranch to EndBranch
        uint64_t m_nextId = 1; // of steps, positions and states

        // One that isn't here is as its file says
        std::unordered_map<AssetID, DocumentState> m_documents;
    };
}
