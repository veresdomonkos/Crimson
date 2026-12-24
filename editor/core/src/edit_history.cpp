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
        m_now.Steps.erase(m_now.Steps.begin() + static_cast<std::ptrdiff_t>(m_now.Done), m_now.Steps.end());
        m_now.Steps.push_back(std::move(step));
        m_now.Done = m_now.Steps.size();

        DropOldest();
        return true;
    }

    void EditHistory::DropOldest()
    {
        while (m_now.Steps.size() > kMaxSteps)
        {
            // What it left is where undo stops now
            m_now.BaseId = m_now.Steps.front().Id;
            m_now.Steps.pop_front();
            --m_now.Done;
        }
    }

    void EditHistory::BeginBranch()
    {
        assert(!m_before && "There is one branch at a time");
        Commit();

        // The position stays, as nothing changed
        const uint64_t position = Position();
        m_before = std::exchange(m_now, Timeline{ .BaseId = position });
    }

    void EditHistory::EndBranch()
    {
        assert(m_before && "Only a branch that was begun ends");
        Commit();

        Timeline branch = std::exchange(m_now, std::move(*m_before));
        m_before.reset();

        // It dropped a step of its own, so nothing older leads up to the oldest it has left
        if (branch.BaseId != Position())
        {
            m_now = std::move(branch);
            return;
        }

        if (branch.Steps.empty())
            return;

        // What could be redone goes, as after any edit
        m_now.Steps.erase(m_now.Steps.begin() + static_cast<std::ptrdiff_t>(m_now.Done), m_now.Steps.end());
        std::ranges::move(branch.Steps, std::back_inserter(m_now.Steps));
        m_now.Done += branch.Done;

        DropOldest();
    }

    bool EditHistory::Undo()
    {
        assert(m_recording.empty() && "What is being recorded is the last edit, so it has to be a step first");

        if (!CanUndo())
            return false;

        // All of the step or none of it, so no state stands for a content with half of one
        const std::vector<StepChange>& changes = m_now.Steps[m_now.Done - 1].Changes;
        if (!std::ranges::all_of(changes, [](const StepChange& change) { return change.Change->CanUndo(); }))
            return false;

        --m_now.Done;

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

        const std::vector<StepChange>& changes = m_now.Steps[m_now.Done].Changes;
        if (!std::ranges::all_of(changes, [](const StepChange& change) { return change.Change->CanRedo(); }))
            return false;

        ++m_now.Done;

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

        m_now = Timeline{ .BaseId = m_nextId++ };

        if (m_before)
            m_before = Timeline{ .BaseId = m_now.BaseId };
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
