#include "crimson/asset_manager/material_data.hpp"

#include <nlohmann/json.hpp>

#include "crimson/asset_manager/asset_manager.hpp"
#include "crimson/core/log.hpp"

#include "asset_ref.hpp"

namespace crimson
{
    static MaterialSettings ParseSettings(const nlohmann::ordered_json& j, std::string_view file)
    {
        MaterialSettings settings;

        if (const auto it = j.find("renderMode"); it != j.end())
        {
            const std::string value = it->is_string() ? it->get<std::string>() : std::string{};

            if (value == "opaque")
                settings.RenderMode = MaterialRenderMode::Opaque;
            else if (value == "transparent")
                settings.RenderMode = MaterialRenderMode::Transparent;
            else if (value == "cutout")
                settings.RenderMode = MaterialRenderMode::Cutout;
            else
                LOG_WARN("[MaterialImporter] '{}': unknown renderMode, using opaque", file);
        }

        if (const auto it = j.find("cull"); it != j.end())
        {
            const std::string value = it->is_string() ? it->get<std::string>() : std::string{};

            if (value == "back")
                settings.Cull = CullMode::Back;
            else if (value == "front")
                settings.Cull = CullMode::Front;
            else if (value == "none")
                settings.Cull = CullMode::None;
            else
                LOG_WARN("[MaterialImporter] '{}': unknown cull mode, using back", file);
        }

        return settings;
    }

    static std::vector<float> ParseProperty(const std::string& name, const nlohmann::ordered_json& value)
    {
        try
        {
            if (value.is_number())
                return { value.get<float>() };

            if (value.is_array())
            {
                std::vector<float> values = value.get<std::vector<float>>();

                if (!values.empty() && values.size() <= 4)
                    return values;

                LOG_WARN("[MaterialImporter] Property '{}': unsupported array size {}", name, values.size());
                return {};
            }

            LOG_WARN("[MaterialImporter] Property '{}': unsupported value type", name);
        }
        catch (const nlohmann::json::exception& e)
        {
            LOG_WARN("[MaterialImporter] Property '{}': {}", name, e.what());
        }

        return {};
    }

    static std::string DumpMaterial(const nlohmann::ordered_json& j)
    {
        return j.dump(2) + "\n";
    }

    // The shader and texture references of a .mat file, with the type each is expected to be and the slot of a texture
    // (empty for the shader). Where the file's references are is written only here, for reading, updating and filling.
    template <typename Visit>
    static bool VisitReferences(nlohmann::ordered_json& j, const Visit& visit)
    {
        bool visited = false;

        if (const auto shader = j.find("shader"); shader != j.end())
            visited = visit(*shader, AssetType::Of<ShaderAsset>(), std::string_view());

        if (const auto textures = j.find("textures"); textures != j.end() && textures->is_object())
        {
            for (auto& [slot, ref] : textures->items())
                visited = visit(ref, AssetType::Of<TextureAsset>(), slot) || visited;
        }

        return visited;
    }

    namespace material_data
    {
        std::optional<MaterialData> Parse(std::string_view text, const AssetManager& assets, std::string_view name)
        {
            nlohmann::ordered_json j;

            try
            {
                j = nlohmann::ordered_json::parse(text);
            }
            catch (const nlohmann::json::exception& e)
            {
                LOG_ERROR("[MaterialImporter] Invalid JSON in '{}': {}", name, e.what());
                return std::nullopt;
            }

            if (!j.is_object())
            {
                LOG_ERROR("[MaterialImporter] '{}': expected an object", name);
                return std::nullopt;
            }

            MaterialData data;
            data.Settings = ParseSettings(j, name);

            if (!j.contains("shader"))
                LOG_ERROR("[MaterialImporter] '{}': missing 'shader'", name);

            VisitReferences(j, [&](nlohmann::ordered_json& ref, AssetType type, std::string_view slot)
            {
                if (type.Is<ShaderAsset>())
                {
                    data.Shader = assets.As<ShaderAsset>(ReadAssetRef(assets, ref, type, name));
                    return false;
                }

                // One that is missing stays, for the file not to lose it
                if (const TextureID texture = assets.As<TextureAsset>(ReadAssetRef(assets, ref, type, std::string(name) + " " + std::string(slot))))
                    data.Textures[std::string(slot)] = texture;

                return false;
            });

            if (const auto properties = j.find("properties"); properties != j.end() && properties->is_object())
            {
                for (const auto& [property, value] : properties->items())
                {
                    if (std::vector<float> values = ParseProperty(property, value); !values.empty())
                        data.Properties[property] = std::move(values);
                }
            }

            return data;
        }

        std::string Write(const MaterialData& data, const AssetManager& assets)
        {
            nlohmann::ordered_json j;

            j["shader"] = WriteAssetRef(assets, data.Shader);
            j["renderMode"] = data.Settings.RenderMode == MaterialRenderMode::Transparent ? "transparent"
                            : data.Settings.RenderMode == MaterialRenderMode::Cutout ? "cutout"
                            : "opaque";
            j["cull"] = data.Settings.Cull == CullMode::Back ? "back" : data.Settings.Cull == CullMode::Front ? "front" : "none";

            if (!data.Properties.empty())
            {
                nlohmann::ordered_json properties = nlohmann::ordered_json::object();

                for (const auto& [name, values] : data.Properties)
                    properties[name] = values.size() == 1 ? nlohmann::ordered_json(values[0]) : nlohmann::ordered_json(values);

                j["properties"] = std::move(properties);
            }

            if (!data.Textures.empty())
            {
                nlohmann::ordered_json textures = nlohmann::ordered_json::object();

                for (const auto& [slot, texture] : data.Textures)
                    textures[slot] = WriteAssetRef(assets, texture);

                j["textures"] = std::move(textures);
            }

            return DumpMaterial(j);
        }

        std::optional<std::string> UpdateReferences(std::string_view text, const std::unordered_map<std::string, AssetID>& moved, const AssetManager& assets)
        {
            return EditJsonObject(text, [&](nlohmann::ordered_json& j)
            {
                return VisitReferences(j, [&](nlohmann::ordered_json& ref, AssetType, std::string_view) { return UpdateAssetRef(ref, moved, assets); });
            }, DumpMaterial);
        }

        std::optional<std::string> AddMissingGuids(std::string_view text, const AssetManager& assets, std::string_view name)
        {
            return EditJsonObject(text, [&](nlohmann::ordered_json& j)
            {
                return VisitReferences(j, [&](nlohmann::ordered_json& ref, AssetType type, std::string_view) { return AddMissingGuid(ref, assets, type, name); });
            }, DumpMaterial);
        }
    }
}
