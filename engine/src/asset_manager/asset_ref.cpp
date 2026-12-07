#include "asset_ref.hpp"

#include <exception>
#include <string>
#include <utility>

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    // The guid a reference was written with, whether its asset exists or not
    template <typename Json>
    static AssetID ReadGuid(const Json& ref)
    {
        if (ref.contains("guid") && ref["guid"].is_string())
        {
            try
            {
                return AssetID::FromString(ref["guid"].template get<std::string>());
            }
            catch (const std::exception&) {}
        }

        return {};
    }

    // The asset a reference's guid names, if it still exists
    template <typename Json>
    static AssetID ReadGuid(const AssetDatabase& assets, const Json& ref)
    {
        const AssetID id = assets.Redirect(ReadGuid(ref));
        return id && assets.GetInfo(id) ? id : AssetID{};
    }

    // A string reference is its own path, an object's is its "path"
    template <typename Json>
    static std::string RefPath(const Json& ref)
    {
        if (ref.is_string())
            return ref.template get<std::string>();

        return ref.is_object() && ref.contains("path") && ref["path"].is_string() ? ref["path"].template get<std::string>() : std::string();
    }

    // A guid that is there, but isn't one
    template <typename Json>
    static bool HasBadGuid(const Json& ref)
    {
        return ref.is_object() && ref.contains("guid") && !ref["guid"].is_null() && !ReadGuid(ref);
    }

    static AssetID RememberMissing(const AssetDatabase& assets, AssetID id, std::string path, AssetType type, std::string_view context)
    {
        const bool pathOnly = !id;
        if (pathOnly)
            id = AssetID::FromName(kAssetPathNamespace, path);

        const std::string shown = path.empty() ? id.ToString() : path;

        if (assets.RememberMissing(id, { .Path = std::move(path), .PathOnly = pathOnly, .Type = type }))
            LOG_WARN("[Assets] {}: {} is missing, the reference is kept for when it is back", context, shown);

        return id;
    }

    // A missing one is remembered as the type it was expected to be
    static AssetID ReadAnyAssetRef(const AssetDatabase& assets, const nlohmann::json& ref, AssetType expected, std::string_view context)
    {
        if (ref.is_string())
        {
            std::string path = RefPath(ref);
            if (const AssetID id = assets.FindId(path))
                return id;

            return path.empty() ? AssetID{} : RememberMissing(assets, {}, std::move(path), expected, context);
        }

        if (!ref.is_object())
            return {};

        if (const AssetID id = ReadGuid(assets, ref))
            return id;

        std::string path = RefPath(ref);
        const bool badGuid = HasBadGuid(ref);

        if (const AssetID byPath = path.empty() ? AssetID{} : assets.FindId(path))
        {
            if (badGuid)
                LOG_WARN("[Assets] {}: unreadable guid {}, found by path '{}'", context, ref["guid"].dump(), path);
            else
                LOG_WARN("[Assets] {}: stale guid, found by path '{}'", context, path);

            return byPath;
        }

        if (badGuid)
            LOG_WARN("[Assets] {}: unreadable guid {}", context, ref["guid"].dump());

        const AssetID guid = ReadGuid(ref);
        return guid || !path.empty() ? RememberMissing(assets, guid, std::move(path), expected, context) : AssetID{};
    }

    AssetID ReadAssetRef(const AssetDatabase& assets, const nlohmann::json& ref, AssetType expected, std::string_view context)
    {
        if (!expected)
            return {};

        const AssetID id = ReadAnyAssetRef(assets, ref, expected, context);
        if (!id)
            return id;

        // What AssetDatabase::As checks
        const AssetInfo* info = assets.GetInfo(id);
        const MissingAssetRef* missing = info ? nullptr : assets.GetMissing(id);
        const AssetType actual = info ? info->Type : missing ? missing->Type : AssetType{};

        if (actual == expected)
            return id;

        // A broken file rather than one that is away for a while, so it isn't kept
        LOG_WARN("[Assets] {}: {} isn't a {}", context, info ? info->Path : id.ToString(), expected.Name());
        return {};
    }

    nlohmann::ordered_json WriteAssetRef(const AssetDatabase& assets, AssetID id)
    {
        if (const AssetInfo* info = assets.GetInfo(id))
            return { { "guid", id.ToString() }, { "path", info->Path } };

        // Written back as it was read, for it to work again once the file is back
        if (const MissingAssetRef* missing = assets.GetMissing(id))
        {
            if (missing->PathOnly)
                return missing->Path;

            nlohmann::ordered_json ref = { { "guid", id.ToString() } };
            if (!missing->Path.empty())
                ref["path"] = missing->Path;

            return ref;
        }

        return {};
    }

    bool AddMissingGuid(nlohmann::ordered_json& ref, const AssetDatabase& assets, AssetType expected, std::string_view context)
    {
        if (!expected || ReadGuid(assets, ref))
            return false;

        const std::string path = RefPath(ref);
        if (path.empty())
            return false;

        const AssetID id = assets.FindId(path);
        const AssetInfo* info = id ? assets.GetInfo(id) : nullptr;
        if (!info || info->Type != expected)
            return false;

        if (HasBadGuid(ref))
            LOG_WARN("[Assets] {}: unreadable guid {}, written from path '{}'", context, ref["guid"].dump(), path);
        else if (ReadGuid(ref))
            LOG_WARN("[Assets] {}: stale guid, written from path '{}'", context, path);

        ref = WriteAssetRef(assets, id);
        return true;
    }

    bool UpdateAssetRef(nlohmann::ordered_json& ref, const std::unordered_map<std::string, AssetID>& moved, const AssetDatabase& assets)
    {
        const bool hasPath = ref.is_object() && ref.contains("path") && ref["path"].is_string();
        if (!ref.is_string() && !hasPath)
            return false;

        const auto it = moved.find(hasPath ? ref["path"].get<std::string>() : ref.get<std::string>());
        if (it == moved.end())
            return false;

        // The id wins over the path when reading, so this one was about something else that used to be there
        if (hasPath)
        {
            if (const AssetID id = ReadGuid(assets, ref); id && id != it->second)
                return false;
        }

        ref = WriteAssetRef(assets, it->second);
        return true;
    }
}
