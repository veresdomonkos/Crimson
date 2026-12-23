#include "crimson/runtime/change_tracker.hpp"

#include <utility>

#include "crimson/runtime/system_run.hpp"
#include "scope_tree.hpp"

namespace crimson
{
    void ChangeTracker::OnAdded(entt::entity entity)
    {
        GiveTo(ReaderOf(entity), entity, m_records.emplace(entity));
    }

    void ChangeTracker::OnChanged(entt::entity entity)
    {
        Record& record = m_records.get(entity);
        if (!record.Reader || record.Unread != News::None)
            return;

        record.Unread = News::Changed;
        record.Reader->Noted.push_back(entity);
    }

    void ChangeTracker::OnRemoved(entt::entity entity)
    {
        GiveTo(nullptr, entity, m_records.get(entity));
        m_records.erase(entity);
    }

    void ChangeTracker::FindReaders(entt::entity entity)
    {
        if (m_records.contains(entity))
            GiveTo(ReaderOf(entity), entity, m_records.get(entity));

        for (const entt::entity child : m_entities.Get<RelationshipComponent>(entity).Children)
            FindReaders(child);
    }

    ChangeReader* ChangeTracker::ReaderOf(entt::entity entity)
    {
        SystemRun* run = m_scopes.RunOf(m_system, entity);
        return run ? &run->Readers[m_component] : nullptr;
    }

    void ChangeTracker::GiveTo(ChangeReader* reader, entt::entity entity, Record& record)
    {
        if (record.Reader == reader)
            return;

        // One that its reader hasn't seen yet was never there for it
        if (record.Reader && record.Unread != News::Added)
            record.Reader->Left.push_back(entity);

        record = { reader, reader ? News::Added : News::None };
        if (reader)
            reader->Noted.push_back(entity);
    }

    void ChangeTracker::Update(SystemRun& run)
    {
        BringUpToDate();

        ChangeReader& reader = run.Readers[m_component];
        reader.New.Added.clear();
        reader.New.Changed.clear();
        reader.New.Removed.clear();
        std::swap(reader.New.Removed, reader.Left);

        for (const entt::entity entity : reader.Noted)
        {
            // It can be gone or someone else's by now, or be the second note of one that came back
            if (!m_records.contains(entity))
                continue;

            Record& record = m_records.get(entity);
            if (record.Reader != &reader || record.Unread == News::None)
                continue;

            (record.Unread == News::Added ? reader.New.Added : reader.New.Changed).push_back(entity);
            record.Unread = News::None;
        }

        reader.Noted.clear();
    }
}
