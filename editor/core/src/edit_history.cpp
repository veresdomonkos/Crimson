#include "crimson/editor/edit_history.hpp"

#include <algorithm>
#include <cassert>
#include <iterator>
#include <ranges>
#include <utility>

namespace crimson::editor
{
    std::optional<size_t> EditHistory::DoneAt(uint64_t position) const
    {
        if (position == m_baseId)
            return 0;

        const auto found = std::ranges::find(m_steps, position, &Step::Id);
        if (found == m_steps.end())
            return std::nullopt;

        return static_cast<size_t>(found - m_steps.begin()) + 1;
    }

    bool EditHistory::Touched(AssetID document, size_t first, size_t last) const
    {
        for (size_t i = first; i < last; ++i)
        {
            if (std::ranges::find(m_steps[i].Documents, document) != m_steps[i].Documents.end())
                return true;
        }

        return false;
    }

    bool EditHistory::IsRecording(AssetID document) const
    {
        return document && std::ranges::any_of(m_recording, [document](const Recorded& recorded) { return recorded.Change->Document() == document; });
    }

    void EditHistory::Record(std::unique_ptr<EditChange> change, std::string label)
    {
        for (const Recorded& earlier : std::views::reverse(m_recording))
        {
            if (earlier.Change->Merge(*change))
                return;

            // What has an order, like a move, can't be passed, and doesn't pass anything itself
            if (!earlier.Change->SetsValue() || !change->SetsValue())
                break;
        }

        m_recording.push_back({ std::move(change), std::move(label) });
    }

    bool EditHistory::Commit()
    {
        std::vector<Recorded> recorded = std::exchange(m_recording, {});
        std::erase_if(recorded, [](const Recorded& entry) { return entry.Change->IsNoOp(); });

        // Before what could be redone goes, as nothing changed
        if (recorded.empty())
            return false;

        Step step;
        step.Label = std::move(recorded.front().Label);

        for (Recorded& entry : recorded)
            step.Changes.push_back(std::move(entry.Change));

        for (const auto& change : step.Changes)
        {
            const AssetID document = change->Document();

            if (document && std::ranges::find(step.Documents, document) == step.Documents.end())
                step.Documents.push_back(document);
        }

        // A document with no position was as saved before this step, as every change of an open document is a step
        const uint64_t before = Position();

        for (const AssetID document : step.Documents)
            m_saved.try_emplace(document, before);

        // What could be redone was undone before this, and goes. What was saved among it can be put back only to the fork,
        // and only if what came between didn't touch it.
        for (auto& [document, position] : m_saved)
        {
            if (!position)
                continue;

            const std::optional<size_t> done = DoneAt(*position);
            if (!done || *done <= m_done)
                continue;

            position = Touched(document, m_done, *done) ? std::nullopt : std::optional(before);
        }

        m_steps.erase(m_steps.begin() + static_cast<std::ptrdiff_t>(m_done), m_steps.end());

        step.Id = m_nextId++;
        m_steps.push_back(std::move(step));

        if (m_steps.size() > kMaxSteps)
        {
            // What it left is where undo stops now. What was saved there is as saved there still if the dropped step left it.
            const Step& dropped = m_steps.front();

            for (auto& [document, position] : m_saved)
            {
                if (position == m_baseId)
                    position = std::ranges::find(dropped.Documents, document) != dropped.Documents.end() ? std::nullopt : std::optional(dropped.Id);
            }

            m_baseId = dropped.Id;
            m_steps.pop_front();
        }

        m_done = m_steps.size();
        return true;
    }

    bool EditHistory::Undo()
    {
        assert(m_recording.empty() && "What is being recorded is the last edit, so it has to be a step first");

        if (!CanUndo())
            return false;

        for (const auto& change : std::views::reverse(m_steps[--m_done].Changes))
            change->Undo();

        return true;
    }

    bool EditHistory::Redo()
    {
        assert(m_recording.empty() && "What is being recorded is the last edit, so it has to be a step first");

        if (!CanRedo())
            return false;

        for (const auto& change : m_steps[m_done++].Changes)
            change->Redo();

        return true;
    }

    void EditHistory::Clear()
    {
        // What was being recorded was done, so its documents are unsaved
        Commit();

        // Before the steps go, which is what tells what is unsaved
        for (auto it = m_saved.begin(); it != m_saved.end();)
        {
            if (IsUnsaved(it->first))
            {
                it->second = std::nullopt;
                ++it;
            }
            else
            {
                it = m_saved.erase(it);
            }
        }

        m_steps.clear();
        m_done = 0;
        m_baseId = m_nextId++;
    }

    void EditHistory::Forget(AssetID document)
    {
        std::erase_if(m_recording, [document](const Recorded& recorded) { return recorded.Change->Document() == document; });
        m_saved.erase(document);
    }

    void EditHistory::MarkSaved(AssetID document)
    {
        m_saved.insert_or_assign(document, Position());
    }

    void EditHistory::MarkUnsaved(AssetID document)
    {
        m_saved.insert_or_assign(document, std::nullopt);
    }

    bool EditHistory::IsUnsaved(AssetID document) const
    {
        // Not a step yet, but an edit that a file that is read again must not replace
        if (IsRecording(document))
            return true;

        const auto found = m_saved.find(document);
        if (found == m_saved.end())
            return false;

        if (!found->second)
            return true;

        if (*found->second == Position())
            return false;

        // A position the history has dropped can't be gone back to
        const std::optional<size_t> saved = DoneAt(*found->second);
        if (!saved)
            return true;

        return Touched(document, std::min(*saved, m_done), std::max(*saved, m_done));
    }

    std::vector<AssetID> EditHistory::Unsaved() const
    {
        std::vector<AssetID> unsaved;

        for (const auto& entry : m_saved)
        {
            if (IsUnsaved(entry.first))
                unsaved.push_back(entry.first);
        }

        for (const Recorded& recorded : m_recording)
        {
            const AssetID document = recorded.Change->Document();
            if (document && std::ranges::find(unsaved, document) == unsaved.end())
                unsaved.push_back(document);
        }

        std::ranges::sort(unsaved, {}, &AssetID::Bytes);
        return unsaved;
    }

    bool EditHistory::HasUnsaved() const
    {
        return std::ranges::any_of(m_saved, [this](const auto& entry) { return IsUnsaved(entry.first); })
            || std::ranges::any_of(m_recording, [](const Recorded& recorded) { return static_cast<bool>(recorded.Change->Document()); });
    }
}
