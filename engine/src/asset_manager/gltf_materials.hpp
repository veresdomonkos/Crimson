#pragma once
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <cgltf.h>

#include "asset_manager/imported_materials.hpp"
#include "crimson/asset_manager/assets/material.hpp"

namespace crimson
{
    // The lit shaders a model's materials are made on, with what each starts its properties at
    struct GltfShaders
    {
        ShaderDefaults Lit;
        ShaderDefaults LitMask;
        ShaderDefaults LitMaskParallax;

        [[nodiscard]] static GltfShaders Of(const AssetDatabase& assets);
    };

    enum class GltfShader { Lit, LitMask, LitMaskParallax };

    // A texture a material uses, and the slot of its shader it goes in
    struct GltfTextureSlot
    {
        std::string Map;                   // the shader's name for the slot, like ColorMap
        const cgltf_texture* Texture = nullptr;
        bool Color = false;                // whether it holds colors, which are sRGB, and not data like normals
    };

    // What a glTF material is made on and with, before the textures it names are known. Which of them are used where is what
    // an import needs to make them with the right sRGB.
    struct GltfMaterialPlan
    {
        GltfShader Shader = GltfShader::Lit;
        std::vector<GltfTextureSlot> Slots;
    };

    // The shader of a material comes from its extras: the Crimson exporter says which texture is which there ('extras.crimson'),
    // and a material that has it is on S_LitMaskParallax with a height map and S_LitMask without. One that doesn't is on S_Lit
    // with the textures of glTF's own slots. A problem in the extras is logged against the file and the material, and falls
    // back to what there is.
    [[nodiscard]] GltfMaterialPlan PlanGltfMaterial(const cgltf_data& data, const cgltf_material& material, std::string_view name, std::string_view file);

    // The slot of the shader to the texture in it, for the ones that are found
    using GltfMaterialTextures = std::map<std::string, TextureID>;

    // The material of the plan. The factors are glTF's for S_Lit, and the mask shaders leave them out, as the mask map isn't
    // scaled by them, except for what is emitted.
    [[nodiscard]] Material MaterialFromGltf(const cgltf_material& material, const GltfMaterialPlan& plan, const GltfMaterialTextures& textures, const GltfShaders& shaders);
}
