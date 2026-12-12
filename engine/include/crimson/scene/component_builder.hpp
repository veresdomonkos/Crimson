#pragma once
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <entt/core/hashed_string.hpp>
#include <glm/glm.hpp>

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/asset_manager/field_builder.hpp"
#include "crimson/scene/component_registry.hpp"

namespace crimson
{
    // Describes a C++ component to the registry, a call for each field. The member's type picks the field's kind, and a
    // member of a type no FieldTraits describes doesn't compile. The fields are the FieldBuilder's, which asset documents
    // use too, and each also compares by its member.
    //
    //   registry.Register<LightComponent>("light", "Light")
    //       .Icon("sun")
    //       .Field("intensity", "Intensity", &LightComponent::Intensity, { .Range = std::pair(0.0f, 1000.0f) });
    template <typename T>
    class ComponentBuilder
    {
    public:
        using Options = FieldOptions<T>;

        explicit ComponentBuilder(ComponentType& type) : m_type(type), m_fields(type.Fields) {}

        template <typename V>
        ComponentBuilder& Field(std::string key, std::string label, V T::* member, HintsFor<T, V> hints = {}, Options options = {})
        {
            m_fields.Field(std::move(key), std::move(label), member, std::move(hints), std::move(options));

            m_type.Fields.back().Equal = [member](const void* a, const void* b)
            {
                return static_cast<const T*>(a)->*member == static_cast<const T*>(b)->*member;
            };

            m_members.push_back(&((*m_defaults).*member));
            return *this;
        }

        // Runs after the editor gives the field a value (AssignField): a pick in the Inspector, an asset dropped on an entity
        // or spawned from. Not when a scene is read or on undo, so the defaults it sets are set once. The field is declared
        // before this.
        template <typename V>
        ComponentBuilder& WhenAssigned(V T::* member, std::function<void(T&, const AssetManager&)> run)
        {
            const auto found = std::ranges::find(m_members, static_cast<const void*>(&((*m_defaults).*member)));
            assert(found != m_members.end() && "The field has to be declared before it can be given a hook");

            m_type.Assigned.push_back(AssignedHook{
                .Field = static_cast<size_t>(found - m_members.begin()),
                .Run = [run = std::move(run)](void* component, const AssetManager& assets) { run(*static_cast<T*>(component), assets); } });
            return *this;
        }

        // Its fields are the node's own in scene files, and it can't be added or removed, like the transform
        ComponentBuilder& PartOfNode()
        {
            m_type.InlineInFile = true;
            m_type.Addable = false;
            return *this;
        }

        // The name of a Lucide icon, one for all of them or by the component's values
        ComponentBuilder& Icon(std::string lucideName)
        {
            m_type.Icon = [lucideName = std::move(lucideName)](const void*) -> std::string_view { return lucideName; };
            return *this;
        }

        ComponentBuilder& Icon(std::function<std::string_view(const T&)> lucideName)
        {
            m_type.Icon = [lucideName = std::move(lucideName)](const void* component) { return lucideName(*static_cast<const T*>(component)); };
            return *this;
        }

        // Runs after its fields are set, to keep them consistent, like a spot light's inner cone inside its outer one
        ComponentBuilder& Constrain(std::function<void(T&)> constrain)
        {
            m_type.Constrain = [constrain = std::move(constrain)](void* component) { constrain(*static_cast<T*>(component)); };
            return *this;
        }

        // A way to set it up that the editor offers when creating an entity, in the submenu of the same menu name
        ComponentBuilder& Preset(std::string menu, std::string name, std::function<void(T&, const AssetDatabase&)> apply)
        {
            m_type.Presets.push_back(ComponentPreset{
                .Menu = std::move(menu),
                .Name = std::move(name),
                .Apply = [apply = std::move(apply)](void* component, const AssetDatabase& assets) { apply(*static_cast<T*>(component), assets); } });
            return *this;
        }
    private:
        ComponentType& m_type;
        FieldBuilder<T> m_fields;

        // A component with its defaults and the address of each field's member in it, to find a field by its member
        std::shared_ptr<const T> m_defaults = std::make_shared<const T>();
        std::vector<const void*> m_members;
    };

    // Describes a component that only exists as data, a call for each field, with the value it starts as. The value's type
    // is what the field is, as for a C++ component, but only the types a RuntimeValue holds.
    //
    //   registry.RegisterRuntime("health", "Health").Field("max", "Max", 100.0f, { .Range = std::pair(1.0f, 1000.0f) });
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

            m_type->Fields.back().Equal = [index](const void* a, const void* b)
            {
                return static_cast<const RuntimeComponent*>(a)->Values[index] == static_cast<const RuntimeComponent*>(b)->Values[index];
            };

            return *this;
        }

        // The registered type, or null if the id was taken
        [[nodiscard]] const ComponentType* Type() const { return m_type; }
        explicit operator bool() const { return m_type != nullptr; }
    private:
        friend class ComponentRegistry;

        // Nothing if the id was taken, and then no field is added
        explicit RuntimeComponentBuilder(ComponentType* type) : m_type(type)
        {
            if (type)
                m_fields.emplace(type->Fields);
        }

        ComponentType* m_type;
        std::optional<FieldBuilder<RuntimeComponent>> m_fields;

        // What each field starts as, which a component added gets, and a reset goes back to
        std::shared_ptr<std::vector<RuntimeValue>> m_defaults = std::make_shared<std::vector<RuntimeValue>>();
    };

    template <typename T>
    ComponentBuilder<T> ComponentRegistry::Register(std::string id, std::string name)
    {
        ComponentType* type = Add(std::move(id), std::move(name));
        assert(type && "A component's id is already taken");

        type->NativeType = entt::type_hash<T>::value();
        type->Has = [](Entity entity) { return entity.HasComponent<T>(); };
        type->Get = [](Entity entity) -> void* { return entity.TryGetComponent<T>(); };
        type->Add = [](Entity entity) { entity.AddComponent<T>(); };
        type->Remove = [](Entity entity) { entity.RemoveComponent<T>(); };
        type->Peek = [](const entt::registry& registry, entt::entity entity) -> const void* { return registry.try_get<T>(entity); };

        type->Copy = [](const entt::registry& from, entt::entity source, entt::registry& to, entt::entity target)
        {
            if (const T* component = from.try_get<T>(source))
                to.emplace_or_replace<T>(target, *component);
        };

        type->Equal = [type](const entt::registry& a, entt::entity first, const entt::registry& b, entt::entity second)
        {
            const T* x = a.try_get<T>(first);
            const T* y = b.try_get<T>(second);

            if (!x || !y)
                return !x && !y;

            return std::ranges::all_of(type->Fields, [&](const FieldInfo& field) { return !field.Equal || field.Equal(x, y); });
        };

        return ComponentBuilder<T>(*type);
    }
}
