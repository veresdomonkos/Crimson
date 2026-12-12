#pragma once
#include <cstdint>
#include <optional>
#include <string>

#include <crimson/asset_manager/assets/material.hpp>
#include <crimson/asset_manager/assets/mesh.hpp>
#include <crimson/asset_manager/assets/scene.hpp>
#include <crimson/asset_manager/assets/shader.hpp>
#include <crimson/asset_manager/assets/texture.hpp>

#include "crimson_editor/editor_context.hpp"

namespace crimson::editor
{
    // Drops the properties and textures a shader doesn't have, as they would stay in the file forever. Returns true if any went.
    bool PruneToShader(Material& data, const ShaderInterface& shader);

    // The Inspector's view of the selected asset
    class AssetInspector
    {
    public:
        explicit AssetInspector(EditorContext& context) : m_context(context) {}

        void Draw(AssetID id);
    private:
        void DrawHeader(const AssetInfo& info);
        void DrawMaterial(const AssetInfo& info);
        void DrawMaterialSettings(MaterialID id, bool readOnly, Material& data, bool& changed);
        void DrawMaterialSettingsFields(Material& data, bool& changed);
        void DrawMaterialProperties(const ShaderInterface& shader, Material& data, bool& changed);
        void DrawMaterialTextures(const ShaderInterface& shader, Material& data, bool& changed);
        void DrawTexture(const AssetInfo& info);

        // The settings an asset is imported with, with Apply and Revert. They are an edit of the asset, which Apply saves
        // and imports it again with, and Revert goes back from, so nothing is kept here.
        template <typename T>
        void DrawImportSettings(TypedAssetID<T> id, const AssetInfo& info);

        void DrawCompanions(const AssetInfo& info); // the files its import made, which can be selected
        void DrawMesh(const AssetInfo& info);
        void DrawShader(const AssetInfo& info);
        void DrawScene(const AssetInfo& info);

        void ShowTexture(const AssetInfo& info);
    private:
        EditorContext& m_context;

        // While the shader's picker is open the material only takes the shader, so Escape can put the old one back with
        // everything it had. What the shader picked last lacks is dropped once the picker closes.
        MaterialID m_pickingShaderFor; // the material whose shader picker was open
        ui::WidgetId m_shaderField = 0;     // the shader field's id when it was last drawn, which the picker is open for

        AssetID m_shownTexture;
        std::optional<std::pair<int, int>> m_textureSize;
        std::uintmax_t m_textureFileSize = 0;
    };
}
