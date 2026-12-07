#pragma once
#include <map>
#include <string>
#include <vector>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/importers/shader_asset.hpp"
#include "crimson/asset_manager/importers/texture_asset.hpp"
#include "crimson/renderer/material_settings.hpp"

namespace crimson
{
    // What a .mat file says. It is separate from the GPU's material, so it can be read, edited and written back.
    // MaterialFormat parses and writes it.
    struct MaterialData
    {
        ShaderID Shader;
        MaterialSettings Settings;
        std::map<std::string, std::vector<float>> Properties; // 1 to 4 values each
        std::map<std::string, TextureID> Textures;

        bool operator==(const MaterialData&) const = default;
    };
}
