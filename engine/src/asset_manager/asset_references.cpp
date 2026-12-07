#include "crimson/asset_manager/asset_references.hpp"

#include <exception>
#include <string>
#include <utility>

#include "crimson/asset_manager/asset_format.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    // The guid a reference was written with, whether its asset exists or not
    static AssetID ReadGuid(const nlohmann::ordered_json& ref)
    {
        if (ref.contains("guid") && ref["guid"].is_string())
        {
            try
            {
                return AssetID::FromString(ref["guid"].get<std::string>());
            }
            catch (const std::exception&) {}
        }

        return {};
    }

    // The asset a reference's guid names, if it still exists
    static AssetID ReadGuid(const AssetDatabase& assets, const nlohmann::ordered_json& ref)
    {
        const AssetID id = assets.Redirect(ReadGuid(ref));
        return id && assets.GetInfo(id) ? id : AssetID{};
    }

    // A string reference is its own path, an object's is its "path"
    static std::string RefPath(const nlohmann::ordered_json& ref)
    {
        if (ref.is_string())
            return ref.get<std::string>();

        return ref.is_object() && ref.contains("path") && ref["path"].is_string() ? ref["path"].get<std::string>() : std::string();
    }

    // A guid that is there, but isn't one
    static bool HasBadGuid(const nlohmann::ordered_json& ref)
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
    static AssetID ReadAnyAssetRef(const AssetDatabase& assets, const nlohmann::ordered_json& ref, AssetType expected, std::string_view context)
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

    // Writes the guid of the asset a reference finds by its path into it, when its own guid is absent, can't be read or
    // names an asset that no longer exists. One whose path finds nothing, or an asset of another type, is left as it is,
    // for reading to handle. Returns whether it changed.
    static bool AddMissingGuid(nlohmann::ordered_json& ref, const AssetDatabase& assets, AssetType expected, std::string_view context)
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

        ref = asset_references::Write(assets, id);
        return true;
    }

    // Points a reference to an asset that moved (old path to id) at where it is now. Returns whether it changed.
    static bool UpdateAssetRef(nlohmann::ordered_json& ref, const std::unordered_map<std::string, AssetID>& moved, const AssetDatabase& assets)
    {
        const bool hasPath = ref.is_object() && ref.contains("path") && ref["path"].is_string();
        const std::string path = RefPath(ref);
        if (path.empty())
            return false;

        const auto it = moved.find(path);
        if (it == moved.end())
            return false;

        // The id wins over the path when reading, so this one was about something else that used to be there
        if (hasPath)
        {
            if (const AssetID id = ReadGuid(assets, ref); id && id != it->second)
                return false;
        }

        ref = asset_references::Write(assets, it->second);
        return true;
    }

    // What a message about a reference says it is in: the file, and where in it if the format says
    static std::string ContextOf(std::string_view name, std::string_view place)
    {
        return place.empty() ? std::string(name) : std::string(name) + " " + std::string(place);
    }

    // The JSON object a file holds, changed by edit, as the walk dumps it. Nothing if the text isn't an object or edit changed nothing.
    template <typename Edit>
    static std::optional<std::string> EditJsonObject(const ReferenceWalk& walk, std::string_view text, const Edit& edit)
    {
        nlohmann::ordered_json file = nlohmann::ordered_json::parse(text, nullptr, false);
        if (!file.is_object())
            return std::nullopt;

        return edit(file) ? std::optional(walk.Dump(file)) : std::nullopt;
    }

    namespace asset_references
    {
        AssetID Read(const AssetDatabase& assets, const nlohmann::ordered_json& ref, AssetType expected, std::string_view context)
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

        nlohmann::ordered_json Write(const AssetDatabase& assets, AssetID id)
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

        nlohmann::ordered_json Bare(AssetID id)
        {
            return id ? nlohmann::ordered_json{ { "guid", id.ToString() } } : nlohmann::ordered_json();
        }

        void Expand(const ReferenceWalk& walk, nlohmann::ordered_json& file, const AssetDatabase& assets)
        {
            walk.Walk(file, [&](nlohmann::ordered_json& ref, AssetType, std::string_view)
            {
                const AssetID id = ReadGuid(ref);
                if (!id)
                    return false;

                ref = Write(assets, id);
                return true;
            });
        }

        ResolvedRefs Resolve(const ReferenceWalk& walk, nlohmann::ordered_json& file, const AssetDatabase& assets, std::string_view name)
        {
            ResolvedRefs refs;

            walk.Walk(file, [&](nlohmann::ordered_json& ref, AssetType expected, std::string_view place)
            {
                refs.Add(ref, Read(assets, ref, expected, ContextOf(name, place)), expected);
                return false;
            });

            return refs;
        }

        std::optional<std::string> UpdateMoved(const ReferenceWalk& walk, std::string_view text, const std::unordered_map<std::string, AssetID>& moved, const AssetDatabase& assets)
        {
            return EditJsonObject(walk, text, [&](nlohmann::ordered_json& file)
            {
                return walk.Walk(file, [&](nlohmann::ordered_json& ref, AssetType, std::string_view) { return UpdateAssetRef(ref, moved, assets); });
            });
        }

        std::optional<std::string> FillMissing(const ReferenceWalk& walk, std::string_view text, const AssetDatabase& assets, std::string_view name)
        {
            return EditJsonObject(walk, text, [&](nlohmann::ordered_json& file)
            {
                // The ids first, as they can change where the references are
                const bool filled = walk.FillIds(file);

                const bool written = walk.Walk(file, [&](nlohmann::ordered_json& ref, AssetType expected, std::string_view place)
                {
                    return AddMissingGuid(ref, assets, expected, ContextOf(name, place));
                });

                return filled || written;
            });
        }
    }
}
