#include "crimson/assets/value_json.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "crimson/assets/asset_builder.hpp"
#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/asset_fields.hpp"
#include "crimson/assets/asset_references.hpp"
#include "crimson/core/color.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/entity_id.hpp"

namespace crimson
{
    double ShortNumber(float value)
    {
        std::array<char, 32> buffer{};
        const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);

        double shortest = value;
        std::from_chars(buffer.data(), written.ptr, shortest);
        return shortest;
    }

    static glm::vec3 ReadVec3(const Json& json)
    {
        return glm::vec3(json.at(0).get<float>(), json.at(1).get<float>(), json.at(2).get<float>());
    }

    static Json WriteVec3(const glm::vec3& value)
    {
        return { ShortNumber(value.x), ShortNumber(value.y), ShortNumber(value.z) };
    }

    static glm::vec4 ReadVec4(const Json& json, const ReadPlace& at)
    {
        if (!json.is_array() || json.size() != 4)
            throw std::runtime_error(std::format("'{}' isn't a list of 4 numbers", at.Key));

        return glm::vec4(json[0].get<float>(), json[1].get<float>(), json[2].get<float>(), json[3].get<float>());
    }

    static Json WriteVec4(const glm::vec4& value)
    {
        return { ShortNumber(value.x), ShortNumber(value.y), ShortNumber(value.z), ShortNumber(value.w) };
    }

    // As x, y, z, w, which is how glTF has them too
    static glm::quat ReadRotation(const Json& json, const ReadPlace& at)
    {
        const glm::vec4 value = ReadVec4(json, at);
        const float length = glm::length(value);

        // Longer or shorter by more than rounding is one that was written by hand
        constexpr float kRounding = 0.000001f;
        if (length < kRounding)
            throw std::runtime_error(std::format("'{}' is all zeros, which is no rotation", at.Key));

        const glm::quat rotation(value.w, value.x, value.y, value.z);
        return std::abs(length - 1.0f) > kRounding ? rotation / length : rotation;
    }

    static Json WriteRotation(const glm::quat& value)
    {
        return WriteVec4({ value.x, value.y, value.z, value.w });
    }

    static bool ReadEnum(const Json& json, MutAnyPtr value, const ReadPlace& at)
    {
        const EnumAccess& access = value.Type()->Enum;
        const std::string key = json.get<std::string>();
        const auto found = std::ranges::find(access.Names, key, &EnumName::Key);

        if (found == access.Names.end())
        {
            LOG_WARN("[Assets] '{}': unknown {} '{}', using the default", at.File, at.Key, key);
            return false;
        }

        access.Set(value, static_cast<size_t>(found - access.Names.begin()));
        return true;
    }

    static std::string WriteEnum(ConstAnyPtr value)
    {
        const EnumAccess& access = value.Type()->Enum;
        const size_t index = access.Get(value);
        return std::string(access.Names[index < access.Names.size() ? index : 0].Key);
    }

    // Null is none. A missing asset keeps its id, for the file to keep the reference until it is back.
    static bool ReadAsset(const Json& json, MutAnyPtr value, const ReadPlace& at)
    {
        const std::string where = at.Key.empty() ? std::string(at.File) : std::format("{} {}", at.File, at.Key);

        const AssetID id = asset_references::Read(at.Assets, json, *value.Type()->AssetId.Refers, where);
        SetAsset(value, id, at.Assets);

        if (id || json.is_null())
            return true;

        LOG_WARN("[Assets] '{}': no asset for {}", where, json.dump());
        return false;
    }

    // Null is none here too, as a list writes it for an unset one
    static bool ReadEntity(const Json& json, MutAnyPtr value)
    {
        value.Type()->EntityId.Set(value, json.is_null() ? EntityID{} : EntityID::FromString(json.get<std::string>()));
        return true;
    }

    static bool ReadAction(const Json& json, MutAnyPtr value)
    {
        value.Type()->ActionId.Set(value, json.is_null() ? ActionID{} : ActionID::FromString(json.get<std::string>()));
        return true;
    }

    bool ReadValue(const Json& json, MutAnyPtr value, const ReadPlace& at)
    {
        const TypeInfo& type = *value.Type();

        switch (type.Kind)
        {
            case ValueKind::Bool:     value.As<bool>() = json.get<bool>(); return true;
            case ValueKind::Int:      value.As<int32_t>() = json.get<int32_t>(); return true;
            case ValueKind::Float:    value.As<float>() = json.get<float>(); return true;
            case ValueKind::Vec3:     value.As<glm::vec3>() = ReadVec3(json); return true;
            case ValueKind::Vec4:     value.As<glm::vec4>() = ReadVec4(json, at); return true;
            case ValueKind::Rotation: value.As<glm::quat>() = ReadRotation(json, at); return true;
            case ValueKind::Color:    value.As<Color>().Rgb = ReadVec3(json); return true;
            case ValueKind::String:   value.As<std::string>() = json.get<std::string>(); return true;
            case ValueKind::Enum:     return ReadEnum(json, value, at);
            case ValueKind::Asset:    return ReadAsset(json, value, at);
            case ValueKind::Entity:   return ReadEntity(json, value);
            case ValueKind::Action:   return ReadAction(json, value);
            case ValueKind::Struct:
                if (!json.is_object())
                    throw std::runtime_error(std::format("'{}' isn't an object", at.Key));

                ReadFields(json, value, at);
                return true;
            case ValueKind::List:
                if (!json.is_array())
                    throw std::runtime_error(std::format("'{}' isn't a list", at.Key));

                // Emptied first, for each element to start from its defaults
                type.List.Resize(value, 0);
                type.List.Resize(value, json.size());

                for (size_t index = 0; index < json.size(); ++index)
                    ReadValue(json[index], type.List.MutableAt(value, index), at);

                return true;
            case ValueKind::Map:
                for (const std::string& key : type.Map.Keys(value))
                    type.Map.Erase(value, key);

                if (!json.is_object())
                    return true;

                // An element that can't be used is dropped, for a missing reference not to stay as an empty one
                for (const auto& [key, element] : json.items())
                {
                    if (!ReadValue(element, type.Map.Insert(value, key), { at.Assets, at.File, key }))
                        type.Map.Erase(value, key);
                }

                return true;
        }

        return false;
    }

    std::optional<Json> WriteValue(ConstAnyPtr value, const AssetDatabase& assets)
    {
        const TypeInfo& type = *value.Type();

        switch (type.Kind)
        {
            case ValueKind::Bool:     return value.As<bool>();
            case ValueKind::Int:      return value.As<int32_t>();
            case ValueKind::Float:    return ShortNumber(value.As<float>());
            case ValueKind::Vec3:     return WriteVec3(value.As<glm::vec3>());
            case ValueKind::Vec4:     return WriteVec4(value.As<glm::vec4>());
            case ValueKind::Rotation: return WriteRotation(value.As<glm::quat>());
            case ValueKind::Color:    return WriteVec3(value.As<Color>().Rgb);
            case ValueKind::String:   return value.As<std::string>();
            case ValueKind::Enum:     return WriteEnum(value);
            case ValueKind::Asset:    return asset_references::Write(assets, type.AssetId.Get(value));
            case ValueKind::Entity:
            {
                const EntityID entity = type.EntityId.Get(value);
                if (!entity)
                    return std::nullopt;

                return entity.ToString();
            }
            case ValueKind::Action:
            {
                const ActionID action = type.ActionId.Get(value);
                if (!action)
                    return std::nullopt;

                return action.ToString();
            }
            case ValueKind::Struct:
            {
                Json object = Json::object();
                WriteFields(object, value, assets);
                return object;
            }
            case ValueKind::List:
            {
                Json list = Json::array();

                // One that has nothing to write is null, for the ones after it to keep their places
                for (size_t index = 0; index < type.List.Size(value); ++index)
                    list.push_back(WriteValue(type.List.At(value, index), assets).value_or(Json()));

                return list;
            }
            case ValueKind::Map:
            {
                const std::vector<std::string> keys = type.Map.Keys(value);
                if (keys.empty())
                    return std::nullopt;

                Json object = Json::object();

                // As in a list, for its key to stay
                for (const std::string& key : keys)
                    object[key] = WriteValue(type.Map.Find(value, key), assets).value_or(Json());

                return object;
            }
        }

        return std::nullopt;
    }

    void ReadFields(const Json& object, MutAnyPtr owner, const ReadPlace& at)
    {
        for (const FieldInfo& field : owner.Type()->Fields)
        {
            if (const auto json = object.find(field.Key); json != object.end())
                ReadValue(*json, field.In(owner), { at.Assets, at.File, field.Key });
        }
    }

    void WriteFields(Json& object, ConstAnyPtr owner, const AssetDatabase& assets)
    {
        for (const FieldInfo& field : owner.Type()->Fields)
        {
            if (std::optional<Json> json = WriteValue(field.In(owner), assets))
                object[field.Key] = std::move(*json);
        }
    }

    static bool WalkReferencesIn(const TypeInfo& type, Json& json, std::string_view place, const RefVisitor& visit)
    {
        bool changed = false;

        switch (type.Kind)
        {
            case ValueKind::Bool:
            case ValueKind::Int:
            case ValueKind::Float:
            case ValueKind::Vec3:
            case ValueKind::Vec4:
            case ValueKind::Rotation:
            case ValueKind::Color:
            case ValueKind::String:
            case ValueKind::Enum:
            case ValueKind::Entity:
            case ValueKind::Action:
                break;
            case ValueKind::Asset:
                changed = visit(json, *type.AssetId.Refers, place);
                break;
            case ValueKind::Struct:
                for (const FieldInfo& field : type.Fields)
                {
                    if (const auto value = json.find(field.Key); value != json.end())
                        changed = WalkReferencesIn(*field.Type, *value, place, visit) || changed;
                }
                break;
            case ValueKind::List:
                if (json.is_array())
                {
                    for (Json& element : json)
                        changed = WalkReferencesIn(*type.List.Element, element, place, visit) || changed;
                }
                break;
            case ValueKind::Map:
                if (json.is_object())
                {
                    for (auto& [key, element] : json.items())
                        changed = WalkReferencesIn(*type.Map.Element, element, key, visit) || changed;
                }
                break;
        }

        return changed;
    }

    bool WalkValueReferences(const TypeInfo& type, Json& json, const RefVisitor& visit)
    {
        return WalkReferencesIn(type, json, {}, visit);
    }

    void ForEachReference(ConstAnyPtr value, const TypeRegistry& types, const std::function<void(AssetID)>& visit)
    {
        if (!value)
            return;

        const auto visitAsset = [&](ConstAnyPtr single)
        {
            if (single.Type()->Kind != ValueKind::Asset)
                return;

            if (const AssetID id = single.Type()->AssetId.Get(single))
                visit(id);
        };

        ForEachSingle(value, visitAsset);

        if (const AssetBody* body = BodyOf(*value.Type()))
            body->VisitValues(value, types, [&](ConstAnyPtr part) { ForEachSingle(part, visitAsset); });
    }
}
