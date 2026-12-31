#include "crimson/scene/scene_entities.hpp"

#include <algorithm>
#include <cassert>
#include <utility>

#include <glm/glm.hpp>

#include "crimson/core/log.hpp"
#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/code_component.hpp"
#include "crimson/reflection/type_info.hpp"

namespace crimson
{
    SceneEntities::SceneEntities()
        : m_root(Make(EntityID::Generate(), entt::null))
    {
    }

    entt::entity SceneEntities::Make(EntityID id, entt::entity parent)
    {
        const entt::entity handle = m_registry.create();

        // Before the other components, for a follower of those to know where the entity is
        if (parent != entt::null)
            m_registry.get<RelationshipComponent>(parent).Children.push_back(handle);
        m_registry.emplace<RelationshipComponent>(handle, parent);

        m_registry.emplace<IdComponent>(handle, id);
        if (id)
            m_byId.try_emplace(id, handle);

        m_registry.emplace<TransformComponent>(handle);
        m_registry.emplace<WorldTransformComponent>(handle);

        // It goes with its parent
        if (parent != entt::null && m_registry.all_of<LeavingComponent>(parent))
            m_registry.emplace<LeavingComponent>(handle);
        return handle;
    }

    Entity SceneEntities::Create(EntityID id, ConstEntity parent)
    {
        assert(parent && parent.GetEntities() == this && "Everything but the root is under another entity");

        return { Make(id, parent.GetRaw()), this };
    }

    Entity SceneEntities::Create(std::string name, EntityID id, ConstEntity parent)
    {
        const Entity entity = Create(id, parent);
        m_registry.emplace<NameComponent>(entity.GetRaw(), std::move(name));
        return entity;
    }

    void SceneEntities::Destroy(ConstEntity entity)
    {
        assert(entity.GetRaw() != m_root && "The root can't be destroyed");
        if (!entity || entity.GetRaw() == m_root)
            return;

        if (m_runner)
        {
            // First, as the runner calls code of the scene, which could move something out of it or put something in
            MarkLeaving(entity.GetRaw());
            if (!m_runner->OnDestroy(GetEntity(entity.GetRaw())))
                return;
        }

        std::erase(SiblingsOf(entity.GetRaw()), entity.GetRaw());
        DestroySubtree(entity.GetRaw());
    }

    void SceneEntities::MarkLeaving(entt::entity handle)
    {
        m_registry.emplace_or_replace<LeavingComponent>(handle);
        for (const entt::entity child : m_registry.get<RelationshipComponent>(handle).Children)
            MarkLeaving(child);
    }

    void SceneEntities::DestroySubtree(entt::entity handle)
    {
        // Taken out first, so no list names an entity that is gone
        for (const entt::entity child : std::exchange(m_registry.get<RelationshipComponent>(handle).Children, {}))
            DestroySubtree(child);

        if (const auto found = m_byId.find(Get<IdComponent>(handle).Id); found != m_byId.end() && found->second == handle)
            m_byId.erase(found);

        m_registry.destroy(handle);
    }

    void SceneEntities::Clear(EntityID root)
    {
        m_registry.clear();
        m_byId.clear();
        m_root = Make(root, entt::null);
    }

    bool SceneEntities::IsWithin(ConstEntity entity, ConstEntity other) const
    {
        // A stale handle must not reach the registry, where it would act on whatever entity now holds its slot
        if (!entity || !other)
            return false;

        for (entt::entity ancestor = entity.GetRaw(); ancestor != entt::null; ancestor = m_registry.get<RelationshipComponent>(ancestor).Parent)
        {
            if (ancestor == other.GetRaw())
                return true;
        }

        return false;
    }

    bool SceneEntities::CanBeUnder(ConstEntity entity, ConstEntity parent) const
    {
        return entity && parent && !IsWithin(parent, entity) && !entity.Has<LeavingComponent>() && !parent.Has<LeavingComponent>();
    }

    bool SceneEntities::SetParent(ConstEntity entity, ConstEntity parent)
    {
        if (!CanBeUnder(entity, parent))
            return false;

        if (entity.Get<RelationshipComponent>().Parent == parent.GetRaw())
            return true;

        const glm::mat4 world = entity.Get<WorldTransformComponent>().Matrix;

        std::erase(SiblingsOf(entity.GetRaw()), entity.GetRaw());
        m_registry.get<RelationshipComponent>(parent.GetRaw()).Children.push_back(entity.GetRaw());
        m_registry.patch<RelationshipComponent>(entity.GetRaw(), [&](RelationshipComponent& relationship) { relationship.Parent = parent.GetRaw(); });

        m_registry.replace<TransformComponent>(entity.GetRaw(), ToLocal(entity, world));
        return true;
    }

    bool SceneEntities::Move(ConstEntity entity, ConstEntity parent, size_t index)
    {
        if (!SetParent(entity, parent))
            return false;

        SetSiblingIndex(entity, index);
        return true;
    }

    void SceneEntities::SetSiblingIndex(ConstEntity entity, size_t index)
    {
        std::vector<entt::entity>& siblings = SiblingsOf(entity.GetRaw());

        std::erase(siblings, entity.GetRaw());
        siblings.insert(siblings.begin() + static_cast<std::ptrdiff_t>(std::min(index, siblings.size())), entity.GetRaw());
    }

    bool SceneEntities::Has(entt::entity handle, const TypeInfo& component) const
    {
        return ComponentOf(component)->Has(m_registry, handle);
    }

    ConstAnyPtr SceneEntities::Find(entt::entity handle, const TypeInfo& component) const
    {
        return ComponentOf(component)->Find(m_registry, handle);
    }

    void SceneEntities::Patch(entt::entity handle, const TypeInfo& component, const std::function<void(MutAnyPtr)>& change)
    {
        const ComponentInfo& info = *ComponentOf(component);
        assert(info.Has(m_registry, handle));
        info.Patch(m_registry, handle, change);
    }

    void SceneEntities::Emplace(entt::entity handle, const TypeInfo& component)
    {
        const ComponentInfo& info = *ComponentOf(component);

        if (m_runner && info.Has(m_registry, handle) && Keep(handle, component))
        {
            Patch(handle, component, [&](MutAnyPtr kept) { component.Object.Assign(kept, AnyValue::New(component).View()); });
            return;
        }

        if (RefusesAsRemoving(handle, component) || RefusesAsRequired(handle, component))
            return;

        assert(!info.Has(m_registry, handle));
        AddRequired(handle, component);
        info.Add(m_registry, handle);
        OnAdded(handle, component);
    }

    bool SceneEntities::RefusesAsRequired(entt::entity handle, const TypeInfo& component) const
    {
        if (!Has(handle, component))
            return false;

        const TypeInfo* by = RequiredBy(handle, component);
        if (!by)
            return false;

        LOG_ERROR("[Scene] The entity has {} already, as {} requires it: write it with Patch, or add it first", component.Name, by->Name);
        return true;
    }

    bool SceneEntities::IsRemoving(entt::entity handle, const TypeInfo& component) const
    {
        return ComponentOf(component)->IsRemoving(m_registry, handle);
    }

    bool SceneEntities::RefusesAsRemoving(entt::entity handle, const TypeInfo& component) const
    {
        if (!IsRemoving(handle, component))
            return false;

        LOG_ERROR("[Scene] Can't add the {} again while it is being removed: its entity has it until its OnDestroyed is over", component.Name);
        return true;
    }

    std::vector<const TypeInfo*> SceneEntities::MissingRequired(entt::entity handle, const TypeInfo& component) const
    {
        std::vector<const TypeInfo*> missing;
        std::vector<const TypeInfo*> seen{ &component }; // so two that require each other end

        const auto collect = [&](const auto& self, const TypeInfo& type) -> void
        {
            for (const NeedInfo& need : type.Needs)
            {
                if (need.From != NeedFrom::Entity || std::ranges::contains(seen, need.Type) || Has(handle, *need.Type))
                    continue;

                seen.push_back(need.Type);
                self(self, *need.Type);
                missing.push_back(need.Type);
            }
        };

        collect(collect, component);
        return missing;
    }

    void SceneEntities::AddRequired(entt::entity handle, const TypeInfo& component)
    {
        for (const TypeInfo* required : MissingRequired(handle, component))
        {
            ComponentOf(*required)->Add(m_registry, handle);
            OnAdded(handle, *required);
            KeepRequired(handle, *required);
        }

        KeepRequired(handle, component);
    }

    void SceneEntities::OnAdded(entt::entity handle, const TypeInfo& component)
    {
        const CodeComponentInfo* info = CodeComponentOf(component);
        if (!info)
            return;

        info->On(m_registry, handle)->Owner->m_entity = { handle, this };
        if (m_runner)
            m_runner->OnAdd({ handle, this }, component);
    }

    bool SceneEntities::Keep(entt::entity handle, const TypeInfo& component)
    {
        // A plain one can be kept as long as it is there, and a CodeComponent only while nothing was told yet
        if (!IsRemoving(handle, component) || (CodeComponentOf(component) && !m_runner->OnKeep({ handle, this }, component)))
            return false;

        ComponentOf(component)->MarkRemoving(m_registry, handle, false);

        KeepRequired(handle, component);
        return true;
    }

    void SceneEntities::KeepRequired(entt::entity handle, const TypeInfo& component)
    {
        if (!m_runner)
            return;

        for (const NeedInfo& need : component.Needs)
        {
            if (need.From == NeedFrom::Entity)
                Keep(handle, *need.Type);
        }
    }

    void SceneEntities::Remove(entt::entity handle, const TypeInfo& component)
    {
        const TypeInfo* const components[] = { &component };
        Remove(handle, components);
    }

    void SceneEntities::Remove(entt::entity handle, std::span<const TypeInfo* const> components)
    {
        std::vector<const TypeInfo*> had(components.begin(), components.end());
        std::erase_if(had, [&](const TypeInfo* component) { return !Has(handle, *component) || IsRemoving(handle, *component); });
        if (had.empty())
            return;

        if (const auto [object, required] = FindRequirement(handle, had); object)
        {
            LOG_ERROR("[Scene] Can't remove the {}, as the {} on the same entity requires it", required->Name, object->Name);
            return;
        }

        if (!m_runner)
        {
            TakeAway(handle, had);
            return;
        }

        for (const TypeInfo* component : had)
            ComponentOf(*component)->MarkRemoving(m_registry, handle, true);

        m_runner->OnRemove(GetEntity(handle), had);
    }

    std::vector<StoredCodeComponent> SceneEntities::TakeAway(entt::entity handle, std::span<const TypeInfo* const> components)
    {
        std::vector<StoredCodeComponent> objects;
        for (const TypeInfo* component : components)
        {
            const ComponentInfo& info = *ComponentOf(*component);
            if (!info.Has(m_registry, handle))
                continue;

            info.MarkRemoving(m_registry, handle, false);
            if (const CodeComponentInfo* object = CodeComponentOf(*component))
                objects.push_back(std::move(m_registry.storage<StoredCodeComponent>(object->Pool).get(handle)));
            info.Remove(m_registry, handle);
        }

        return objects;
    }

    MutAnyPtr SceneEntities::FindObject(entt::entity handle, const TypeInfo& object)
    {
        const StoredCodeComponent* found = CodeComponentOf(object)->On(m_registry, handle);
        return found ? found->Object : MutAnyPtr();
    }

    CodeComponent* SceneEntities::FindObjectBase(entt::entity handle, const TypeInfo& object)
    {
        const StoredCodeComponent* found = CodeComponentOf(object)->On(m_registry, handle);
        return found ? found->Owner.get() : nullptr;
    }

    const entt::sparse_set* SceneEntities::ObjectsOf(const TypeInfo& object) const
    {
        return m_registry.storage<StoredCodeComponent>(CodeComponentOf(object)->Pool);
    }

    void SceneEntities::ForEachObject(const std::function<void(Entity entity, MutAnyPtr object)>& visit)
    {
        for (auto [id, pool] : m_registry.storage())
        {
            if (pool.info() != entt::type_id<StoredCodeComponent>())
                continue;

            // In the order they came, which going through a pool the usual way turns around
            const auto& objects = static_cast<entt::storage_for_t<StoredCodeComponent>&>(pool);
            for (std::size_t index = 0; index < objects.size(); ++index)
                visit({ objects[index], this }, objects.get(objects[index]).Object);
        }
    }

    std::pair<const TypeInfo*, const TypeInfo*> SceneEntities::FindRequirement(entt::entity handle, std::span<const TypeInfo* const> components) const
    {
        for (const auto [id, pool] : m_registry.storage())
        {
            if (pool.info() != entt::type_id<StoredCodeComponent>() || !pool.contains(handle))
                continue;

            const StoredCodeComponent& object = static_cast<const entt::storage_for_t<StoredCodeComponent>&>(pool).get(handle);
            const TypeInfo& type = *object.Object.Type();
            if (object.IsRemoving || std::ranges::contains(components, &type))
                continue;

            for (const NeedInfo& need : type.Needs)
            {
                if (need.From == NeedFrom::Entity && std::ranges::contains(components, need.Type))
                    return { &type, need.Type };
            }
        }

        return {};
    }

    const TypeInfo* SceneEntities::RequiredBy(entt::entity handle, const TypeInfo& component) const
    {
        const TypeInfo* const components[] = { &component };
        return FindRequirement(handle, components).first;
    }

    void SceneEntities::CopyComponent(const TypeInfo& component, const SceneEntities& from, entt::entity source, entt::entity target)
    {
        const ComponentInfo& info = *ComponentOf(component);
        if (!info.Has(from.m_registry, source))
            return;

        const bool isNew = !info.Has(m_registry, target);
        if (!isNew && m_runner && !Keep(target, component) && RefusesAsRemoving(target, component))
            return;

        info.Copy(from.m_registry, source, m_registry, target);
        if (isNew)
            OnAdded(target, component);
    }

    std::unordered_map<EntityID, EntityID> SceneEntities::RenewIds()
    {
        assert(View<InstancedComponent>().empty() && "The ids of what is in an instance follow from its own");

        std::unordered_map<EntityID, EntityID> renewed;
        m_byId.clear();

        for (const auto [handle, identity] : m_registry.view<IdComponent>().each())
        {
            const EntityID id = EntityID::Generate();
            renewed.emplace(identity.Id, id);
            m_byId.emplace(id, handle);
            identity.Id = id;
        }

        return renewed;
    }

    ConstEntity SceneEntities::FindEntity(EntityID id) const
    {
        const auto found = m_byId.find(id);
        return found != m_byId.end() ? GetEntity(found->second) : ConstEntity{};
    }

    Entity SceneEntities::FindEntity(EntityID id)
    {
        const ConstEntity found = std::as_const(*this).FindEntity(id);
        return found ? GetEntity(found.GetRaw()) : Entity{};
    }

    Entity SceneEntities::GetEntity(entt::entity handle)
    {
        return { handle, this };
    }

    ConstEntity SceneEntities::GetEntity(entt::entity handle) const
    {
        return { handle, this };
    }

    Entity SceneEntities::GetRoot()
    {
        return { m_root, this };
    }

    ConstEntity SceneEntities::GetRoot() const
    {
        return { m_root, this };
    }

    TransformComponent SceneEntities::ToLocal(ConstEntity entity, const glm::mat4& world) const
    {
        const entt::entity parent = Get<RelationshipComponent>(entity.GetRaw()).Parent;

        TransformComponent transform = Get<TransformComponent>(entity.GetRaw());
        transform.SetFromMatrix(parent == entt::null ? world : glm::inverse(Get<WorldTransformComponent>(parent).Matrix) * world);
        return transform;
    }

    size_t SceneEntities::GetSiblingIndex(ConstEntity entity) const
    {
        const std::vector<entt::entity>& siblings = SiblingsOf(entity.GetRaw());
        return static_cast<size_t>(std::ranges::find(siblings, entity.GetRaw()) - siblings.begin());
    }

    const std::vector<entt::entity>& SceneEntities::SiblingsOf(entt::entity handle) const
    {
        assert(handle != m_root && "Nothing is next to the root");
        return m_registry.get<RelationshipComponent>(m_registry.get<RelationshipComponent>(handle).Parent).Children;
    }

    std::vector<entt::entity>& SceneEntities::SiblingsOf(entt::entity handle)
    {
        return const_cast<std::vector<entt::entity>&>(std::as_const(*this).SiblingsOf(handle));
    }
}
