#pragma once
#include <functional>
#include <string_view>
#include <unordered_set>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/material.hpp"
#include "crimson/renderer/material_properties.hpp"
#include "crimson/renderer/shader_interface.hpp"

namespace crimson
{
    // Which problems of a material were warned about, so that a material that is updated on every move of a slider says
    // each of them once and not on every update
    class MaterialWarnings
    {
    public:
        // True only the first time it is asked about the material and the property
        [[nodiscard]] bool First(AssetID material, PropertyId property);

        // Forgets a material that is gone, for it to warn again if it is made again
        void Forget(AssetID material);
    private:
        struct Key
        {
            AssetID Material;
            PropertyId Property;

            bool operator==(const Key&) const = default;
        };

        struct KeyHash
        {
            std::size_t operator()(const Key& key) const;
        };

        std::unordered_set<Key, KeyHash> m_warned;
    };

    namespace gpu_materials
    {
        // What a material says, as the values its shader's GPU material takes. Each property's numbers are converted to the
        // exact type of the property it names: missing numbers come from the property's default and then zero, extra ones
        // are dropped, ints are rounded, and a matrix is listed row by row. A different count of numbers is warned about once
        // for each material and property, and the value is still written. A property or texture the material leaves out is
        // left out here, and the GPU material has the shader's default for it, except a normal map slot, which gets flatNormal.
        // texture gives the GPU texture of an asset, or an invalid one when it has none.
        [[nodiscard]] MaterialProperties Values(const Material& material, AssetID id, std::string_view name, const ShaderInterface& shader,
                                                const AssetDatabase& database, const std::function<TextureHandle(TextureID)>& texture,
                                                TextureHandle flatNormal, MaterialWarnings& warnings);
    }
}
