#pragma once
#include <memory>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "crimson/asset_manager/asset_format.hpp"

namespace crimson
{
    // What the files of a type that names no assets and holds no data to edit are, such as textures, shaders and meshes:
    // their extensions, the settings a new one starts with, and the contents of a new file if the type can make one.
    // Written with designated initializers, and made a format by MakeAssetFormat.
    struct FileFormat
    {
        std::vector<std::string_view> Extensions; // static text, such as literals
        nlohmann::json DefaultSettings = nlohmann::json::object();
        std::string_view NewFile; // static text, empty if the type can't be created
    };

    [[nodiscard]] std::unique_ptr<AssetFormat> MakeAssetFormat(FileFormat format);
}
