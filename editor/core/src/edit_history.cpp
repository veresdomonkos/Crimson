#include "crimson/editor/edit_history.hpp"

#include <algorithm>
#include <cassert>
#include <iterator>
#include <ranges>
#include <utility>

namespace crimson::editor
{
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
        step.Id = m_nextId++;
        step.Label = std::move(recorded.front().Label);

        for (Recorded& entry : recorded)
        {
            StepChange change{ .Change = std::move(entry.Change) };

            if (const AssetID document = change.Change->Document())
            {
                uint64_t& state = m_documents[document].Current;
                change.Before = state;
                change.After = m_nextId++;
                state = change.After;
            }

            step.Changes.push_back(std::move(change));
        }

        // What could be redone was undone before this, and goes
        m_steps.erase(m_steps.begin() + static_cast<std::ptrdiff_t>(m_done), m_steps.end());
        m_steps.push_back(std::move(step));
        m_done = m_steps.size();

        DropOldest();
        return true;
    }

    void EditHistory::DropOldest()
    {
        while (m_steps.size() > kMaxSteps)
        {
            // What it left is where undo stops now
            m_baseId = m_steps.front().Id;
            m_steps.pop_front();
            --m_done;
        }
    }

    void EditHistory::BeginBranch()
    {
        assert(!m_before && "There is one branch at a time");
        Commit();

        // The position stays, as nothing changed
        const uint64_t position = Position();
        m_before = Before{ std::exchange(m_steps, {}), std::exchange(m_done, 0), m_baseId };
        m_baseId = position;
    }

    void EditHistory::EndBranch()
    {
        assert(m_before && "Only a branch that was begun ends");
        Commit();

        std::deque<Step> since = std::exchange(m_steps, std::move(m_before->Steps));
        const size_t done = std::exchange(m_done, m_before->Done);
        m_baseId = m_before->BaseId;
        m_before.reset();

        if (since.empty())
            return;

        // What could be redone goes, as after any edit
        m_steps.erase(m_steps.begin() + static_cast<std::ptrdiff_t>(m_done), m_steps.end());
        std::ranges::move(since, std::back_inserter(m_steps));
        m_done += done;

        DropOldest();
    }

    bool EditHistory::Undo()
    {
        assert(m_recording.empty() && "What is being recorded is the last edit, so it has to be a step first");

        if (!CanUndo())
            return false;

        // All of the step or none of it, so no state stands for a content with half of one
        const std::vector<StepChange>& changes = m_steps[m_done - 1].Changes;
        if (!std::ranges::all_of(changes, [](const StepChange& change) { return change.Change->CanUndo(); }))
            return false;

        --m_done;

        for (const StepChange& change : std::views::reverse(changes))
        {
            const AssetID document = change.Change->Document();

            if (change.Change->Undo() && document)
                m_documents[document].Current = change.Before;
        }

        return true;
    }

    bool EditHistory::Redo()
    {
        assert(m_recording.empty() && "What is being recorded is the last edit, so it has to be a step first");

        if (!CanRedo())
            return false;

        const std::vector<StepChange>& changes = m_steps[m_done].Changes;
        if (!std::ranges::all_of(changes, [](const StepChange& change) { return change.Change->CanRedo(); }))
            return false;

        ++m_done;

        for (const StepChange& change : changes)
        {
            const AssetID document = change.Change->Document();

            if (change.Change->Redo() && document)
                m_documents[document].Current = change.After;
        }

        return true;
    }

    void EditHistory::Clear()
    {
        // What was being recorded was done, so its documents are unsaved
        Commit();

        std::erase_if(m_documents, [](const auto& entry) { return entry.second.IsSaved(); });

        m_steps.clear();
        m_done = 0;
        m_baseId = m_nextId++;

        if (m_before)
            m_before = Before{ .BaseId = m_baseId };
    }

    void EditHistory::MarkSaved(AssetID document)
    {
        DocumentState& state = m_documents[document];
        state.Saved = state.Current;
    }

    void EditHistory::MarkRead(AssetID document)
    {
        const uint64_t read = m_nextId++;
        m_documents[document] = { .Current = read, .Saved = read };
    }

    void EditHistory::MarkUnsaved(AssetID document)
    {
        m_documents[document].Saved.reset();
    }

    void EditHistory::Forget(AssetID document)
    {
        std::erase_if(m_recording, [document](const Recorded& recorded) { return recorded.Change->Document() == document; });

        // Its steps stay, and do something again if it comes back, which is with what its file says
        MarkRead(document);
    }

    bool EditHistory::IsUnsaved(AssetID document) const
    {
        // Not a step yet, but an edit that a file that is read again must not replace
        if (IsRecording(document))
            return true;

        const auto found = m_documents.find(document);
        return found != m_documents.end() && !found->second.IsSaved();
    }

    std::vector<AssetID> EditHistory::Unsaved() const
    {
        std::vector<AssetID> unsaved;

        for (const auto& [document, state] : m_documents)
        {
            if (!state.IsSaved())
                unsaved.push_back(document);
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
        return std::ranges::any_of(m_documents, [](const auto& entry) { return !entry.second.IsSaved(); })
            || std::ranges::any_of(m_recording, [](const Recorded& recorded) { return static_cast<bool>(recorded.Change->Document()); });
    }
}
