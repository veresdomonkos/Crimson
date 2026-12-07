#pragma once
#include "crimson/asset_manager/asset_importer.hpp"
#include "crimson/asset_manager/formats/file_format.hpp"
#include "crimson/asset_manager/importers/shader_asset.hpp"

namespace crimson
{
    // .hlsl files, which can be made new
    extern const FileFormat kShaderFormat;

    class ShaderImporter final : public AssetImporter<ShaderAsset>
    {
    public:
        bool ReloadsWhenChanged() const override { return true; }

        std::optional<ShaderHandle> Load(const AssetSource&, ImportContext&) override;
        void Unload(ShaderHandle&, GpuResourceManager&) override;
    };
}
