#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include <glm/vec4.hpp>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/import_source.hpp"
#include "crimson/assets/material.hpp"
#include "crimson/renderer/shader_compiler.hpp"

namespace crimson
{
    // The engine's lit shaders that imported materials are made on
    constexpr std::string_view kLitShaderPath = "engine/shaders/S_Lit.hlsl";
    constexpr std::string_view kLitMaskShaderPath = "engine/shaders/S_LitMask.hlsl";
    constexpr std::string_view kLitMaskParallaxShaderPath = "engine/shaders/S_LitMaskParallax.hlsl";

    // What an engine shader starts its properties at, which every material of an import is made against
    struct ShaderDefaults
    {
        ShaderID Shader;
        std::unordered_map<std::string, ShaderAnnotation> Annotations;
    };

    [[nodiscard]] ShaderDefaults DefaultsOf(const AssetDatabase& assets, std::string_view shaderPath);

    // A value at the shader's own default isn't written, as the Inspector does
    void SetProperty(Material& material, const ShaderDefaults& shader, const std::string& name, float value);

    // One for a property of 2 to 4 numbers, whose unused ones are 0
    void SetProperty(Material& material, const ShaderDefaults& shader, const std::string& name, const glm::vec4& value);

    // A texture of the project, by the path of its asset, and the text of its meta, which the import depends on
    struct FoundTexture
    {
        TextureID Id;
        std::optional<std::string> Meta;
    };

    // The meta of a texture is what the import depends on, found or not, as the material keeps the id it holds. A texture
    // added later makes one, and one that comes back under another id changes it. The texture's image isn't, as the material
    // doesn't depend on it. One that isn't there is logged against the owner, and left empty.
    [[nodiscard]] FoundTexture FindTexture(const std::string& assetPath, std::string_view owner, ImportSource& source);

    // The folder an asset is in, with a slash at the end, or empty at the top
    [[nodiscard]] std::string FolderOf(const std::string& path);
}
