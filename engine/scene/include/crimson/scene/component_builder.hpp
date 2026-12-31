#pragma once
#include <cassert>
#include <concepts>
#include <functional>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/asset_fields.hpp"
#include "crimson/reflection/type_builder.hpp"
#include "crimson/reflection/type_registry.hpp"

namespace crimson
{
    // Where the editor draws a component in the Inspector's header row instead of in a section of its own. The row draws the
    // slots in this order, so what registered first or comes first in a file doesn't decide where it is.
    enum class HeaderSlot
    {
        None,
        Toggle, // a tag that switches the entity off: a checkbox that is checked while the entity doesn't have it
        Title   // a component whose fields are drawn without labels and fill the rest of the row
    };

    // The entity loses its T soon: a running scene takes a component away only when nothing is in the middle of using it
    template <typename T>
    struct Removing {};

#ifdef CRIMSON_EDITOR
    // A ready-made setup of a component, offered by the editor when creating an entity, like a light of one type
    struct ComponentPreset
    {
        std::string Menu; // the submenu, like "Light", or empty for an entry of Create itself
        std::string Name; // the entry, and what the entity is called
        std::function<void(MutAnyPtr component, const AssetDatabase& assets)> Apply;
    };
#endif

    // What only a component has: how a registry gets, adds and removes one, and how two are copied. These are the raw
    // primitives on registries. Scene code writes through SceneEntities and Entity, which call them.
    struct ComponentInfo : TypeRole
    {
        std::function<void(entt::registry& registry, entt::entity entity)> Add; // with its fields' defaults
        std::function<void(entt::registry& registry, entt::entity entity)> Remove;

        // The entity's component, which is empty if it doesn't have it. It works on registries that can't be changed, like a
        // scene being written.
        std::function<ConstAnyPtr(const entt::registry& registry, entt::entity entity)> Find;

        // Changes the entity's component, which it has to have, through the callback, and announces it on the registry, which
        // it does every time
        std::function<void(entt::registry& registry, entt::entity entity, const std::function<void(MutAnyPtr component)>& change)> Patch;

        // Copies the component the first entity has onto the second, which gets it or has its own replaced. Nothing if the
        // first doesn't have it.
        std::function<void(const entt::registry& from, entt::entity source, entt::registry& to, entt::entity target)> Copy;

        // Says, or takes back, that the entity loses the component soon, which a C++ type does with Removing, and whether it does
        std::function<void(entt::registry& registry, entt::entity entity, bool removing)> MarkRemoving;
        std::function<bool(const entt::registry& registry, entt::entity entity)> IsRemoving;

        // Runs after its fields are set, to keep them consistent, like a spot light's inner cone inside its outer one
        std::function<void(MutAnyPtr component)> Constrain;

        [[nodiscard]] bool Has(const entt::registry& registry, entt::entity entity) const { return static_cast<bool>(Find(registry, entity)); }

#ifdef CRIMSON_EDITOR
        // Through Add Component and Remove Component, which the components every entity has, like the transform, and the ones
        // the editor makes by itself, like the name, don't have
        bool Addable = true;

        HeaderSlot Header = HeaderSlot::None;
        std::vector<ComponentPreset> Presets;
#endif
    };

    // What the type has as a component, or null if it isn't one
    [[nodiscard]] inline const ComponentInfo* ComponentOf(const TypeInfo& type) { return dynamic_cast<const ComponentInfo*>(type.Role.get()); }

    // The registered types of components, in the order they were registered, which is the order an entity's are saved and shown in
    [[nodiscard]] inline auto Components(const TypeRegistry& types)
    {
        return types.Types() | std::views::filter([](const TypeInfo& type) { return ComponentOf(type) != nullptr; });
    }

    // The same, looked up once for a walk over many entities
    [[nodiscard]] inline std::vector<std::reference_wrapper<const TypeInfo>> ListComponents(const TypeRegistry& types)
    {
        auto components = Components(types);
        return { components.begin(), components.end() };
    }

    // Describes a component, which an entity has.
    //
    //   void Describe(ComponentBuilder<LightComponent>& light)
    //   {
    //       light.Named("light", "Light").Icon("sun").Export("intensity", &LightComponent::Intensity).Range(0.0f, 1000.0f);
    //   }
    template <std::semiregular T> // made and copied as a whole, which the editor's edits and undo need
    class ComponentBuilder : public FieldsBuilder<T, ComponentBuilder<T>>
    {
    public:
        explicit ComponentBuilder(TypeInfo& type) : FieldsBuilder<T, ComponentBuilder<T>>(type), m_component(type.MakeRole<ComponentInfo>())
        {
            m_component.Add = [](entt::registry& registry, entt::entity entity) { registry.emplace<T>(entity); };
            m_component.Remove = [](entt::registry& registry, entt::entity entity) { registry.remove<T>(entity); };

            m_component.Find = [](const entt::registry& registry, entt::entity entity) -> ConstAnyPtr
            {
                if constexpr (std::is_empty_v<T>)
                {
                    // A tag has no state, so one shared value is exactly what any entity that has it has
                    static constexpr T kTag{};
                    return registry.all_of<T>(entity) ? ConstAnyPtr(&kTag) : ConstAnyPtr();
                }
                else
                {
                    return ConstAnyPtr(registry.try_get<T>(entity));
                }
            };

            m_component.Patch = [](entt::registry& registry, entt::entity entity, const std::function<void(MutAnyPtr)>& change)
            {
                if constexpr (std::is_empty_v<T>)
                {
                    // Nothing in a tag can change, but a caller that doesn't know it is one gets the same call
                    T tag;
                    change(MutAnyPtr(&tag));
                    registry.patch<T>(entity);
                }
                else
                {
                    registry.patch<T>(entity, [&](T& component) { change(MutAnyPtr(&component)); });
                }
            };

            m_component.Copy = [](const entt::registry& from, entt::entity source, entt::registry& to, entt::entity target)
            {
                if constexpr (std::is_empty_v<T>)
                {
                    if (from.all_of<T>(source))
                        to.emplace_or_replace<T>(target);
                }
                else if (const T* component = from.try_get<T>(source))
                {
                    to.emplace_or_replace<T>(target, *component);
                }
            };

            m_component.MarkRemoving = [](entt::registry& registry, entt::entity entity, bool removing)
            {
                if (removing)
                    registry.emplace_or_replace<Removing<T>>(entity);
                else
                    registry.remove<Removing<T>>(entity);
            };

            m_component.IsRemoving = [](const entt::registry& registry, entt::entity entity) { return registry.all_of<Removing<T>>(entity); };
        }

        // A dropped asset of the field's type makes an entity with this component
        ComponentBuilder& SpawnsFrom()
        {
            assert(DroppedAssetOf(*this->LastField().Type) && "Only a field with an asset is spawned from");
            return this->ForEditor(this->LastField(), [](auto& field) { field.Hints.SpawnsFrom = true; });
        }

        // A dropped asset of the field's type is set on it
        ComponentBuilder& DropTarget()
        {
            assert(DroppedAssetOf(*this->LastField().Type) && "Only a field with an asset is a drop's target");
            return this->ForEditor(this->LastField(), [](auto& field) { field.Hints.DropTarget = true; });
        }

        // Its fields are the node's own keys in scene files, not a section of their own, like the transform's
        ComponentBuilder& InlineInFile()
        {
            this->m_type.InlineInFile = true;
            return *this;
        }

        // A tag, which has no fields: one node key of its own that holds whenPresent while the entity has it, like "active"
        // while it is false. It is inline, as its key is the node's.
        ComponentBuilder& InlineFlag(std::string key, bool whenPresent) requires std::is_empty_v<T>
        {
            this->m_type.InlineInFile = true;
            this->m_type.Flag = TypeInfo::NodeFlag{ std::move(key), whenPresent };
            return *this;
        }

        // It can't be added or removed in the editor, like the transform, which every entity has, or the name, which the editor
        // gives the entities it makes
        ComponentBuilder& NotAddable()
        {
            return this->ForEditor(m_component, [](auto& component) { component.Addable = false; });
        }

        // Where the Inspector draws it in its header row. This only changes where the editor draws it, like Icon.
        ComponentBuilder& InHeader(HeaderSlot slot)
        {
            assert((slot != HeaderSlot::Toggle || std::is_empty_v<T>) && "A toggle is a tag, which is there or not");
            return this->ForEditor(m_component, [&](auto& component) { component.Header = slot; });
        }

        // Runs after its fields are set, to keep them consistent, like a spot light's inner cone inside its outer one
        ComponentBuilder& Constrain(std::function<void(T&)> constrain)
        {
            m_component.Constrain = [constrain = std::move(constrain)](MutAnyPtr component) { constrain(component.template As<T>()); };
            return *this;
        }

        // A way to set it up that the editor offers when creating an entity, in the submenu of the same menu name, or with no
        // menu name among the entries of Create itself
        ComponentBuilder& Preset(std::string menu, std::string name, std::function<void(T&, const AssetDatabase&)> apply)
        {
            return this->ForEditor(m_component, [&](auto& component)
            {
                component.Presets.push_back({
                    .Menu = std::move(menu),
                    .Name = std::move(name),
                    .Apply = [apply = std::move(apply)](MutAnyPtr target, const AssetDatabase& assets) { apply(target.As<T>(), assets); } });
            });
        }
    private:
        ComponentInfo& m_component;
    };

    // A component, which is what the public API of a scene writes. What the scene keeps for itself isn't one: the id, which is
    // written when the entity is made, the hierarchy and the links of instances.
    template <typename T>
    concept AuthoredComponent = requires(ComponentBuilder<T>& component) { Describe(component); };

    template <AuthoredComponent T>
    void Fill(TypeInfo& info, std::type_identity<T>)
    {
        ComponentBuilder<T> builder(info);
        Describe(builder);
    }
}
