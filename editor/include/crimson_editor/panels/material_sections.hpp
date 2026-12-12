#pragma once
#include <string_view>

#include <crimson/asset_manager/assets/material.hpp>

#include "crimson_editor/panels/asset_type_registry.hpp"

namespace crimson::editor
{
    // Drops the properties and textures a shader doesn't have, as they would stay in the file forever. Returns true if any went.
    bool PruneToShader(Material& data, const ShaderInterface& shader);

    // The same for the material's own shader, if it loads. One that doesn't says nothing about what it has, so nothing goes.
    bool PruneToShader(Material& data, const AssetManager& assets);

    // The values of the properties its shader declares, as its Inspector draws them
    class MaterialPropertiesSection final : public AssetSection<Material>
    {
    public:
        [[nodiscard]] std::string_view Title() const override { return "Properties"; }
        [[nodiscard]] bool Visible(const AssetDraw<Material>& draw) const override;
        bool Draw(AssetDraw<Material>& draw) override;
    };

    // The textures its shader declares slots for
    class MaterialTexturesSection final : public AssetSection<Material>
    {
    public:
        [[nodiscard]] std::string_view Title() const override { return "Textures"; }
        [[nodiscard]] bool Visible(const AssetDraw<Material>& draw) const override;
        bool Draw(AssetDraw<Material>& draw) override;
    };
}
