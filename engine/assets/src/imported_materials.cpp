#include "crimson/assets/import/imported_materials.hpp"

#include <algorithm>
#include <span>
#include <vector>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/import_source.hpp"
#include "crimson/assets/meta_file.hpp"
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

    // Whether the numbers are what the shader starts the property at, which has as many as its default
    static bool IsDefault(const ShaderDefaults& shader, const std::string& name, std::span<const float> numbers)
    {
        const auto found = shader.Annotations.find(name);
        if (found == shader.Annotations.end())
            return false;

        const std::vector<float>& start = found->second.Default;
        return !start.empty() && start.size() <= numbers.size() && std::ranges::equal(start, numbers.first(start.size()));
    }

    void SetProperty(Material& material, const ShaderDefaults& shader, const std::string& name, float value)
    {
        if (!IsDefault(shader, name, { &value, 1 }))
            material.Floats[name] = value;
    }

    void SetProperty(Material& material, const ShaderDefaults& shader, const std::string& name, const glm::vec4& value)
    {
        if (!IsDefault(shader, name, { &value.x, 4 }))
            material.Vectors[name] = value;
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
