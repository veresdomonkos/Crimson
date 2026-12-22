#pragma once
#include <cassert>
#include <concepts>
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
#include "crimson/assets/asset_fields.hpp"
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

    // What a component with no C++ type can hold in a field
    using RuntimeValue = std::variant<bool, int32_t, float, glm::vec3, Color, std::string, EntityID>;

    // Exactly one of those types, not one that converts to it
    template <typename V>
    concept RuntimeFieldValue = std::constructible_from<RuntimeValue, std::in_place_type_t<V>, V>;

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

    // What only a component has: how a registry gets, adds and removes one, and how two are copied. These are the raw
    // primitives on registries. Scene code writes through SceneEntities and Entity, which call them and are what can tell
    // an observer, and the editor can't reach a registry to skip that.
    struct ComponentFacet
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

        // Runs after its fields are set, to keep them consistent, like a spot light's inner cone inside its outer one
        std::function<void(MutAnyPtr component)> Constrain;

        [[nodiscard]] bool Has(const entt::registry& registry, entt::entity entity) const { return static_cast<bool>(Find(registry, entity)); }
    };

    // What the editor does with a component
    struct ComponentEditorHints
    {
        // Through Add Component and Remove Component, which the components every entity has, like the transform, and the ones
        // the editor makes by itself, like the name, don't have
        bool Addable = true;

        HeaderSlot Header = HeaderSlot::None;
        std::vector<ComponentPreset> Presets;
    };

    // A row of a list that the component has the entries of
    struct ListEntry
    {
        std::string Label;

        // For a list of assets, what a row with an empty value stands for, like the material that is drawn for an empty slot
        AssetID Empty;
    };

    // What the editor does with a component's field besides drawing it
    struct ComponentFieldHints
    {
        // A dropped asset of the field's type makes an entity with its component, like a mesh
        bool SpawnsFrom = false;

        // A dropped asset of the field's type is set on it, in a list on the first entry
        bool DropTarget = false;

        // The entries a list has, like one per slot of a mesh. Without this it has one row per element it holds.
        std::function<std::vector<ListEntry>(ConstAnyPtr component, const AssetManager& assets)> Entries;

        // Runs after the editor gives the field a value (FinishAssign), to set what follows from it on the component: a pick
        // in the Inspector, an asset dropped on an entity or spawned from. Not when a scene is read or on undo, so the
        // defaults it sets are set once.
        std::function<void(MutAnyPtr component, const AssetManager& assets)> WhenAssigned;
    };

    // What a type is as a component, or null if it isn't one
    [[nodiscard]] inline const ComponentFacet* ComponentOf(const TypeInfo& type) { return type.Facets.Find<ComponentFacet>(); }

    // The hints of a component or one of its fields, which are the defaults for one that was given none
    [[nodiscard]] inline const ComponentEditorHints& ComponentHintsOf(const TypeInfo& type) { return type.Facets.GetOrDefault<ComponentEditorHints>(); }
    [[nodiscard]] inline const ComponentFieldHints& ComponentHintsOf(const FieldInfo& field) { return field.Facets.GetOrDefault<ComponentFieldHints>(); }

    // The registered types of components, in the order they were registered, which is the order an entity's are saved and shown in
    [[nodiscard]] inline auto Components(const TypeRegistry& types) { return types.With<ComponentFacet>(); }

    // The component the Inspector draws in the slot of its header, or null if none is. A slot has at most one.
    [[nodiscard]] inline const TypeInfo* HeaderType(const TypeRegistry& types, HeaderSlot slot)
    {
        assert(slot != HeaderSlot::None && "Every component without a slot is in the None one");

        const TypeInfo* found = nullptr;

        for (const TypeInfo& type : Components(types))
        {
            if (ComponentHintsOf(type).Header != slot)
                continue;

            assert(!found && "Two components are in the same slot of the header");
            found = &type;
        }

        return found;
    }

    // A component, which an entity has. Made on a type's builder.
    //
    //   type.Facet<ComponentBuilder<LightComponent>>()
    //       .Icon("sun")
    //       .Field("intensity", "Intensity", &LightComponent::Intensity, { .Range = std::pair(0.0f, 1000.0f) });
    template <std::semiregular T> // made and copied as a whole, which the editor's edits and undo need
    class ComponentBuilder : public FacetBuilder<T, ComponentBuilder<T>>
    {
    public:
        explicit ComponentBuilder(TypeInfo& type) : FacetBuilder<T, ComponentBuilder<T>>(type)
        {
            ComponentFacet& facet = type.Facets.Add<ComponentFacet>();
            facet = ComponentFacet{};

            facet.Add = [](entt::registry& registry, entt::entity entity) { registry.emplace<T>(entity); };
            facet.Remove = [](entt::registry& registry, entt::entity entity) { registry.remove<T>(entity); };

            facet.Find = [](const entt::registry& registry, entt::entity entity) -> ConstAnyPtr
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
        }

        // A dropped asset of the field's type makes an entity with this component
        ComponentBuilder& SpawnsFrom()
        {
            assert(DropReferenceOf(*this->LastField().Type) && "Only a field with an asset is spawned from");
            FieldHints().SpawnsFrom = true;
            return *this;
        }

        // A dropped asset of the field's type is set on it
        ComponentBuilder& DropTarget()
        {
            assert(DropReferenceOf(*this->LastField().Type) && "Only a field with an asset is a drop's target");
            FieldHints().DropTarget = true;
            return *this;
        }

        // The entries the field's list has, which follow from the component's values
        ComponentBuilder& Entries(std::function<std::vector<ListEntry>(const T&, const AssetManager&)> entries)
        {
            assert(this->LastField().Type->Facets.template Find<ListFacet>() && "Only a list has entries");
            FieldHints().Entries = [entries = std::move(entries)](ConstAnyPtr component, const AssetManager& assets) { return entries(component.template As<T>(), assets); };
            return *this;
        }

        // Runs after the editor gives the field a value (FinishAssign)
        ComponentBuilder& WhenAssigned(std::function<void(T&, const AssetManager&)> run)
        {
            FieldHints().WhenAssigned = [run = std::move(run)](MutAnyPtr component, const AssetManager& assets) { run(component.template As<T>(), assets); };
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
            Hints().Addable = false;
            return *this;
        }

        // Both of the above: a component every entity has, whose fields are the node's own
        ComponentBuilder& PartOfNode() { return InlineInFile().NotAddable(); }

        // Where the Inspector draws it in its header row. This only changes where the editor draws it, like Icon.
        ComponentBuilder& InHeader(HeaderSlot slot)
        {
            assert((slot != HeaderSlot::Toggle || std::is_empty_v<T>) && "A toggle is a tag, which is there or not");

            Hints().Header = slot;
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
            Hints().Presets.push_back(ComponentPreset{
                .Menu = std::move(menu),
                .Name = std::move(name),
                .Apply = [apply = std::move(apply)](MutAnyPtr component, const AssetDatabase& assets) { apply(component.template As<T>(), assets); } });
            return *this;
        }
    private:
        ComponentEditorHints& Hints() { return this->m_type.Facets.template Add<ComponentEditorHints>(); }

        ComponentFieldHints& FieldHints() { return this->LastField().Facets.template Add<ComponentFieldHints>(); }
    };

    // Describes a component that only exists as data, a call for each field, with the value it starts as. The value's type
    // is what the field is, as for a C++ component, but only the types a RuntimeValue holds.
    //
    //   RegisterRuntimeComponent(types, "health", "Health").Field("max", "Max", 100.0f, { .Range = std::pair(1.0f, 1000.0f) });
    class RuntimeComponentBuilder
    {
    public:
        template <RuntimeFieldValue V>
        RuntimeComponentBuilder& Field(std::string key, std::string label, V initial, HintsOf<V> hints = {})
        {
            if (!m_type)
                return *this;

            const size_t index = m_defaults->size();
            m_defaults->push_back(std::move(initial));

            TypeBuilder<RuntimeComponent>(*m_type).Field(key, label, [index](const RuntimeComponent& component) -> const V&
            {
                return std::get<V>(component.Values[index]);
            }, hints);

            return *this;
        }

        // Whether the field declared before it means anything with the component's other values
        RuntimeComponentBuilder& VisibleIf(std::function<bool(const RuntimeComponent&)> visible)
        {
            if (m_type)
                TypeBuilder<RuntimeComponent>(*m_type).VisibleIf(std::move(visible));

            return *this;
        }

        // Shown after the row of the field declared before it
        RuntimeComponentBuilder& Tooltip(std::string_view tooltip)
        {
            if (m_type)
                TypeBuilder<RuntimeComponent>(*m_type).Tooltip(tooltip);

            return *this;
        }

        // The registered type, or null if the id was taken
        [[nodiscard]] const TypeInfo* Type() const { return m_type; }
        explicit operator bool() const { return m_type != nullptr; }
    private:
        friend RuntimeComponentBuilder RegisterRuntimeComponent(TypeRegistry& types, std::string id, std::string name);

        // Nothing if the id was taken, and then no field is added
        explicit RuntimeComponentBuilder(TypeInfo* type) : m_type(type) {}

        TypeInfo* m_type;

        // What each field starts as, which a component added gets, and a reset goes back to
        std::shared_ptr<std::vector<RuntimeValue>> m_defaults = std::make_shared<std::vector<RuntimeValue>>();
    };

    // Registers a component that only exists as data, like a script's, which the registry owns. Its builder is empty if the id
    // was taken. Its pointers have the type that was made for it, as it is the one that says which fields a component has.
    [[nodiscard]] RuntimeComponentBuilder RegisterRuntimeComponent(TypeRegistry& types, std::string id, std::string name);
}
