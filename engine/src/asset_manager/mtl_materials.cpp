#include "mtl_materials.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <sstream>
#include <unordered_map>

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/asset_manager/import_source.hpp"
#include "crimson/asset_manager/meta_file.hpp"
#include "crimson/core/file_read.hpp"
#include "crimson/core/log.hpp"
#include "crimson/renderer/shader_compiler.hpp"

namespace fs = std::filesystem;

namespace crimson
{
    constexpr std::string_view kLitShaderPath = "engine/shaders/S_Lit.hlsl";

    bool MaterialFolderReader::operator()(const std::string& matId, std::vector<tinyobj::material_t>* materials,
                                          std::map<std::string, int>* matMap, std::string* warn, std::string* err)
    {
        const std::optional<std::string> text = m_reader(m_folder / fs::path(matId));
        if (!text)
        {
            if (warn)
                *warn += "Material file '" + matId + "' not found\n";
            return false;
        }

        std::istringstream file(*text);
        tinyobj::LoadMtl(matMap, materials, &file, warn, err);
        return true;
    }

    MtlDefaults LitDefaults(const AssetDatabase& assets)
    {
        MtlDefaults lit;
        lit.Shader = assets.Find<Shader>(kLitShaderPath);

        // The shader is an engine one, so its annotations say what its properties start at, without it being imported
        if (const EmbeddedFile* shader = assets.GetEmbedded(lit.Shader))
            lit.Annotations = shader_compiler::ParseAnnotations(shader->Text());

        return lit;
    }

    Material MaterialFromMtl(const tinyobj::material_t& mtl, const MtlDefaults& lit, std::string_view meshFolder, ImportSource& source)
    {
        Material data;
        data.Shader = lit.Shader;

        // A value at the shader's own default isn't written, as the Inspector does
        const auto set = [&](const std::string& name, std::vector<float> values)
        {
            if (const auto it = lit.Annotations.find(name); it != lit.Annotations.end() && it->second.Default == values)
                return;

            data.Properties[name] = MaterialPropertyValue{ std::move(values) };
        };

        const auto texture = [&](std::string name) -> TextureID
        {
            if (name.empty())
                return {};

            std::ranges::replace(name, '\\', '/');
            const std::string path = fs::path(std::string(meshFolder) + name).lexically_normal().generic_string();

            // The material keeps the texture's id, which its meta holds, so the meta is what the import depends on, found or
            // not. A texture added later makes one, and one that comes back under another id changes it.
            if (!source.File().empty())
                (void)source.Read(meta::PathFor(source.Database().GetRoot() / fs::path(path)));

            const TextureID id = source.Database().Find<Texture>(path);
            if (!id)
                LOG_WARN("[Assets] '{}': texture '{}' not found", mtl.name, path);

            return id;
        };

        // Exporters write 0 for an opaque one as often as 1, so only a value in between means see-through. An alpha mask
        // means leaves and fences, with holes rather than see-through. The color texture's own alpha does the cutting, as
        // exporters give the mask separately even when the color texture has it too.
        const bool transparent = mtl.dissolve > 0.0f && mtl.dissolve < 1.0f;
        if (transparent)
            data.Settings.RenderMode = MaterialRenderMode::Transparent;
        else if (!mtl.alpha_texname.empty())
            data.Settings.RenderMode = MaterialRenderMode::Cutout;

        // With a texture, the color is the texture's. Exporters write a gray Kd next to one, which would only darken it.
        if (const TextureID color = texture(mtl.diffuse_texname))
        {
            data.Textures["ColorMap"] = color;

            if (transparent)
                set("Color", { 1.0f, 1.0f, 1.0f, mtl.dissolve });
        }
        else
        {
            set("Color", { mtl.diffuse[0], mtl.diffuse[1], mtl.diffuse[2], transparent ? mtl.dissolve : 1.0f });
        }

        // Normal maps come under any of these names, and the first one given is used
        for (const std::string* name : { &mtl.normal_texname, &mtl.bump_texname, &mtl.displacement_texname })
        {
            if (name->empty())
                continue;

            if (const TextureID normal = texture(*name))
                data.Textures["NormalMap"] = normal;

            break;
        }

        // The PBR extension's roughness if it has one, and otherwise from how shiny it is
        const float roughness = mtl.roughness > 0.0f ? mtl.roughness : 1.0f - std::sqrt(std::clamp(mtl.shininess, 0.0f, 1000.0f) / 1000.0f);
        set("Roughness", { std::clamp(roughness, 0.0f, 1.0f) });
        set("Metallic", { std::clamp(mtl.metallic, 0.0f, 1.0f) });

        set("EmissiveColor", { mtl.emission[0], mtl.emission[1], mtl.emission[2] });
        if (const TextureID emissive = texture(mtl.emissive_texname))
            data.Textures["EmissiveMap"] = emissive;

        // Exporters often give the color texture as the ambient one too, which isn't worth mentioning
        const auto sameFile = [](std::string a, std::string b)
        {
            std::ranges::replace(a, '\\', '/');
            std::ranges::replace(b, '\\', '/');
            return a == b;
        };

        // What the default shader has no slot for
        std::vector<std::string_view> unused;
        if (!mtl.specular_texname.empty())                                                        unused.push_back("map_Ks");
        if (!mtl.ambient_texname.empty() && !sameFile(mtl.ambient_texname, mtl.diffuse_texname)) unused.push_back("map_Ka");
        if (!mtl.roughness_texname.empty())                                                       unused.push_back("map_Pr");
        if (!mtl.metallic_texname.empty())                                                        unused.push_back("map_Pm");

        if (!unused.empty())
        {
            std::string names;
            for (const std::string_view name : unused)
                names += (names.empty() ? "" : ", ") + std::string(name);

            LOG_INFO("[Assets] '{}': {} left out, as the default shader has nothing for them", mtl.name, names);
        }

        return data;
    }

    // The texture names, in the order AppendMtl writes them
    static std::array<std::string tinyobj::material_t::*, 10> TextureNames()
    {
        return { &tinyobj::material_t::diffuse_texname, &tinyobj::material_t::alpha_texname, &tinyobj::material_t::normal_texname,
                 &tinyobj::material_t::bump_texname, &tinyobj::material_t::displacement_texname, &tinyobj::material_t::emissive_texname,
                 &tinyobj::material_t::ambient_texname, &tinyobj::material_t::specular_texname, &tinyobj::material_t::roughness_texname,
                 &tinyobj::material_t::metallic_texname };
    }

    void AppendMtl(std::string& bytes, const tinyobj::material_t& mtl)
    {
        AppendString(bytes, mtl.name);

        for (const tinyobj::real_t value : { mtl.diffuse[0], mtl.diffuse[1], mtl.diffuse[2], mtl.dissolve, mtl.roughness, mtl.shininess, mtl.metallic, mtl.emission[0], mtl.emission[1], mtl.emission[2] })
            Append<tinyobj::real_t>(bytes, value);

        for (const auto name : TextureNames())
            AppendString(bytes, mtl.*name);
    }

    bool ReadMtl(Reader& reader, tinyobj::material_t& mtl)
    {
        if (!reader.ReadString(mtl.name))
            return false;

        for (tinyobj::real_t* value : { &mtl.diffuse[0], &mtl.diffuse[1], &mtl.diffuse[2], &mtl.dissolve, &mtl.roughness, &mtl.shininess, &mtl.metallic, &mtl.emission[0], &mtl.emission[1], &mtl.emission[2] })
        {
            if (!reader.Read(*value))
                return false;
        }

        for (const auto name : TextureNames())
        {
            if (!reader.ReadString(mtl.*name))
                return false;
        }

        return true;
    }
}
