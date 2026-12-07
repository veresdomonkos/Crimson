#include "crimson/asset_manager/formats/material_format.hpp"

#include <utility>

#include "crimson/core/log.hpp"

namespace crimson
{
    constexpr std::string_view kDefaultShaderPath = "engine/shaders/S_Lit.hlsl";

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

    std::span<const std::string_view> MaterialFormat::Extensions() const
    {
        static constexpr std::string_view exts[] = { ".mat" };
        return exts;
    }

    std::optional<std::string> MaterialFormat::NewFile(const nlohmann::ordered_json&, const ResolvedRefs&) const
    {
        MaterialData data;
        data.Properties["Color"] = { 1.0f, 1.0f, 1.0f, 1.0f };

        // The shader is named by its path, which the one that makes the file turns into a reference with its guid
        nlohmann::ordered_json file = ToJson(data);
        file["shader"] = kDefaultShaderPath;
        return Dump(file);
    }

    bool MaterialFormat::Walk(nlohmann::ordered_json& file, const RefVisitor& visit) const
    {
        bool visited = false;

        if (const auto shader = file.find("shader"); shader != file.end())
            visited = visit(*shader, AssetType::Of<ShaderAsset>(), std::string_view());

        if (const auto textures = file.find("textures"); textures != file.end() && textures->is_object())
        {
            for (auto& [slot, ref] : textures->items())
                visited = visit(ref, AssetType::Of<TextureAsset>(), slot) || visited;
        }

        return visited;
    }

    std::optional<MaterialData> MaterialFormat::FromJson(const nlohmann::ordered_json& file, const ResolvedRefs& refs, std::string_view name) const
    {
        MaterialData data;
        data.Settings = ParseSettings(file, name);

        if (const auto shader = file.find("shader"); shader != file.end())
            data.Shader = refs.At<ShaderAsset>(*shader);
        else
            LOG_ERROR("[MaterialImporter] '{}': missing 'shader'", name);

        if (const auto properties = file.find("properties"); properties != file.end() && properties->is_object())
        {
            for (const auto& [property, value] : properties->items())
            {
                if (std::vector<float> values = ParseProperty(property, value); !values.empty())
                    data.Properties[property] = std::move(values);
            }
        }

        if (const auto textures = file.find("textures"); textures != file.end() && textures->is_object())
        {
            for (const auto& [slot, ref] : textures->items())
            {
                // One that is missing stays, for the file not to lose it
                if (const TextureID texture = refs.At<TextureAsset>(ref))
                    data.Textures[slot] = texture;
            }
        }

        return data;
    }

    nlohmann::ordered_json MaterialFormat::ToJson(const MaterialData& data) const
    {
        nlohmann::ordered_json j;

        j["shader"] = asset_references::Bare(data.Shader);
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
                textures[slot] = asset_references::Bare(texture);

            j["textures"] = std::move(textures);
        }

        return j;
    }
}
