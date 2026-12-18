#include "asset_manager/gltf_materials.hpp"

#include <array>
#include <cstddef>
#include <string_view>

#include <nlohmann/json.hpp>

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    namespace
    {
        // What the Crimson exporter calls the textures of a material in 'extras.crimson', and the slot of the mask shaders each is
        struct ExtrasRole
        {
            std::string_view Name;
            const char* Map;
            bool Color;
        };

        constexpr std::array<ExtrasRole, 5> kExtrasRoles = { {
            { "base",     "ColorMap",    true },
            { "mask",     "MaskMap",     false },
            { "normal",   "NormalMap",   false },
            { "emission", "EmissiveMap", true },
            { "height",   "HeightMap",   false },
        } };

        // The object under 'crimson' in the material's extras, which is null when it has none. Extras that aren't JSON warn.
        nlohmann::json CrimsonExtras(const cgltf_material& material, std::string_view name, std::string_view file)
        {
            if (!material.extras.data)
                return nullptr;

            const nlohmann::json extras = nlohmann::json::parse(material.extras.data, nullptr, false);
            if (extras.is_discarded())
            {
                LOG_WARN("[GltfImporter] '{}': material '{}' has extras that aren't JSON, so it is made on S_Lit", file, name);
                return nullptr;
            }

            const auto crimson = extras.is_object() ? extras.find("crimson") : extras.end();
            if (crimson == extras.end())
                return nullptr;

            if (!crimson->is_object())
            {
                LOG_WARN("[GltfImporter] '{}': material '{}' has 'extras.crimson' that isn't an object, so it is made on S_Lit", file, name);
                return nullptr;
            }

            return *crimson;
        }

        void PlanLit(const cgltf_material& material, std::string_view name, std::string_view file, GltfMaterialPlan& plan)
        {
            struct Slot
            {
                const char* Map;
                const cgltf_texture_view* View;
                bool Color;
            };

            const cgltf_pbr_metallic_roughness& pbr = material.pbr_metallic_roughness;
            const std::array<Slot, 5> slots = { {
                { "ColorMap",             material.has_pbr_metallic_roughness ? &pbr.base_color_texture : nullptr, true },
                { "NormalMap",            &material.normal_texture,                                                false },
                { "MetallicRoughnessMap", material.has_pbr_metallic_roughness ? &pbr.metallic_roughness_texture : nullptr, false },
                { "OcclusionMap",         &material.occlusion_texture,                                             false },
                { "EmissiveMap",          &material.emissive_texture,                                              true },
            } };

            for (const Slot& slot : slots)
            {
                if (!slot.View || !slot.View->texture)
                    continue;

                // The shaders have one set of UVs, and a texture transform is for what has its own
                if (slot.View->texcoord != 0)
                    LOG_WARN("[GltfImporter] '{}': material '{}' has {} on UV set {}, which isn't imported, so UV set 0 is used", file, name, slot.Map, slot.View->texcoord);
                if (slot.View->has_transform)
                    LOG_WARN("[GltfImporter] '{}': material '{}' has a texture transform on {}, which isn't imported", file, name, slot.Map);

                plan.Slots.push_back({ slot.Map, slot.View->texture, slot.Color });
            }
        }

        void PlanMask(const cgltf_data& data, const nlohmann::json& crimson, std::string_view name, std::string_view file, GltfMaterialPlan& plan)
        {
            bool hasHeight = false;

            for (const ExtrasRole& role : kExtrasRoles)
            {
                const auto found = crimson.find(role.Name);
                if (found == crimson.end())
                    continue;

                if (!found->is_number_integer() || found->get<int64_t>() < 0 || static_cast<uint64_t>(found->get<int64_t>()) >= data.textures_count)
                {
                    LOG_WARN("[GltfImporter] '{}': material '{}' has 'extras.crimson.{}' that isn't the index of a texture, so it is left out", file, name, role.Name);
                    continue;
                }

                plan.Slots.push_back({ role.Map, &data.textures[found->get<int64_t>()], role.Color });
                hasHeight = hasHeight || role.Name == "height";
            }

            plan.Shader = hasHeight ? GltfShader::LitMaskParallax : GltfShader::LitMask;
        }

        // What of the material's extensions an import has nothing for, which are named once
        void NoteLeftOut(const cgltf_material& material, std::string_view name, std::string_view file)
        {
            struct Extension
            {
                bool Used;
                const char* Name;
            };

            const std::array<Extension, 11> extensions = { {
                { material.has_pbr_specular_glossiness != 0, "KHR_materials_pbrSpecularGlossiness" },
                { material.has_clearcoat != 0,               "KHR_materials_clearcoat" },
                { material.has_transmission != 0,            "KHR_materials_transmission" },
                { material.has_volume != 0,                  "KHR_materials_volume" },
                { material.has_ior != 0,                     "KHR_materials_ior" },
                { material.has_specular != 0,                "KHR_materials_specular" },
                { material.has_sheen != 0,                   "KHR_materials_sheen" },
                { material.has_iridescence != 0,             "KHR_materials_iridescence" },
                { material.has_diffuse_transmission != 0,    "KHR_materials_diffuse_transmission" },
                { material.has_anisotropy != 0,              "KHR_materials_anisotropy" },
                { material.unlit != 0,                       "KHR_materials_unlit" },
            } };

            std::string names;
            for (const Extension& extension : extensions)
            {
                if (extension.Used)
                    names += (names.empty() ? "" : ", ") + std::string(extension.Name);
            }

            if (!names.empty())
                LOG_INFO("[GltfImporter] '{}': material '{}' uses {}, which aren't imported", file, name, names);
        }
    }

    GltfShaders GltfShaders::Of(const AssetDatabase& assets)
    {
        return { DefaultsOf(assets, kLitShaderPath), DefaultsOf(assets, kLitMaskShaderPath), DefaultsOf(assets, kLitMaskParallaxShaderPath) };
    }

    GltfMaterialPlan PlanGltfMaterial(const cgltf_data& data, const cgltf_material& material, std::string_view name, std::string_view file)
    {
        GltfMaterialPlan plan;
        NoteLeftOut(material, name, file);

        const nlohmann::json crimson = CrimsonExtras(material, name, file);
        if (crimson.is_object())
            PlanMask(data, crimson, name, file, plan);
        else
            PlanLit(material, name, file, plan);

        return plan;
    }

    Material MaterialFromGltf(const cgltf_material& material, const GltfMaterialPlan& plan, const GltfMaterialTextures& textures, const GltfShaders& shaders)
    {
        const ShaderDefaults& shader = plan.Shader == GltfShader::Lit ? shaders.Lit : plan.Shader == GltfShader::LitMask ? shaders.LitMask : shaders.LitMaskParallax;

        Material data;
        data.Shader = shader.Shader;

        for (const GltfTextureSlot& slot : plan.Slots)
        {
            if (const auto found = textures.find(slot.Map); found != textures.end() && found->second)
                data.Textures[slot.Map] = found->second;
        }

        // What is emitted is the same in every shader, as its map has nothing else to scale it
        SetProperty(data, shader, "EmissiveColor", { material.emissive_factor[0], material.emissive_factor[1], material.emissive_factor[2] });
        if (material.has_emissive_strength)
            SetProperty(data, shader, "EmissiveStrength", { material.emissive_strength.emissive_strength });

        // The mask shaders' Color, Metallic and Roughness are what the textures are scaled by, which is 1 for the exporter's
        // materials, and not what glTF says, which is for the standard slots
        if (plan.Shader == GltfShader::Lit)
        {
            const cgltf_pbr_metallic_roughness& pbr = material.pbr_metallic_roughness;
            const bool has = material.has_pbr_metallic_roughness;

            // What glTF says a material without them is: white, and as metallic and rough as it goes
            const std::array<float, 4> color = has ? std::array<float, 4>{ pbr.base_color_factor[0], pbr.base_color_factor[1], pbr.base_color_factor[2], pbr.base_color_factor[3] }
                                                   : std::array<float, 4>{ 1.0f, 1.0f, 1.0f, 1.0f };

            SetProperty(data, shader, "Color", { color[0], color[1], color[2], color[3] });
            SetProperty(data, shader, "Metallic", { has ? pbr.metallic_factor : 1.0f });
            SetProperty(data, shader, "Roughness", { has ? pbr.roughness_factor : 1.0f });

            if (material.normal_texture.texture)
                SetProperty(data, shader, "NormalStrength", { material.normal_texture.scale });
            if (material.occlusion_texture.texture)
                SetProperty(data, shader, "OcclusionStrength", { material.occlusion_texture.scale });
        }

        if (material.alpha_mode == cgltf_alpha_mode_mask)
        {
            data.Settings.RenderMode = MaterialRenderMode::Cutout;
            SetProperty(data, shader, "AlphaCutoff", { material.alpha_cutoff });
        }
        else if (material.alpha_mode == cgltf_alpha_mode_blend)
        {
            data.Settings.RenderMode = MaterialRenderMode::Transparent;
        }

        if (material.double_sided)
            data.Settings.Cull = CullMode::None;

        return data;
    }
}
