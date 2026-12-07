#pragma once
#include "crimson/asset_manager/asset_format.hpp"
#include "crimson/asset_manager/material_data.hpp"

namespace crimson
{
    // .mat files: JSON with a shader, settings, properties and textures. The references are the shader and each texture.
    class MaterialFormat final : public DataFormat<MaterialData>
    {
    public:
        std::span<const std::string_view> Extensions() const override;
        nlohmann::json DefaultSettings() const override { return nlohmann::json::object(); }

        // On the engine's lit shader, with a white color. The shader is only its path, for the guid to be added.
        std::optional<std::string> NewFile(const nlohmann::ordered_json& templateFile, const ResolvedRefs& refs) const override;

        // The shader with no place, and each texture with its slot
        bool Walk(nlohmann::ordered_json& file, const RefVisitor& visit) const override;

        // A file with no shader is logged as an error, and the rest of it still reads
        std::optional<MaterialData> FromJson(const nlohmann::ordered_json& file, const ResolvedRefs& refs, std::string_view name) const override;
        nlohmann::ordered_json ToJson(const MaterialData& data) const override;
    };
}
