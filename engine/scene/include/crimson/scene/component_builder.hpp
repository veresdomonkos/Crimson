#pragma once
#include <algorithm>
#include <cassert>
#include <concepts>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include "crimson/assets/asset_database.hpp"
#include "crimson/core/color.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/entity_fields.hpp"
#include "crimson/scene/entity_id.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    class AssetManager;

    // A ready-made setup of a component, offered by the editor when creating an entity, like a light of one type
    struct ComponentPreset
    {
        std::string Menu; // the submenu, like "Light"
        std::string Name; // the entry, and what the entity is called
        std::function<void(MutAnyPtr component, const AssetDatabase& assets)> Apply;
    };

    // What runs after the editor gives a field a value (AssignField), to set what follows from it on the component
    struct AssignedHook
    {
        size_t Field = 0; // an index in the type's fields
        std::function<void(MutAnyPtr component, const AssetManager& assets)> Run;
    };

    // What a component with no C++ type can hold in a field
    using RuntimeValue = std::variant<bool, int32_t, float, glm::vec3, Color, std::string, EntityID>;

    // The values of a component with no C++ type, in the order of its fields. The type of a pointer to one is the script's
    // type that has the fields, which isn't this one's, so a pointer to one is never taken as a RuntimeComponent.
    struct RuntimeComponent
    {
        std::vector<RuntimeValue> Values;
    };

    // Where the editor draws a component in the Inspector's header row instead of in a section of its own. The row draws the
    // slots in this order, so what registered first or comes first in a file doesn't decide where it is.
    enum class HeaderSlot
    {
        None,
        Toggle, // a tag that switches the entity off: a checkbox that is checked while the entity doesn't have it
        Title   // a component whose fields are drawn without labels and fill the rest of the row
    };

    // What only a component has: how a registry gets, adds and removes one, and how two are compared and copied. These are the
    // raw primitives on registries. Scene code writes through SceneEntities and Entity, which call them and are what can tell
    // an observer, and the editor can't reach a registry to skip that.
    struct ComponentFacet
    {
        // Through the editor's Add Component and Remove Component, which the components every entity has, like the transform,
        // and the ones the editor makes by itself, like the name, don't have
        bool Addable = true;

        HeaderSlot Header = HeaderSlot::None;

        std::function<bool(const entt::registry& registry, entt::entity entity)> Has;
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

        // Whether the two entities have the same component, by each field. Both not having one is the same.
        std::function<bool(const entt::registry& a, entt::entity first, const entt::registry& b, entt::entity second)> Equal;

        // Runs after its fields are set, to keep them consistent, like a spot light's inner cone inside its outer one
        std::function<void(MutAnyPtr component)> Constrain;

        // Run by AssignField, after a field of the hook's got a value
        std::vector<AssignedHook> Assigned;

        std::vector<ComponentPreset> Presets;
    };

    template <>
    struct TypeDescription<ComponentFacet>
    {
        static constexpr std::string_view kId = "crimson.facet.component";
        static constexpr std::string_view kName = "Component";
    };

    // What a type is as a component, or null if it isn't one
    [[nodiscard]] inline const ComponentFacet* ComponentOf(const TypeInfo& type) { return type.Facets.Find<ComponentFacet>(); }

    // The registered types of components, in the order they were registered, which is the order an entity's are saved and shown in
    [[nodiscard]] inline auto Components(const TypeRegistry& types) { return types.With<ComponentFacet>(); }

    // The component the Inspector draws in the slot of its header, or null if none is. A slot has at most one.
    [[nodiscard]] inline const TypeInfo* HeaderType(const TypeRegistry& types, HeaderSlot slot)
    {
        assert(slot != HeaderSlot::None && "Every component without a slot is in the None one");

        const TypeInfo* found = nullptr;

        for (const TypeInfo& type : Components(types))
        {
            if (ComponentOf(type)->Header != slot)
                continue;

            assert(!found && "Two components are in the same slot of the header");
            found = &type;
        }

        return found;
    }

    namespace detail
    {
        // Whether the two entities have equal components, where both not having one is equal, and one having it and the other
        // not is not
        [[nodiscard]] inline bool ComponentsEqual(const TypeInfo& type, ConstAnyPtr first, ConstAnyPtr second)
        {
            if (!first || !second)
                return !first && !second;

            return type.Value->Equal(first, second);
        }
    }

    // A component, which an entity has. Made on a type's builder.
    //
    //   type.Facet<ComponentBuilder<LightComponent>>()
    //       .Icon("sun")
    //       .Field("intensity", "Intensity", &LightComponent::Intensity, { .Range = std::pair(0.0f, 1000.0f) });
    template <typename T>
    class ComponentBuilder : public FacetBuilder<T, ComponentBuilder<T>>
    {
    public:
        explicit ComponentBuilder(TypeInfo& type) : FacetBuilder<T, ComponentBuilder<T>>(type)
        {
            static_assert(std::copyable<T> && std::default_initializable<T>, "A component is made and copied as a whole, which the editor's edits and undo need");

            ComponentFacet& facet = type.Facets.Add<ComponentFacet>();
            facet = ComponentFacet{};
            const TypeInfo* self = &type;

            facet.Has = [](const entt::registry& registry, entt::entity entity) { return registry.all_of<T>(entity); };
            facet.Add = [](entt::registry& registry, entt::entity entity) { registry.emplace<T>(entity); };
            facet.Remove = [](entt::registry& registry, entt::entity entity) { registry.remove<T>(entity); };

            const auto find = [](const entt::registry& registry, entt::entity entity) -> ConstAnyPtr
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

            facet.Find = find;

            facet.Patch = [](entt::registry& registry, entt::entity entity, const std::function<void(MutAnyPtr)>& change)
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

            facet.Copy = [](const entt::registry& from, entt::entity source, entt::registry& to, entt::entity target)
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

            facet.Equal = [self, find](const entt::registry& a, entt::entity first, const entt::registry& b, entt::entity second)
            {
                return detail::ComponentsEqual(*self, find(a, first), find(b, second));
            };
        }

        // Runs after the editor gives the field a value (AssignField): a pick in the Inspector, an asset dropped on an entity
        // or spawned from. Not when a scene is read or on undo, so the defaults it sets are set once. The field is declared
        // before this.
        template <typename V>
        ComponentBuilder& WhenAssigned(V T::* member, std::function<void(T&, const AssetManager&)> run)
        {
            const auto found = std::ranges::find(m_members, OffsetOf(member));
            assert(found != m_members.end() && "The field has to be declared before it can be given a hook");

            this->m_type.Facets.template Add<ComponentFacet>().Assigned.push_back(AssignedHook{
                .Field = static_cast<size_t>(found - m_members.begin()),
                .Run = [run = std::move(run)](MutAnyPtr component, const AssetManager& assets) { run(component.template As<T>(), assets); } });
            return *this;
        }

        // Its fields are the node's own keys in scene files, not a section of their own, like the transform's
        ComponentBuilder& InlineInFile()
        {
            this->m_type.InlineInFile = true;
            return *this;
        }

        // A tag, which has no fields: one node key of its own that holds whenPresent while the entity has it, like "active"
        // while it is false. It is inline, as its key is the node's.
        ComponentBuilder& InlineFlag(std::string key, bool whenPresent)
        {
            static_assert(std::is_empty_v<T>, "Only a tag, which has no fields, is kept as a flag");

            this->m_type.InlineInFile = true;
            this->m_type.Flag = TypeInfo::NodeFlag{ std::move(key), whenPresent };
            return *this;
        }

        // It can't be added or removed in the editor, like the transform, which every entity has, or the name, which the editor
        // gives the entities it makes
        ComponentBuilder& NotAddable()
        {
            this->m_type.Facets.template Add<ComponentFacet>().Addable = false;
            return *this;
        }

        // Both of the above: a component every entity has, whose fields are the node's own
        ComponentBuilder& PartOfNode() { return InlineInFile().NotAddable(); }

        // Where the Inspector draws it in its header row. This only changes where the editor draws it, like Icon.
        ComponentBuilder& InHeader(HeaderSlot slot)
        {
            assert((slot != HeaderSlot::Toggle || std::is_empty_v<T>) && "A toggle is a tag, which is there or not");

            this->m_type.Facets.template Add<ComponentFacet>().Header = slot;
            return *this;
        }

        // Runs after its fields are set, to keep them consistent, like a spot light's inner cone inside its outer one
        ComponentBuilder& Constrain(std::function<void(T&)> constrain)
        {
            this->m_type.Facets.template Add<ComponentFacet>().Constrain = [constrain = std::move(constrain)](MutAnyPtr component) { constrain(component.template As<T>()); };
            return *this;
        }

        // A way to set it up that the editor offers when creating an entity, in the submenu of the same menu name
        ComponentBuilder& Preset(std::string menu, std::string name, std::function<void(T&, const AssetDatabase&)> apply)
        {
            this->m_type.Facets.template Add<ComponentFacet>().Presets.push_back(ComponentPreset{
                .Menu = std::move(menu),
                .Name = std::move(name),
                .Apply = [apply = std::move(apply)](MutAnyPtr component, const AssetDatabase& assets) { apply(component.template As<T>(), assets); } });
            return *this;
        }
    private:
        friend class FacetBuilder<T, ComponentBuilder<T>>;

        // Each field is found by its member
        template <typename V>
        void FieldAdded(V T::* member)
        {
            m_members.push_back(OffsetOf(member));
        }

        // Where a member is in the component, which names it the same through any pointer to a member
        template <typename V>
        std::ptrdiff_t OffsetOf(V T::* member) const
        {
            return reinterpret_cast<const std::byte*>(&((*m_defaults).*member)) - reinterpret_cast<const std::byte*>(m_defaults.get());
        }

        // A component with its defaults and the offset of each field's member in it, to find a field by its member
        std::shared_ptr<const T> m_defaults = std::make_shared<const T>();
        std::vector<std::ptrdiff_t> m_members;
    };

    // Describes a component that only exists as data, a call for each field, with the value it starts as. The value's type
    // is what the field is, as for a C++ component, but only the types a RuntimeValue holds.
    //
    //   RegisterRuntimeComponent(types, "health", "Health").Field("max", "Max", 100.0f, { .Range = std::pair(1.0f, 1000.0f) });
    class RuntimeComponentBuilder
    {
    public:
        using Options = FieldOptions<RuntimeComponent>;

        template <typename V>
        RuntimeComponentBuilder& Field(std::string key, std::string label, V initial, HintsFor<RuntimeComponent, V> hints = {}, Options options = {})
        {
            if (!m_type)
                return *this;

            const size_t index = m_defaults->size();
            m_defaults->push_back(std::move(initial));

            m_fields->template FieldAt<V>(
                std::move(key), std::move(label),
                [index](auto& component) -> auto& { return std::get<V>(component.Values[index]); },
                [defaults = m_defaults] { return RuntimeComponent{ *defaults }; },
                std::move(hints), std::move(options));

            return *this;
        }

        // The registered type, or null if the id was taken
        [[nodiscard]] const TypeInfo* Type() const { return m_type; }
        explicit operator bool() const { return m_type != nullptr; }
    private:
        friend RuntimeComponentBuilder RegisterRuntimeComponent(TypeRegistry& types, std::string id, std::string name);

        // Nothing if the id was taken, and then no field is added
        explicit RuntimeComponentBuilder(TypeInfo* type) : m_type(type)
        {
            if (type)
                m_fields.emplace(*type);
        }

        TypeInfo* m_type;
        std::optional<FieldBuilder<RuntimeComponent>> m_fields;

        // What each field starts as, which a component added gets, and a reset goes back to
        std::shared_ptr<std::vector<RuntimeValue>> m_defaults = std::make_shared<std::vector<RuntimeValue>>();
    };

    // Registers a component that only exists as data, like a script's, which the registry owns. Its builder is empty if the id
    // was taken. Its pointers have the type that was made for it, as it is the one that says which fields a component has.
    [[nodiscard]] RuntimeComponentBuilder RegisterRuntimeComponent(TypeRegistry& types, std::string id, std::string name);
}
