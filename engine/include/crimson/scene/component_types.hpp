#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <glm/glm.hpp>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/core/color.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/entity_id.hpp"

namespace crimson
{
    class AssetDatabase;
    class AssetManager;
    class TypeRegistry;
    struct TypeRegistration;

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

    // Copies the component, if the entity has it, onto the other, replacing the one it has
    void CopyComponent(const TypeRegistration& type, Entity from, Entity to);

    // Adds the component the preset is of, and sets it up with the preset
    void ApplyPreset(const TypeRegistration& type, const ComponentPreset& preset, Entity entity, const AssetDatabase& assets);

    // A field of a registered type
    struct FieldRef
    {
        const TypeRegistration* Type = nullptr;
        size_t Field = 0;

        explicit operator bool() const { return Type != nullptr; }
    };

    // The first field that makes an entity from a dropped asset of this type, or none
    [[nodiscard]] FieldRef FindSpawnField(const TypeRegistry& registry, AssetType asset);

    // The first field of a component the entity has that a dropped asset of this type is set on, or none
    [[nodiscard]] FieldRef FindDropField(const TypeRegistry& registry, Entity entity, AssetType asset);

    // Loads the assets the entity's components refer to, for what is shown of them to be there
    void LoadComponentAssets(AssetManager& assets, Entity entity);

    // After a field of the entity's component was given a value, the way the editor does it: loads what it refers to, runs
    // the hooks of the field, which can set other fields too, loads what those refer to, then constrains the component.
    void AssignField(const TypeRegistration& type, size_t field, Entity entity, AssetManager& assets);

    // Loads the asset and sets an asset field with it, or the first entry of a list, then AssignField. A list with entries
    // is sized to them first, and one without any has nowhere to put it. Returns whether it was set.
    bool AssignAsset(const TypeRegistration& type, size_t field, Entity entity, AssetID asset, AssetManager& assets);
}
