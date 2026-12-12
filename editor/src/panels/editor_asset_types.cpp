#include <filesystem>
#include <optional>
#include <string>

#include "crimson_editor/panels/asset_type_registry.hpp"

#include "crimson_editor/asset_thumbnails.hpp"
#include "crimson_editor/editor_context.hpp"
#include "crimson_editor/panels/asset_view.hpp"
#include "crimson_editor/panels/material_sections.hpp"
#include "crimson_editor/panels/mesh_sections.hpp"
#include "crimson_editor/panels/scene_sections.hpp"
#include "crimson_editor/panels/shader_sections.hpp"
#include "crimson_editor/panels/texture_sections.hpp"
#include "crimson_editor/ui/editor_theme.hpp"
#include "crimson_editor/ui/icons.hpp"

namespace crimson::editor
{
    // Where every type of asset is described to the editor. The order is the order of the Assets panel's menus.
    static AssetTypeRegistry MakeAssetTypes()
    {
        AssetTypeRegistry registry;

        registry.Register<Material>()
            .Icon(ui::icons::kMaterial).Color(ui::theme::AssetMaterial)
            .Create("Material", ".mat", [](AssetManager& assets, const std::string& path)
            {
                return AssetID(assets.Create<Material>(path, materials::New(assets.Database())));
            })
            .Constrain([](Material& material, const AssetManager& assets) { return PruneToShader(material, assets); })
            .Section<MaterialPropertiesSection>()
            .Section<MaterialTexturesSection>();

        registry.Register<Mesh>()
            .Icon(ui::icons::kMesh).Color(ui::theme::AssetMesh)
            .Open(OpenOutside)
            .Section<MeshDetailsSection>()
            .Section<MeshSlotsSection>()
            .Section<CompanionsSection<Mesh>>();

        registry.Register<Shader>()
            .Icon(ui::icons::kShader).Color(ui::theme::AssetShader)
            .Create("Shader", ".hlsl", [](AssetManager& assets, const std::string& path)
            {
                return AssetID(assets.CreateFile<Shader>(path, shaders::kNewSource));
            })
            .Open([](EditorContext& context, AssetID id)
            {
                // Code opens in the script editor from the preferences, if there is one
                const std::filesystem::path file = context.Session.GetAssets().Database().GetFilePath(id);

                if (context.OpenCodeFile && !file.empty())
                    context.OpenCodeFile(file);
                else
                    OpenOutside(context, id);
            })
            .Section<ShaderPropertiesSection>()
            .Section<ShaderTexturesSection>();

        registry.Register<Texture>()
            .Icon(ui::icons::kTexture).Color(ui::theme::AssetTexture)
            .Open(OpenOutside)
            .Thumbnail([](AssetThumbnails& thumbnails, const AssetDatabase& assets, AssetID id) { return thumbnails.Get(assets.As<Texture>(id)); })
            .Section<TexturePreviewSection>();

        registry.Register<Scene>()
            .Icon(ui::icons::kScene).Color(ui::theme::AssetScene)
            .Create("Scene", ".scene", [](AssetManager& assets, const std::string& path)
            {
                const std::optional<Scene> scene = scene_files::New(assets);
                return scene ? AssetID(assets.Create<Scene>(path, *scene)) : AssetID{};
            })
            .Open([](EditorContext& context, AssetID id) { context.Session.OpenScene(context.Session.GetAssets().Database().As<Scene>(id)); })
            .ViewportDrop(InstantiateScene)
            .Section<SceneHintSection>();

        return registry;
    }

    const AssetTypeRegistry& EditorAssetTypes()
    {
        static const AssetTypeRegistry s_types = MakeAssetTypes();
        return s_types;
    }
}
