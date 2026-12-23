#include "crimson/runtime/changes.hpp"

#include <cassert>
#include <utility>

namespace crimson
{
    ChangeTracker::ChangeTracker(SceneEntities& entities, const TrackedType& type, FindReader findReader)
        : m_entities(entities), m_type(type), m_findReader(std::move(findReader))
    {
        m_type.Follow(m_entities, *this);
    }

    ChangeTracker::~ChangeTracker()
    {
        m_type.Unfollow(m_entities, *this);
    }

    void ChangeTracker::OnAdded(entt::entity entity)
    {
        GiveTo(m_findReader(entity), entity, m_records.emplace(entity));
    }

    void ChangeTracker::OnChanged(entt::entity entity)
    {
        Record& record = m_records.get(entity);
        if (!record.Reader || record.Unread != News::None)
            return;

        record.Unread = News::Changed;
        record.Reader->m_noted.push_back(entity);
    }

    void ChangeTracker::OnRemoved(entt::entity entity)
    {
        GiveTo(nullptr, entity, m_records.get(entity));
        m_records.erase(entity);
    }

    void ChangeTracker::FindReaders(entt::entity entity)
    {
        if (m_records.contains(entity))
            GiveTo(m_findReader(entity), entity, m_records.get(entity));

        for (const entt::entity child : m_entities.Get<RelationshipComponent>(entity).Children)
            FindReaders(child);
    }

    void ChangeTracker::GiveTo(ComponentChanges* reader, entt::entity entity, Record& record)
    {
        if (record.Reader == reader)
            return;

        // One that its reader hasn't seen yet was never there for it
        if (record.Reader && record.Unread != News::Added)
            record.Reader->m_left.push_back(entity);

        record = { reader, reader ? News::Added : News::None };
        if (reader)
            reader->m_noted.push_back(entity);
    }

    void ChangeTracker::Take(ComponentChanges& changes)
    {
        m_type.BringUpToDate(m_entities);

        changes.m_added.clear();
        changes.m_changed.clear();
        changes.m_removed.clear();
        std::swap(changes.m_removed, changes.m_left);

        for (const entt::entity entity : changes.m_noted)
        {
            // It can be gone or someone else's by now, or be the second note of one that came back
            if (!m_records.contains(entity))
                continue;

            Record& record = m_records.get(entity);
            if (record.Reader != &changes || record.Unread == News::None)
                continue;

            (record.Unread == News::Added ? changes.m_added : changes.m_changed).push_back(entity);
            record.Unread = News::None;
        }

        changes.m_noted.clear();
    }
}
