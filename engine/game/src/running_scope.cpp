#include "crimson/game/running_scope.hpp"

#include <algorithm>
#include <utility>

#include "crimson/core/log.hpp"
#include "crimson/scene/components.hpp"

namespace crimson
{
    RunningScope::~RunningScope()
    {
        while (!m_objects.empty())
            m_objects.pop_back();
    }

    void RunningScope::Put(Injectable object)
    {
        const TypeInfo* type = object.InjectedAs.Type();
        if (Has(*type))
        {
            const auto* name = m_top ? m_top.TryGet<NameComponent>() : nullptr;
            LOG_ERROR("[Game] The scope of {} has a {} already, so nobody gets the second one", name ? "'" + name->Name + "'" : "an entity", type->Name);
        }

        m_objects.push_back(std::move(object));
    }

    void RunningScope::Forget(const MutAnyPtr& object)
    {
        std::erase_if(m_objects, [&](const Injectable& other) { return !other.Owner && other.Object == object; });
    }

    bool RunningScope::Has(const TypeInfo& type) const
    {
        return std::ranges::any_of(m_objects, [&](const Injectable& object) { return object.InjectedAs.Type() == &type; });
    }

    const Injectable* RunningScope::Find(const TypeInfo& type) const
    {
        for (const RunningScope* scope = this; scope; scope = scope->m_above)
        {
            const auto found = std::ranges::find_if(scope->m_objects, [&](const Injectable& object) { return object.InjectedAs.Type() == &type; });
            if (found != scope->m_objects.end())
                return &*found;
        }

        return nullptr;
    }

    const entt::storage<InScope>* RunningScope::Members()
    {
        if (!m_above)
            return nullptr;

        if (!m_members)
        {
            m_members = std::make_unique<entt::storage<InScope>>();
            AddMembers(m_top.GetRaw());
        }

        return m_members.get();
    }

    void RunningScope::AddMembers(entt::entity entity)
    {
        m_members->emplace(entity);
        for (const entt::entity child : std::as_const(*m_top.GetEntities()).Get<RelationshipComponent>(entity).Children)
            AddMembers(child);
    }

    void RunningScope::Enter(entt::entity entity)
    {
        for (RunningScope* scope = this; scope; scope = scope->m_above)
        {
            if (scope->m_members && !scope->m_members->contains(entity))
                scope->m_members->emplace(entity);
        }
    }

    void RunningScope::Leave(entt::entity entity)
    {
        for (RunningScope* scope = this; scope; scope = scope->m_above)
        {
            if (scope->m_members)
                scope->m_members->remove(entity);
        }
    }
}
