#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/entity.hpp"

namespace crimson
{
    class AssetManager;
    struct TypeInfo;

    // A component an entity had in its file that isn't registered, kept as it was to be saved again with it
    struct UnknownComponent
    {
        std::string TypeId;
        std::string Json;

        bool operator==(const UnknownComponent&) const = default;
    };

    struct UnknownComponents
    {
        std::vector<UnknownComponent> Components;
    };

    // Copies the component, if the entity has it, onto the other, replacing the one it has
    void CopyComponent(const TypeInfo& type, ConstEntity from, Entity to);

    // Edits a copy of the entity's component, which it has to have, and writes it back only if the edit changed it, as one
    // Patch. This is the rule for every edit that is made on a copy, like a widget's: a frame that changes nothing writes
    // nothing. Returns whether it wrote.
    bool PatchIfChanged(Entity entity, const TypeInfo& component, const std::function<void(MutAnyPtr)>& edit);

    // Loads the assets the component refers to, for what is shown of it to be there
    void LoadReferences(AssetManager& assets, ConstAnyPtr component);

    // Loads the assets the entity's components refer to
    void LoadComponentAssets(AssetManager& assets, ConstEntity entity);
}
