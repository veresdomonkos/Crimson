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

#include <crimson/types/asset_id.hpp>
#include <crimson/types/type_info.hpp>

namespace crimson::editor
{
    // One thing a step did, which can be undone and redone. It is recorded right after it was done.
    class EditChange
    {
    public:
        virtual ~EditChange() = default;

        virtual void Undo() = 0;
        virtual void Redo() = 0;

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
    // It also knows which documents each step touched and where each was saved, which tells exactly whether a document
    // is unsaved: it is not when no step between its saved position and the current one touched it, nor what is recorded and
    // not a step yet.
    //
    // What a change refers to has to be there while the change is in the history.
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
        bool Undo();
        bool Redo();

        [[nodiscard]] bool CanUndo() const { return m_done > 0; }
        [[nodiscard]] bool CanRedo() const { return m_done < m_steps.size(); }

        // Which state everything is in, as the id of the last step that is done, or of what came before the first one. A
        // position is never given twice, so a step that was cut off with the rest of what could be redone never matches.
        // What was saved at a position is as saved again when undo or redo comes back to it.
        [[nodiscard]] uint64_t Position() const { return m_done > 0 ? m_steps[m_done - 1].Id : m_baseId; }

        // Forgets every step and what is being recorded, like when another scene is opened. What is unsaved stays
        // unsaved, but no step can return it to saved, and the rest is as saved.
        void Clear();

        // The document is as its file says at the current position
        void MarkSaved(AssetID document);

        // The document is unsaved until MarkSaved, whatever is undone or redone. For what was changed outside of the steps.
        void MarkUnsaved(AssetID document);

        [[nodiscard]] bool IsUnsaved(AssetID document) const;
        [[nodiscard]] std::vector<AssetID> Unsaved() const;
        [[nodiscard]] bool HasUnsaved() const;

        // Drops what is known of the document and what is being recorded of it, for one that was removed
        void Forget(AssetID document);

        // The names of the step undo would undo and the step redo would redo, empty without one
        [[nodiscard]] std::string_view UndoLabel() const { return m_done > 0 ? std::string_view(m_steps[m_done - 1].Label) : std::string_view(); }
        [[nodiscard]] std::string_view RedoLabel() const { return m_done < m_steps.size() ? std::string_view(m_steps[m_done].Label) : std::string_view(); }
    private:
        // A change of the step being recorded
        struct Recorded
        {
            std::unique_ptr<EditChange> Change;
            std::string Label;
        };

        struct Step
        {
            uint64_t Id = 0;
            std::vector<std::unique_ptr<EditChange>> Changes;
            std::vector<AssetID> Documents; // the distinct ones the changes write
            std::string Label;
        };

        // How many steps are done at the position, or none if it is not in the history
        [[nodiscard]] std::optional<size_t> DoneAt(uint64_t position) const;

        // Whether a step in the range [first, last) of the steps touched the document
        [[nodiscard]] bool Touched(AssetID document, size_t first, size_t last) const;

        // Whether what is being recorded touches the document
        [[nodiscard]] bool IsRecording(AssetID document) const;

        std::vector<Recorded> m_recording;
        std::deque<Step> m_steps;
        size_t m_done = 0; // the steps before this are done, the rest can be redone
        uint64_t m_nextId = 1;
        uint64_t m_baseId = 0; // the position before the first step, which is the one that came before it if the oldest was dropped

        // Where each document was saved, or none for one that is unsaved until it is
        std::unordered_map<AssetID, std::optional<uint64_t>> m_saved;
    };
}
