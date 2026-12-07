#include "crimson/asset_manager/formats/scene_format.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <exception>
#include <format>
#include <stdexcept>
#include <utility>

#include "crimson/asset_manager/importers/scene_asset.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    constexpr int kSceneVersion = 1;
    constexpr std::string_view kNewSceneTemplate = "engine/scenes/internal/SC_NewScene.scene";

    // A float's exact value as a double has many digits, so this goes for the shortest that reads back the same
    static double ShortNumber(float value)
    {
        std::array<char, 32> buffer{};
        const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);

        double shortest = value;
        std::from_chars(buffer.data(), written.ptr, shortest);
        return shortest;
    }

    // A tone mapper as the scene file names it
    static const char* ToneMapperName(ToneMapper mapper)
    {
        return mapper == ToneMapper::None ? "none" : "gt7";
    }

    // GT7 for any other name, which takes scenes saved with ACES, the tone mapper of before, to GT7
    static ToneMapper ParseToneMapper(std::string_view name)
    {
        return name == "none" ? ToneMapper::None : ToneMapper::Gt7;
    }

    static nlohmann::ordered_json WriteVec3(const glm::vec3& value)
    {
        return { ShortNumber(value.x), ShortNumber(value.y), ShortNumber(value.z) };
    }

    static glm::vec3 ReadVec3(const nlohmann::ordered_json& j)
    {
        return glm::vec3(j.at(0).get<float>(), j.at(1).get<float>(), j.at(2).get<float>());
    }

    static glm::vec3 ReadVec3(const nlohmann::ordered_json& j, const char* key, const glm::vec3& fallback)
    {
        const auto it = j.find(key);
        return it != j.end() ? ReadVec3(*it) : fallback;
    }

    // What a reference resolved to. A missing asset is worth a warning only if the file named one.
    static AssetID RefAt(const ResolvedRefs& refs, const nlohmann::ordered_json& ref, std::string_view file)
    {
        const AssetID id = refs.At(ref);
        if (!id && !ref.is_null())
            LOG_WARN("[Scene] '{}': no asset for {}", file, ref.dump());

        return id;
    }

    // A wrongly typed value throws, which makes the whole file fail to read, as for the node's own fields. The references
    // were resolved before, by where they are in the file.
    static FieldValue ReadValue(const FieldInfo& field, const nlohmann::ordered_json& j, const ResolvedRefs& refs, std::string_view file)
    {
        switch (field.Type)
        {
            case FieldType::Bool:   return j.get<bool>();
            case FieldType::Int:    return j.get<int32_t>();
            case FieldType::Float:  return j.get<float>();
            case FieldType::Vec3:
            case FieldType::Color:  return ReadVec3(j);
            case FieldType::String: return j.get<std::string>();
            case FieldType::Asset:  return RefAt(refs, j, file);
            case FieldType::Enum:
            {
                const std::string key = j.get<std::string>();
                const auto found = std::ranges::find(field.EnumOptions, key, &EnumOption::Key);
                if (found != field.EnumOptions.end())
                    return static_cast<int32_t>(found - field.EnumOptions.begin());

                LOG_WARN("[Scene] '{}': unknown {} '{}', using the default", file, field.Key, key);
                return field.Default;
            }
            case FieldType::AssetList:
            {
                if (!j.is_array())
                    throw std::runtime_error(std::format("'{}' isn't a list", field.Key));

                std::vector<AssetID> ids;
                for (const nlohmann::ordered_json& ref : j)
                    ids.push_back(RefAt(refs, ref, file));
                return ids;
            }
        }

        return field.Default;
    }

    static nlohmann::ordered_json WriteValue(const FieldInfo& field, const FieldValue& value)
    {
        switch (field.Type)
        {
            case FieldType::Bool:   return std::get<bool>(value);
            case FieldType::Int:    return std::get<int32_t>(value);
            case FieldType::Float:  return ShortNumber(std::get<float>(value));
            case FieldType::Vec3:
            case FieldType::Color:  return WriteVec3(std::get<glm::vec3>(value));
            case FieldType::String: return std::get<std::string>(value);
            case FieldType::Asset:  return asset_references::Bare(std::get<AssetID>(value));
            case FieldType::Enum:
            {
                const auto index = static_cast<size_t>(std::get<int32_t>(value));
                return index < field.EnumOptions.size() ? field.EnumOptions[index].Key : field.EnumOptions.at(static_cast<size_t>(std::get<int32_t>(field.Default))).Key;
            }
            case FieldType::AssetList:
            {
                nlohmann::ordered_json refs = nlohmann::ordered_json::array();
                for (const AssetID id : std::get<std::vector<AssetID>>(value))
                    refs.push_back(asset_references::Bare(id));
                return refs;
            }
        }

        return nullptr;
    }

    // A registered type whose fields aren't the node's own
    static const ComponentType* FindComponentType(const ComponentRegistry& components, std::string_view id)
    {
        const ComponentType* type = components.Find(id);
        return type && !type->InlineInFile ? type : nullptr;
    }

    // A registered type whose fields are the node's own
    static const ComponentType* FindInlineType(const ComponentRegistry& components, std::string_view id)
    {
        const ComponentType* type = components.Find(id);
        return type && type->InlineInFile ? type : nullptr;
    }

    // From the object that has the type's fields: the component's, or the node's for an inline type
    static SceneComponent ReadFieldsFrom(const ComponentType& type, const nlohmann::ordered_json& j, const ResolvedRefs& refs, std::string_view file)
    {
        SceneComponent component{ .Type = type.Id };

        for (const FieldInfo& field : type.Fields)
        {
            const auto value = j.find(field.Key);
            component.Values.push_back(value != j.end() ? ReadValue(field, *value, refs, file) : field.Default);
        }

        return component;
    }

    static SceneComponent ReadSceneComponent(const std::string& id, const nlohmann::ordered_json& j, const ComponentRegistry& components, const ResolvedRefs& refs, std::string_view file)
    {
        const ComponentType* type = FindComponentType(components, id);
        if (!type)
            return SceneComponent{ .Type = id, .Raw = j.dump() };

        if (!j.is_object())
            throw std::runtime_error(std::format("'{}' isn't an object", id));

        return ReadFieldsFrom(*type, j, refs, file);
    }

    // Into the object that has the type's fields
    static void WriteFields(const ComponentType& type, const SceneComponent& component, nlohmann::ordered_json& j)
    {
        for (size_t index = 0; index < std::min(type.Fields.size(), component.Values.size()); ++index)
            j[type.Fields[index].Key] = WriteValue(type.Fields[index], component.Values[index]);
    }

    static nlohmann::ordered_json WriteSceneComponent(const SceneComponent& component, const ComponentRegistry& components)
    {
        if (!component.Raw.empty())
            return nlohmann::ordered_json::parse(component.Raw);

        nlohmann::ordered_json j = nlohmann::ordered_json::object();

        if (const ComponentType* type = FindComponentType(components, component.Type))
            WriteFields(*type, component, j);

        return j;
    }

    static SceneNode ParseNode(const nlohmann::ordered_json& j, const ComponentRegistry& components, const ResolvedRefs& refs, std::string_view file)
    {
        SceneNode node;

        node.Name = j.value("name", std::string{});

        const auto id = j.find("id");
        node.Id = id != j.end() ? AssetID::FromString(id->get<std::string>()) : AssetID{};
        if (!node.Id)
            throw std::runtime_error(std::format("an entity ('{}') has no valid id", node.Name));

        node.Active = j.value("active", true);

        // The fields of the components that are part of the node, like the transform, are the node's own keys
        for (const ComponentType& type : components.Types())
        {
            if (type.InlineInFile)
                node.Components.push_back(ReadFieldsFrom(type, j, refs, file));
        }

        // Everything else is a component, by its type's id
        for (const auto& [key, value] : j.items())
        {
            if (!components.IsNodeKey(key))
                node.Components.push_back(ReadSceneComponent(key, value, components, refs, file));
        }

        if (const auto instance = j.find("instance"); instance != j.end() && RefAt(refs, *instance, file))
            node.Instance = refs.At<SceneAsset>(*instance);

        if (const auto children = j.find("children"); children != j.end())
        {
            if (!children->is_array())
                throw std::runtime_error("'children' isn't a list");

            for (const nlohmann::ordered_json& child : *children)
                node.Children.push_back(ParseNode(child, components, refs, file));
        }

        return node;
    }

    static nlohmann::ordered_json WriteNode(const SceneNode& node, const ComponentRegistry& components)
    {
        nlohmann::ordered_json j;

        j["id"] = node.Id.ToString();
        j["name"] = node.Name;
        j["active"] = node.Active;

        for (const SceneComponent& component : node.Components)
        {
            if (const ComponentType* type = FindInlineType(components, component.Type))
                WriteFields(*type, component, j);
        }

        for (const SceneComponent& component : node.Components)
        {
            if (!FindInlineType(components, component.Type))
                j[component.Type] = WriteSceneComponent(component, components);
        }

        if (node.Instance)
            j["instance"] = asset_references::Bare(node.Instance);

        if (!node.Children.empty())
        {
            nlohmann::ordered_json children = nlohmann::ordered_json::array();

            for (const SceneNode& child : node.Children)
                children.push_back(WriteNode(child, components));

            j["children"] = std::move(children);
        }

        return j;
    }

    // The asset references among the fields of a type, in the object that has them
    static bool WalkFieldReferences(nlohmann::ordered_json& fields, const ComponentType& type, const RefVisitor& visit)
    {
        bool visited = false;

        for (const FieldInfo& field : type.Fields)
        {
            const auto value = fields.find(field.Key);
            if (value == fields.end())
                continue;

            if (field.Type == FieldType::Asset)
            {
                visited = visit(*value, field.Asset, std::string_view()) || visited;
            }
            else if (field.Type == FieldType::AssetList && value->is_array())
            {
                for (nlohmann::ordered_json& ref : *value)
                    visited = visit(ref, field.Asset, std::string_view()) || visited;
            }
        }

        return visited;
    }

    static bool WalkNodeReferences(nlohmann::ordered_json& node, const ComponentRegistry& components, const RefVisitor& visit)
    {
        if (!node.is_object())
            return false;

        bool visited = false;

        // The asset fields of the components that are registered. Those of the others can't be told from other values.
        for (const ComponentType& type : components.Types())
        {
            if (type.InlineInFile)
                visited = WalkFieldReferences(node, type, visit) || visited;
        }

        for (auto& [key, component] : node.items())
        {
            const ComponentType* type = components.IsNodeKey(key) ? nullptr : FindComponentType(components, key);
            if (type && component.is_object())
                visited = WalkFieldReferences(component, *type, visit) || visited;
        }

        if (const auto instance = node.find("instance"); instance != node.end())
            visited = visit(*instance, AssetType::Of<SceneAsset>(), std::string_view()) || visited;

        if (const auto children = node.find("children"); children != node.end() && children->is_array())
        {
            for (nlohmann::ordered_json& child : *children)
                visited = WalkNodeReferences(child, components, visit) || visited;
        }

        return visited;
    }

    // Gives the nodes that have no id one, first among their keys as ToJson has it
    static bool AddNodeIds(nlohmann::ordered_json& node)
    {
        if (!node.is_object())
            return false;

        bool added = false;

        if (!node.contains("id"))
        {
            nlohmann::ordered_json withId = nlohmann::ordered_json::object();
            withId["id"] = AssetID::Generate().ToString();

            for (auto& [key, value] : node.items())
                withId[key] = std::move(value);

            node = std::move(withId);
            added = true;
        }

        if (const auto children = node.find("children"); children != node.end() && children->is_array())
        {
            for (nlohmann::ordered_json& child : *children)
                added = AddNodeIds(child) || added;
        }

        return added;
    }

    std::span<const std::string_view> SceneFormat::Extensions() const
    {
        static constexpr std::string_view exts[] = { ".scene" };
        return exts;
    }

    std::string_view SceneFormat::NewFileTemplate() const
    {
        return kNewSceneTemplate;
    }

    std::optional<std::string> SceneFormat::NewFile(const nlohmann::ordered_json& templateFile, const ResolvedRefs& refs) const
    {
        std::optional<SceneData> data = FromJson(templateFile, refs, kNewSceneTemplate);
        if (!data)
        {
            LOG_ERROR("[SceneFormat] Can't read {}", kNewSceneTemplate);
            return std::nullopt;
        }

        // The template's ids are its own, so each new scene gets new ones, for two new scenes not to share any
        scene_data::GiveNewIds(*data);
        return Dump(ToJson(*data));
    }

    bool SceneFormat::Walk(nlohmann::ordered_json& file, const RefVisitor& visit) const
    {
        bool visited = false;

        if (const auto entities = file.find("entities"); entities != file.end() && entities->is_array())
        {
            for (nlohmann::ordered_json& entity : *entities)
                visited = WalkNodeReferences(entity, m_components, visit) || visited;
        }

        return visited;
    }

    std::string SceneFormat::Dump(const nlohmann::ordered_json& file) const
    {
        const std::string text = file.dump(2);

        std::string result;
        result.reserve(text.size());

        size_t position = 0;
        while (position < text.size())
        {
            const size_t open = text.find("[\n", position);
            if (open == std::string::npos)
                break;

            const size_t end = text.find_first_not_of("0123456789.+-eE, \n", open + 1);
            result.append(text, position, open + 1 - position);
            position = open + 1;

            if (end == std::string::npos || text[end] != ']')
                continue;

            for (size_t i = open + 1; i < end; ++i)
            {
                if (text[i] == ',')
                    result += ", ";
                else if (text[i] != ' ' && text[i] != '\n')
                    result += text[i];
            }

            result += ']';
            position = end + 1;
        }

        result.append(text, position);
        return result + "\n";
    }

    bool SceneFormat::FillIds(nlohmann::ordered_json& file) const
    {
        bool added = false;

        if (const auto entities = file.find("entities"); entities != file.end() && entities->is_array())
        {
            for (nlohmann::ordered_json& entity : *entities)
                added = AddNodeIds(entity) || added;
        }

        return added;
    }

    std::optional<SceneData> SceneFormat::FromJson(const nlohmann::ordered_json& file, const ResolvedRefs& refs, std::string_view name) const
    {
        try
        {
            const int version = file.value("version", kSceneVersion);
            if (version < 1 || version > kSceneVersion)
            {
                LOG_ERROR("[Scene] '{}' has version {}, and this editor reads up to {}", name, version, kSceneVersion);
                return std::nullopt;
            }

            SceneData data;

            if (const auto environment = file.find("environment"); environment != file.end())
            {
                data.Settings.Ambient = ReadVec3(*environment, "ambient", data.Settings.Ambient);
                data.Settings.PostProcessing.Exposure = environment->value("exposure", data.Settings.PostProcessing.Exposure);
                data.Settings.PostProcessing.Mapper = ParseToneMapper(environment->value("toneMapper", std::string("gt7")));
            }

            if (const auto mainCamera = file.find("mainCamera"); mainCamera != file.end())
                data.Settings.MainCamera = AssetID::FromString(mainCamera->get<std::string>());

            if (const auto entities = file.find("entities"); entities != file.end())
            {
                if (!entities->is_array())
                    throw std::runtime_error("'entities' isn't a list");

                for (const nlohmann::ordered_json& entity : *entities)
                    data.Roots.push_back(ParseNode(entity, m_components, refs, name));
            }

            return data;
        }
        catch (const std::exception& e)
        {
            LOG_ERROR("[Scene] Invalid scene file '{}': {}", name, e.what());
            return std::nullopt;
        }
    }

    nlohmann::ordered_json SceneFormat::ToJson(const SceneData& data) const
    {
        nlohmann::ordered_json j;

        j["version"] = kSceneVersion;
        j["environment"] = {
            { "ambient", WriteVec3(data.Settings.Ambient) },
            { "exposure", ShortNumber(data.Settings.PostProcessing.Exposure) },
            { "toneMapper", ToneMapperName(data.Settings.PostProcessing.Mapper) }
        };

        // Left out while unset, for a scene without one to be written as it always was
        if (data.Settings.MainCamera)
            j["mainCamera"] = data.Settings.MainCamera.ToString();

        nlohmann::ordered_json entities = nlohmann::ordered_json::array();

        for (const SceneNode& root : data.Roots)
            entities.push_back(WriteNode(root, m_components));

        j["entities"] = std::move(entities);

        return j;
    }
}
