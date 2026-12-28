#include "crimson/runtime/next/container.hpp"

#include <algorithm>
#include <utility>

#include "crimson/core/log.hpp"
#include "crimson/scene/components.hpp"

namespace crimson::next
{
    Container::~Container()
    {
        while (!m_objects.empty())
            m_objects.pop_back();
    }

    void Container::Put(ScopeObject object)
    {
        const TypeInfo* type = object.Found.Type();
        if (Has(*type))
        {
            const auto* name = m_top ? m_top.TryGet<NameComponent>() : nullptr;
            LOG_ERROR("[Game] The scope of {} has a {} already, so nobody gets the second one", name ? "'" + name->Name + "'" : "an entity", type->Name);
        }

        m_objects.push_back(std::move(object));
    }

    void Container::Forget(const MutAnyPtr& object)
    {
        std::erase_if(m_objects, [&](const ScopeObject& other) { return !other.Owner && other.Found == object; });
    }

    bool Container::Has(const TypeInfo& type) const
    {
        return std::ranges::any_of(m_objects, [&](const ScopeObject& object) { return object.Found.Type() == &type; });
    }

    const ScopeObject* Container::Find(const TypeInfo& type) const
    {
        for (const Container* scope = this; scope; scope = scope->m_above)
        {
            const auto found = std::ranges::find_if(scope->m_objects, [&](const ScopeObject& object) { return object.Found.Type() == &type; });
            if (found != scope->m_objects.end())
                return &*found;
        }

        return nullptr;
    }

    const entt::storage<InScope>* Container::Members()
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

    void Container::AddMembers(entt::entity entity)
    {
        m_members->emplace(entity);
        for (const entt::entity child : std::as_const(*m_top.GetEntities()).Get<RelationshipComponent>(entity).Children)
            AddMembers(child);
    }

    void Container::Enter(entt::entity entity)
    {
        for (Container* scope = this; scope; scope = scope->m_above)
        {
            if (scope->m_members && !scope->m_members->contains(entity))
                scope->m_members->emplace(entity);
        }
    }

    void Container::Leave(entt::entity entity)
    {
        for (Container* scope = this; scope; scope = scope->m_above)
        {
            if (scope->m_members)
                scope->m_members->remove(entity);
        }
    }
}
