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

#include <crimson/assets/asset_id.hpp>
#include <crimson/types/field_info.hpp>

namespace crimson::editor
{
    // One source's part of a step, which can be undone and redone
    class EditChange
    {
    public:
        virtual ~EditChange() = default;

        virtual void Undo() = 0;
        virtual void Redo() = 0;

        // The asset whose file this change makes differ, or an empty id for a change that writes no document, like a file
        // operation. Pure, so a change that forgot to say would not silently touch no document.
        [[nodiscard]] virtual AssetID Document() const = 0;
    };

    // Something editable that takes part in the history, like the scene or the assets. It records what it is about to
    // change in its own way, and hands over what did change when the step ends.
    class EditSource
    {
    public:
        virtual ~EditSource() = default;

        // Adds what changed since the last call, which may be nothing or several changes, and starts recording the next step
        virtual void Collect(std::vector<std::unique_ptr<EditChange>>& changes) = 0;

        // Forgets what was recorded since the last call
        virtual void Discard() = 0;
    };

    // Undo and redo for everything the sources hold. One step is what the sources changed between two commits, and
    // undoing applies its changes in reverse, so the sources' edits are undone in the order they were made.
    //
    // It also knows which documents each step touched and where each was saved, which tells exactly whether a document
    // is unsaved: it is not when no step between its saved position and the current one touched it.
    //
    // The sources, and anything a change refers to, have to outlive the history.
    class EditHistory
    {
    public:
        static constexpr size_t kMaxSteps = 100;

        // Sources are collected from in the order they were added
        void AddSource(EditSource& source) { m_sources.push_back(&source); }

        // Ends the step that was being recorded, which is kept if any source changed. Returns whether it was.
        bool Commit();

        // Put everything back to before the last step, or after the next one. They don't commit what is being recorded.
        bool Undo();
        bool Redo();

        [[nodiscard]] bool CanUndo() const { return m_done > 0; }
        [[nodiscard]] bool CanRedo() const { return m_done < m_steps.size(); }

        // Which state everything is in, as the id of the last step that is done, or of what came before the first one. A
        // position is never given twice, so a step that was cut off with the rest of what could be redone never matches.
        // What was saved at a position is as saved again when undo or redo comes back to it.
        [[nodiscard]] uint64_t Position() const { return m_done > 0 ? m_steps[m_done - 1].Id : m_baseId; }

        // Forgets every step and what the sources recorded, like when another scene is opened. What is unsaved stays
        // unsaved, but no step can return it to saved, and the rest is as saved.
        void Clear();

        // The document is as its file says at the current position
        void MarkSaved(AssetID document);

        // The document is unsaved until MarkSaved, whatever is undone or redone. For what was changed outside of the steps.
        void MarkUnsaved(AssetID document);

        // Whether the document was ever marked or changed, as a document that wasn't is saved
        [[nodiscard]] bool Knows(AssetID document) const { return m_saved.contains(document); }

        [[nodiscard]] bool IsUnsaved(AssetID document) const;
        [[nodiscard]] std::vector<AssetID> Unsaved() const;
        [[nodiscard]] bool HasUnsaved() const;

        // Drops what is known of the document, for one that was removed
        void Forget(AssetID document) { m_saved.erase(document); }

        // Names the step being recorded, the last one before Commit winning. A commit that makes no step drops it.
        void Label(std::string label) { m_label = std::move(label); }

        // The names of the step undo would undo and the step redo would redo, empty for one with none
        [[nodiscard]] std::string_view UndoLabel() const { return m_done > 0 ? std::string_view(m_steps[m_done - 1].Label) : std::string_view(); }
        [[nodiscard]] std::string_view RedoLabel() const { return m_done < m_steps.size() ? std::string_view(m_steps[m_done].Label) : std::string_view(); }
    private:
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

        std::vector<EditSource*> m_sources;
        std::deque<Step> m_steps;
        size_t m_done = 0; // the steps before this are done, the rest can be redone
        uint64_t m_nextId = 1;
        uint64_t m_baseId = 0; // the position before the first step, which is the one that came before it if the oldest was dropped

        // Where each document was saved, or none for one that is unsaved until it is
        std::unordered_map<AssetID, std::optional<uint64_t>> m_saved;
        std::string m_label;
    };
}
