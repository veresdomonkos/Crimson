#include "asset_manager/imported_materials.hpp"

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/asset_manager/import_source.hpp"
#include "crimson/asset_manager/meta_file.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    ShaderDefaults DefaultsOf(const AssetDatabase& assets, std::string_view shaderPath)
    {
        ShaderDefaults defaults;
        defaults.Shader = assets.Find<Shader>(shaderPath);

        // The shader is an engine one, so its annotations say what its properties start at, without it being imported
        if (const EmbeddedFile* shader = assets.GetEmbedded(defaults.Shader))
            defaults.Annotations = shader_compiler::ParseAnnotations(shader->Text());

        return defaults;
    }

    void SetProperty(Material& material, const ShaderDefaults& shader, const std::string& name, std::vector<float> values)
    {
        if (const auto it = shader.Annotations.find(name); it != shader.Annotations.end() && it->second.Default == values)
            return;

        material.Properties[name] = MaterialPropertyValue{ std::move(values) };
    }

    FoundTexture FindTexture(const std::string& assetPath, std::string_view owner, ImportSource& source)
    {
        FoundTexture found;

        if (!source.File().empty())
            found.Meta = source.Read(meta::PathFor(source.Database().GetRoot() / std::filesystem::path(assetPath)));

        found.Id = source.Database().Find<Texture>(assetPath);
        if (!found.Id)
            LOG_WARN("[Assets] '{}': texture '{}' not found", owner, assetPath);

        return found;
    }

    std::string FolderOf(const std::string& path)
    {
        const size_t folderEnd = path.rfind('/');
        return folderEnd == std::string::npos ? std::string{} : path.substr(0, folderEnd + 1);
    }
}
