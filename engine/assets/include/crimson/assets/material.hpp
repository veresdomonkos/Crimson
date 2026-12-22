#pragma once
#include <map>
#include <string>
#include <string_view>

#include <glm/glm.hpp>

#include "crimson/assets/asset_builder.hpp"
#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/asset_id.hpp"
#include "crimson/assets/shader.hpp"
#include "crimson/assets/texture.hpp"
#include "crimson/renderer/material_settings.hpp"
#include "crimson/renderer/shader_interface.hpp"

namespace crimson
{
    // What a .mat file says, which is the material, saved whole. The GPU's material made from it is GpuAssets'.
    struct Material
    {
        ShaderID Shader;
        MaterialRenderMode RenderMode = MaterialRenderMode::Opaque;
        CullMode Cull = CullMode::Back;

        // The values of the shader's properties by name: those of one number, and those of 2 to 4, whose unused ones are 0
        std::map<std::string, float> Floats;
        std::map<std::string, glm::vec4> Vectors;

        std::map<std::string, TextureID> Textures;

        bool operator==(const Material&) const = default;
    };

    void Describe(AssetBuilder<Material>& material);

    using MaterialID = TypedAssetID<Material>;

    namespace materials
    {
        // On the engine's lit shader, with a white color
        [[nodiscard]] Material New(const AssetDatabase& assets);

        // Whether a material has the property's value in its Floats, or in its Vectors. A matrix is in neither, as a material
        // can't set one.
        [[nodiscard]] bool IsFloat(const ShaderPropertyInfo& property);
        [[nodiscard]] bool IsVector(const ShaderPropertyInfo& property);

        // Drops the values and textures the shader doesn't have, or has as another kind, which a material keeps after its shader
        // changes. Returns whether it dropped any.
        bool PruneToShader(Material& material, const ShaderInterface& shader);
    }

    // The engine's own materials, which every project has
    namespace engine_materials
    {
        // What an empty material slot draws
        [[nodiscard]] MaterialID Default(const AssetDatabase& assets);

        // What a missing material, or one that fails to import, draws: an unlit magenta one, to be seen
        [[nodiscard]] MaterialID Missing(const AssetDatabase& assets);
    }
}
