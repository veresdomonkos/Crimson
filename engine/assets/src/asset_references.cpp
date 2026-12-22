#include "crimson/assets/asset_references.hpp"

#include <algorithm>
#include <exception>
#include <string>
#include <utility>

#include "crimson/assets/asset_fields.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_registry.hpp"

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

    // The JSON object a text holds, changed by edit, as it is dumped. Nothing if the text isn't an object or edit changed nothing.
    template <typename Edit>
    static std::optional<std::string> EditJsonObject(std::string_view text, const Edit& edit)
    {
        nlohmann::ordered_json file = nlohmann::ordered_json::parse(text, nullptr, false);
        if (!file.is_object())
            return std::nullopt;

        return edit(file) ? std::optional(documents::Dump(file)) : std::nullopt;
    }

    std::optional<nlohmann::ordered_json> ReadJsonObject(std::string_view text, std::string_view name)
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

        return file;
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
            const AssetInfo* info = assets.GetInfo(id);
            const MissingAsset* missing = info ? nullptr : assets.GetMissing(id);
            const TypeInfo* actual = info ? info->Type : missing ? missing->Type : nullptr;

            if (actual == &expected)
                return id;

            // A broken file rather than one that is away for a while, so it isn't kept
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

        std::optional<std::string> UpdateMoved(std::span<const FieldInfo> fields, std::string_view text, const std::unordered_map<std::string, AssetID>& moved, const DocumentContext& context)
        {
            return EditJsonObject(text, [&](nlohmann::ordered_json& file)
            {
                return documents::WalkReferences(file, fields, context, [&](nlohmann::ordered_json& ref, const TypeInfo&, std::string_view) { return UpdateAssetRef(ref, moved, context.Assets); });
            });
        }

        bool FillMissing(std::span<const FieldInfo> fields, nlohmann::ordered_json& file, const DocumentContext& context, std::string_view name)
        {
            // The ids first, as they can change where the references are
            bool filled = false;
            for (const FieldInfo& field : fields)
            {
                nlohmann::ordered_json* value = documents::FindKey(file, field.Key);
                if (!value)
                    continue;

                ForEachJsonLeaf(*field.Type, *value, [&](const TypeInfo& leaf, nlohmann::ordered_json& json, std::string_view)
                {
                    if (const ReferenceFacet* own = leaf.Facets.Find<ReferenceFacet>())
                        filled = own->FillIds(json) || filled;
                });
            }

            const bool written = documents::WalkReferences(file, fields, context, [&](nlohmann::ordered_json& ref, const TypeInfo& expected, std::string_view place)
            {
                return AddMissingGuid(ref, context.Assets, expected, PlaceOf(name, place));
            });

            return filled || written;
        }

        std::optional<std::string> FillMissing(std::span<const FieldInfo> fields, std::string_view text, const DocumentContext& context, std::string_view name)
        {
            return EditJsonObject(text, [&](nlohmann::ordered_json& file) { return FillMissing(fields, file, context, name); });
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

        const nlohmann::ordered_json* FindKey(const nlohmann::ordered_json& object, std::string_view key)
        {
            const nlohmann::ordered_json* current = &object;

            while (true)
            {
                if (!current->is_object())
                    return nullptr;

                const size_t dot = key.find('.');
                const auto found = current->find(std::string(key.substr(0, dot)));
                if (found == current->end())
                    return nullptr;

                if (dot == std::string_view::npos)
                    return &*found;

                current = &*found;
                key = key.substr(dot + 1);
            }
        }

        nlohmann::ordered_json* FindKey(nlohmann::ordered_json& object, std::string_view key)
        {
            return const_cast<nlohmann::ordered_json*>(FindKey(std::as_const(object), key));
        }

        void SetKey(nlohmann::ordered_json& object, std::string_view key, nlohmann::ordered_json value)
        {
            nlohmann::ordered_json* current = &object;

            for (size_t dot = key.find('.'); dot != std::string_view::npos; dot = key.find('.'))
            {
                current = &(*current)[std::string(key.substr(0, dot))];
                key = key.substr(dot + 1);
            }

            (*current)[std::string(key)] = std::move(value);
        }

        bool ReadFields(std::span<const FieldInfo> fields, const nlohmann::ordered_json& file, MutAnyPtr target, const DocumentContext& context, std::string_view name)
        {
            try
            {
                for (const FieldInfo& field : fields)
                {
                    if (const nlohmann::ordered_json* value = FindKey(file, field.Key))
                        field.Read(*value, target, FieldReadContext{ &context, name, field.Key });
                }

                return true;
            }
            catch (const std::exception& e)
            {
                LOG_ERROR("[Assets] Invalid document '{}': {}", name, e.what());
                return false;
            }
        }

        bool WalkReferences(nlohmann::ordered_json& object, std::span<const FieldInfo> fields, const DocumentContext& context, const RefVisitor& visit)
        {
            bool visited = false;

            for (const FieldInfo& field : fields)
            {
                nlohmann::ordered_json* value = FindKey(object, field.Key);
                if (!value)
                    continue;

                ForEachJsonLeaf(*field.Type, *value, [&](const TypeInfo& leaf, nlohmann::ordered_json& json, std::string_view place)
                {
                    if (const AssetRefFacet* reference = leaf.Facets.Find<AssetRefFacet>())
                        visited = visit(json, *reference->Asset, place) || visited;
                    else if (const ReferenceFacet* own = leaf.Facets.Find<ReferenceFacet>())
                        visited = own->WalkReferences(json, context, visit) || visited;
                });
            }

            return visited;
        }

        void ForEachReference(std::span<const FieldInfo> fields, ConstAnyPtr target, const DocumentContext& context, const std::function<void(AssetID)>& visit)
        {
            for (const FieldInfo& field : fields)
            {
                ForEachLeaf(field.In(target), [&](ConstAnyPtr leaf, std::string_view)
                {
                    if (const AssetRefFacet* reference = leaf.Type()->Facets.Find<AssetRefFacet>())
                    {
                        if (const AssetID id = reference->Get(leaf))
                            visit(id);
                    }
                    else if (const ReferenceFacet* own = leaf.Type()->Facets.Find<ReferenceFacet>())
                    {
                        own->ForEachReference(leaf, context, visit);
                    }
                });
            }
        }

        nlohmann::ordered_json WriteFields(std::span<const FieldInfo> fields, ConstAnyPtr target, const DocumentContext& context)
        {
            nlohmann::ordered_json file = nlohmann::ordered_json::object();

            for (const FieldInfo& field : fields)
            {
                if (std::optional<nlohmann::ordered_json> written = field.Write(target, &context))
                    SetKey(file, field.Key, std::move(*written));
            }

            return file;
        }
    }
}
