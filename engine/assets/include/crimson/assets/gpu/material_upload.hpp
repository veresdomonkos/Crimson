#pragma once
#include <functional>
#include <string_view>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/material.hpp"
#include "crimson/renderer/material_properties.hpp"
#include "crimson/renderer/property_warnings.hpp"
#include "crimson/renderer/shader_interface.hpp"

namespace crimson
{
    // Which problems of a material were warned about, so that a material that is updated on every move of a slider says
    // each of them once and not on every update
    using MaterialWarnings = PropertyWarnings<AssetID>;

    namespace gpu_materials
    {
        // What a material says, as the values its shader's GPU material takes. A float or a vector becomes the exact type of
        // the property it names: a property of 2 or 3 numbers takes the first of a vector's, and ints are rounded. A float
        // for a vector or a vector for a float is warned about once for each material and property, and still written, with
        // the shader's default for the missing numbers, unless the material has the name as the right one too. A matrix is
        // only warned about, as a material can't set one. A property or texture the material leaves out is left out here, and
        // the GPU material has the shader's default for it, such as a white texture or a flat normal map.
        // texture gives the GPU texture of an asset, or an invalid one when it has none.
        [[nodiscard]] MaterialProperties Values(const Material& material, AssetID id, std::string_view name, const ShaderInterface& shader,
                                                const AssetDatabase& database, const std::function<TextureHandle(TextureID)>& texture,
                                                MaterialWarnings& warnings);
    }
}
