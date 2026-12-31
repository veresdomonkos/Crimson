#include "crimson/assets/asset_references.hpp"

#include <algorithm>
#include <exception>
#include <string>
#include <utility>

#include "crimson/assets/asset_builder.hpp"
#include "crimson/core/log.hpp"
#include "crimson/reflection/type_registry.hpp"
#include "file_upgrades.hpp"

namespace crimson
{
    // The asset a reference's guid names, if it still exists
    static AssetID ReadGuid(const AssetDatabase& assets, const nlohmann::ordered_json& ref)
    {
        const AssetID id = assets.Redirect(asset_references::WrittenId(ref));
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
        return ref.is_object() && ref.contains("guid") && !ref["guid"].is_null() && !asset_references::WrittenId(ref);
    }

    static AssetID RememberMissing(const AssetDatabase& assets, AssetID id, std::string path, const TypeInfo& type, std::string_view context)
    {
        const bool pathOnly = !id;
        if (pathOnly)
            id = AssetID::FromName(kAssetPathNamespace, path);

        const std::string shown = path.empty() ? id.ToString() : path;

        if (assets.RememberMissing(id, { .Path = std::move(path), .PathOnly = pathOnly, .Type = &type }))
            LOG_WARN("[Assets] {}: {} is missing, the reference is kept for when it is back", context, shown);

        return id;
    }

    // A missing one is remembered as the type it was expected to be
    static AssetID ReadAnyAssetRef(const AssetDatabase& assets, const nlohmann::ordered_json& ref, const TypeInfo& expected, std::string_view context)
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

        const AssetID guid = asset_references::WrittenId(ref);
        return guid || !path.empty() ? RememberMissing(assets, guid, std::move(path), expected, context) : AssetID{};
    }

    // Writes the guid of the asset a reference finds by its path into it, when its own guid is absent, can't be read or
    // names an asset that no longer exists. One whose path finds nothing, or an asset of another type, is left as it is,
    // for reading to handle. Returns whether it changed.
    static bool AddMissingGuid(nlohmann::ordered_json& ref, const AssetDatabase& assets, const TypeInfo& expected, std::string_view context)
    {
        if (ReadGuid(assets, ref))
            return false;

        const std::string path = RefPath(ref);
        if (path.empty())
            return false;

        const AssetID id = assets.FindId(path);
        const AssetInfo* info = id ? assets.GetInfo(id) : nullptr;
        if (!info || info->Type != &expected)
            return false;

        if (HasBadGuid(ref))
            LOG_WARN("[Assets] {}: unreadable guid {}, written from path '{}'", context, ref["guid"].dump(), path);
        else if (asset_references::WrittenId(ref))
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

    // What a message about a reference says it is in: the document, and where in it if there is a place
    static std::string PlaceOf(std::string_view name, std::string_view place)
    {
        return place.empty() ? std::string(name) : std::string(name) + " " + std::string(place);
    }

    // The text of an asset's file, changed by edit, as it is dumped. Nothing if it can't be read or edit changed nothing.
    template <typename Edit>
    static std::optional<std::string> EditDocument(const TypeInfo& type, std::string_view text, const Edit& edit)
    {
        nlohmann::ordered_json file = nlohmann::ordered_json::parse(text, nullptr, false);
        if (!file.is_object())
            return std::nullopt;

        try
        {
            UpgradeFile(type, file);
        }
        catch (const std::exception&)
        {
            // Loading the file says why
            return std::nullopt;
        }

        return edit(file) ? std::optional(documents::Dump(file)) : std::nullopt;
    }

    namespace asset_references
    {
        AssetID WrittenId(const nlohmann::ordered_json& ref)
        {
            if (ref.is_object() && ref.contains("guid") && ref["guid"].is_string())
            {
                try
                {
                    return AssetID::FromString(ref["guid"].get<std::string>());
                }
                catch (const std::exception&) {}
            }

            return {};
        }

        AssetID Read(const AssetDatabase& assets, const nlohmann::ordered_json& ref, const TypeInfo& expected, std::string_view context)
        {
            const AssetID id = ReadAnyAssetRef(assets, ref, expected, context);
            if (!id)
                return id;

            // What AssetDatabase::As checks
            if (assets.GetType(id) == &expected)
                return id;

            // A broken file rather than one that is away for a while, so it isn't kept
            const AssetInfo* info = assets.GetInfo(id);
            LOG_WARN("[Assets] {}: {} isn't a {}", context, info ? info->Path : id.ToString(), expected.Name);
            return {};
        }

        nlohmann::ordered_json Write(const AssetDatabase& assets, AssetID id)
        {
            // What a renamed engine asset is now, as reading follows it too, so a reference held under its old id isn't lost
            id = assets.Redirect(id);

            if (const AssetInfo* info = assets.GetInfo(id))
                return { { "guid", id.ToString() }, { "path", info->Path } };

            // Written back as it was read, for it to work again once the file is back
            if (const MissingAsset* missing = assets.GetMissing(id))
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

        std::optional<std::string> UpdateMoved(const TypeInfo& type, std::string_view text, const std::unordered_map<std::string, AssetID>& moved, const AssetDatabase& assets)
        {
            return EditDocument(type, text, [&](nlohmann::ordered_json& file)
            {
                return documents::WalkReferences(type, file, assets.Types(), [&](nlohmann::ordered_json& ref, const TypeInfo&, std::string_view) { return UpdateAssetRef(ref, moved, assets); });
            });
        }

        bool FillMissing(const TypeInfo& type, nlohmann::ordered_json& file, const AssetDatabase& assets, std::string_view name)
        {
            // The ids first, as they can change where the references are
            const AssetBody* body = BodyOf(type);
            const bool filled = body && file.contains(body->Key) && body->FillIds(file.at(body->Key));

            const bool written = documents::WalkReferences(type, file, assets.Types(), [&](nlohmann::ordered_json& ref, const TypeInfo& expected, std::string_view place)
            {
                return AddMissingGuid(ref, assets, expected, PlaceOf(name, place));
            });

            return filled || written;
        }

        std::optional<std::string> FillMissing(const TypeInfo& type, std::string_view text, const AssetDatabase& assets, std::string_view name)
        {
            return EditDocument(type, text, [&](nlohmann::ordered_json& file) { return FillMissing(type, file, assets, name); });
        }
    }

    namespace documents
    {
        std::string Dump(const nlohmann::ordered_json& file)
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

        // Says which keys the object has no place for, before a save writes the file without them
        static void WarnUnknownKeys(const nlohmann::ordered_json& file, const TypeInfo& type, std::string_view name)
        {
            const AssetBody* body = BodyOf(type);

            for (const auto& [key, value] : file.items())
            {
                const bool isVersion = AssetOf(type) && key == kFileVersionKey;

                if (!type.FindField(key) && (!body || body->Key != key) && !isVersion)
                    LOG_WARN("[Assets] '{}': '{}' isn't known, and is lost when the file is saved", name, key);
            }
        }

        std::optional<nlohmann::ordered_json> Parse(const TypeInfo& type, std::string_view text, std::string_view name)
        {
            nlohmann::ordered_json file;

            try
            {
                file = nlohmann::ordered_json::parse(text);
            }
            catch (const nlohmann::json::exception& e)
            {
                LOG_ERROR("[Assets] Invalid JSON in '{}': {}", name, e.what());
                return std::nullopt;
            }

            if (!file.is_object())
            {
                LOG_ERROR("[Assets] '{}': expected an object", name);
                return std::nullopt;
            }

            try
            {
                const int newest = NewestFileVersion(type);

                if (const int version = UpgradeFile(type, file); version < newest)
                    LOG_INFO("[Assets] '{}' is of the older version {}, and is written as version {} when it is saved", name, version, newest);
            }
            catch (const std::exception& e)
            {
                LOG_ERROR("[Assets] Can't read '{}': {}", name, e.what());
                return std::nullopt;
            }

            return file;
        }

        bool Read(const nlohmann::ordered_json& file, MutAnyPtr object, const AssetDatabase& assets, std::string_view name)
        {
            try
            {
                ReadFields(file, object, { assets, name, {} });

                const AssetBody* body = BodyOf(*object.Type());
                if (body && file.contains(body->Key))
                    body->Read(file.at(body->Key), object, { assets, name, body->Key });

                WarnUnknownKeys(file, *object.Type(), name);
                return true;
            }
            catch (const std::exception& e)
            {
                LOG_ERROR("[Assets] Invalid document '{}': {}", name, e.what());
                return false;
            }
        }

        nlohmann::ordered_json Write(ConstAnyPtr object, const AssetDatabase& assets)
        {
            nlohmann::ordered_json file = nlohmann::ordered_json::object();

            // One that never changed has only one version, and doesn't say it
            if (const int version = NewestFileVersion(*object.Type()); version > 1)
                file[kFileVersionKey] = version;

            WriteFields(file, object, assets);

            if (const AssetBody* body = BodyOf(*object.Type()))
                file[body->Key] = body->Write(object, assets);

            return file;
        }

        bool WalkReferences(const TypeInfo& type, nlohmann::ordered_json& file, const TypeRegistry& types, const RefVisitor& visit)
        {
            bool changed = WalkValueReferences(type, file, visit);

            const AssetBody* body = BodyOf(type);
            if (body && file.contains(body->Key))
            {
                body->VisitJson(file.at(body->Key), types, [&](const TypeInfo& part, nlohmann::ordered_json& value)
                {
                    changed = WalkValueReferences(part, value, visit) || changed;
                });
            }

            return changed;
        }
    }
}
