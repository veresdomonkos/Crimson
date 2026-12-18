#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

#include <crimson/asset_manager/field_info.hpp>

namespace crimson::editor
{
    // One source's part of a step, which can be undone and redone
    class EditChange
    {
    public:
        virtual ~EditChange() = default;

        virtual void Undo() = 0;
        virtual void Redo() = 0;

        // Points the assets the change refers to at other ones, when what it refers to was replaced and undoing it would bring
        // back a reference to what is gone. Nothing for one that refers to no assets.
        virtual void RetargetReferences(const RefRetarget& retarget) { (void)retarget; }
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

        // The same for what it has recorded and not handed over yet
        virtual void RetargetReferences(const RefRetarget& retarget) { (void)retarget; }
    };

    // Undo and redo for everything the sources hold. One step is what the sources changed between two commits, and
    // undoing applies its changes in reverse, so the sources' edits are undone in the order they were made.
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

        // Points the references of every step, and of what the sources recorded, at other assets when they replaced the ones
        // referred to, as when a sub-asset was extracted to a file. Undoing goes back to the references then, so they would
        // be to what is gone.
        void RetargetReferences(const RefRetarget& retarget);

        // Forgets every step and what the sources recorded, like when another scene is opened
        void Clear();
    private:
        struct Step
        {
            uint64_t Id = 0;
            std::vector<std::unique_ptr<EditChange>> Changes;
        };

        std::vector<EditSource*> m_sources;
        std::deque<Step> m_steps;
        size_t m_done = 0; // the steps before this are done, the rest can be redone
        uint64_t m_nextId = 1;
        uint64_t m_baseId = 0; // the position before the first step, which is the one that came before it if the oldest was dropped
    };
}
