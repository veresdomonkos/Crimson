#pragma once
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <entt/core/type_info.hpp>
#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/field_info.hpp"
#include "crimson/core/color.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/entity_id.hpp"

namespace crimson
{
    class AssetDatabase;
    class AssetManager;

    // A ready-made setup of a component, offered by the editor when creating an entity, like a light of one type
    struct ComponentPreset
    {
        std::string Menu; // the submenu, like "Light"
        std::string Name; // the entry, and what the entity is called
        std::function<void(void* component, const AssetDatabase& assets)> Apply;
    };

    // What runs after the editor gives a field a value (AssignField), to set what follows from it on the component
    struct AssignedHook
    {
        size_t Field = 0; // an index in the type's fields
        std::function<void(void* component, const AssetManager& assets)> Run;
    };

    // A kind of component, which scene files and the editor know by its fields. A C++ type registers with
    // ComponentRegistry::Register (component_builder.hpp), one that only exists as data, like a script's, with RegisterRuntime.
    struct ComponentType
    {
        std::string Id;   // in files, never to change once something was saved with it
        std::string Name; // in the editor
        std::vector<FieldInfo> Fields;

        bool Addable = true;       // through the editor's Add Component, which a transform isn't as every entity has one
        bool InlineInFile = false; // its fields are the node's own in scene files, like the transform's
        entt::id_type NativeType = 0; // of its C++ type, 0 for one that only exists as data

        std::function<bool(Entity)> Has;
        std::function<void*(Entity)> Get; // null if the entity doesn't have it
        std::function<void(Entity)> Add;  // with its fields' defaults
        std::function<void(Entity)> Remove;

        // The same as Get for registries that can't be changed, like a scene being written
        std::function<const void*(const entt::registry& registry, entt::entity entity)> Peek;

        // Copies the component the first entity has onto the second, which gets it or has its own replaced. Nothing if the
        // first doesn't have it.
        std::function<void(const entt::registry& from, entt::entity source, entt::registry& to, entt::entity target)> Copy;

        // Whether the two entities have the same component, by each field. Both not having one is the same.
        std::function<bool(const entt::registry& a, entt::entity first, const entt::registry& b, entt::entity second)> Equal;

        // Runs after its fields are set, to keep them consistent, like a spot light's inner cone inside its outer one
        std::function<void(void* component)> Constrain;

        // Run by AssignField, after a field of the hook's got a value
        std::vector<AssignedHook> Assigned;

        // The Lucide name of its icon, which can depend on its values. Empty for none.
        std::function<std::string_view(const void* component)> Icon;

        std::vector<ComponentPreset> Presets;

        // Its index in Fields, if it has one with that key
        [[nodiscard]] std::optional<size_t> FindField(std::string_view key) const;
    };

    // What a component with no C++ type can hold in a field
    using RuntimeValue = std::variant<bool, int32_t, float, glm::vec3, Color, std::string, EntityID>;

    // The values of a component with no C++ type, in the order of its fields
    struct RuntimeComponent
    {
        std::vector<RuntimeValue> Values;
    };

    // A component an entity had in its file that isn't registered, kept as it was to be saved again with it
    struct UnknownComponent
    {
        std::string Type;
        std::string Json;

        bool operator==(const UnknownComponent&) const = default;
    };

    struct UnknownComponents
    {
        std::vector<UnknownComponent> Components;
    };

    template <typename T>
    class ComponentBuilder;

    class RuntimeComponentBuilder;

    // The kinds of components scene files and the editor know. The asset manager owns one, with the engine's own
    // components in it, built on its database.
    class ComponentRegistry
    {
    public:
        explicit ComponentRegistry(const AssetDatabase& assets) : m_assets(assets) {}

        ComponentRegistry(const ComponentRegistry&) = delete;
        ComponentRegistry& operator=(const ComponentRegistry&) = delete;

        // A C++ component, whose fields are added through the builder it gives. Defined in component_builder.hpp.
        template <typename T>
        ComponentBuilder<T> Register(std::string id, std::string name);

        // A component that only exists as data. Its values are kept by the scene. The builder is of no type if the id is
        // taken, and then adds nothing.
        RuntimeComponentBuilder RegisterRuntime(std::string id, std::string name);

        [[nodiscard]] const ComponentType* Find(std::string_view id) const;

        // The type registered for a C++ component
        template <typename T>
        [[nodiscard]] const ComponentType* Find() const
        {
            for (const ComponentType& type : m_types)
            {
                if (type.NativeType == entt::type_hash<T>::value())
                    return &type;
            }

            return nullptr;
        }

        // In the order they were registered, which is the order an entity's components are saved and shown in
        [[nodiscard]] const std::deque<ComponentType>& Types() const { return m_types; }

        // What a node of a scene file has for itself, which a component's id can't be: its id, name, active, instance
        // and children, and the fields of the components that are inline
        [[nodiscard]] bool IsNodeKey(std::string_view key) const;
    private:
        ComponentType* Add(std::string id, std::string name);

        const AssetDatabase& m_assets;
        std::deque<ComponentType> m_types; // a deque, for the types to stay where they are as more are added
    };

    // The engine's own components: Transform, Light and Mesh Renderer
    void RegisterNativeComponents(ComponentRegistry& registry);

    // Copies the component, if the entity has it, onto the other, replacing the one it has
    void CopyComponent(const ComponentType& type, Entity from, Entity to);

    // Adds the component the preset is of, and sets it up with the preset
    void ApplyPreset(const ComponentType& type, const ComponentPreset& preset, Entity entity, const AssetDatabase& assets);

    // A field of a type of component
    struct FieldRef
    {
        const ComponentType* Type = nullptr;
        size_t Field = 0;

        explicit operator bool() const { return Type != nullptr; }
    };

    // The first field that makes an entity from a dropped asset of this type, or none
    [[nodiscard]] FieldRef FindSpawnField(const ComponentRegistry& registry, AssetType asset);

    // The first field of a component the entity has that a dropped asset of this type is set on, or none
    [[nodiscard]] FieldRef FindDropField(const ComponentRegistry& registry, Entity entity, AssetType asset);

    // Loads the assets the entity's components refer to, for what is shown of them to be there
    void LoadComponentAssets(AssetManager& assets, Entity entity);

    // After a field of the entity's component was given a value, the way the editor does it: loads what it refers to, runs
    // the hooks of the field, which can set other fields too, loads what those refer to, then constrains the component.
    void AssignField(const ComponentType& type, size_t field, Entity entity, AssetManager& assets);

    // Loads the asset and sets an asset field with it, or the first entry of a list, then AssignField. A list with entries
    // is sized to them first, and one without any has nowhere to put it. Returns whether it was set.
    bool AssignAsset(const ComponentType& type, size_t field, Entity entity, AssetID asset, AssetManager& assets);
}
