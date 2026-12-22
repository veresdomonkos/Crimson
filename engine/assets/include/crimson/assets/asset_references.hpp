#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include <nlohmann/json.hpp>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/asset_id.hpp"
#include "crimson/assets/value_json.hpp"
#include "crimson/types/type_info.hpp"

namespace crimson
{
    class TypeRegistry;

    // The JSON object the text holds. Nothing if it isn't one, which is logged under the name.
    [[nodiscard]] std::optional<nlohmann::ordered_json> ReadJsonObject(std::string_view text, std::string_view name);

    // How the JSON documents point to other assets: { "guid": ..., "path": ... }, or only a path when written by hand.
    // Reading and writing a reference, updating them after a move and filling guids are the same for every document, whose
    // type says where they are.
    namespace asset_references
    {
        // The id goes first, and the path is what's left if the id went away. One whose asset isn't there keeps its id
        // (made up from the path if it had none), and AssetDatabase remembers how it was written and as what type, for
        // Write. One to an asset of another type is dropped, with a warning.
        [[nodiscard]] AssetID Read(const AssetDatabase& assets, const nlohmann::ordered_json& ref, const TypeInfo& expected, std::string_view context);

        template <typename T>
        [[nodiscard]] TypedAssetID<T> Read(const AssetDatabase& assets, const nlohmann::ordered_json& ref, std::string_view context)
        {
            return assets.As<T>(Read(assets, ref, TypeOf<T>(), context));
        }

        // The guid the reference was written with, whether its asset exists or not, and empty if it has none that can be read
        [[nodiscard]] AssetID WrittenId(const nlohmann::ordered_json& ref);

        // Both the id and the path, so the reference survives either changing
        [[nodiscard]] nlohmann::ordered_json Write(const AssetDatabase& assets, AssetID id);

        // The text with the references to assets that moved (old path to id) pointed at where they are now, and the rest
        // of it as it is. Nothing if the text isn't an object, or no reference moved.
        [[nodiscard]] std::optional<std::string> UpdateMoved(const TypeInfo& type, std::string_view text, const std::unordered_map<std::string, AssetID>& moved, const AssetDatabase& assets);

        // The text with the ids the document needs to stay the same across loads (like a scene's entity ids), and the guid
        // written into each reference that finds its asset by path alone, or by a guid that is unreadable or stale.
        // Nothing if the text isn't an object, or it lacked none. The name is what warnings report.
        [[nodiscard]] std::optional<std::string> FillMissing(const TypeInfo& type, std::string_view text, const AssetDatabase& assets, std::string_view name);

        // The same on a document that was read already. Returns whether it changed anything.
        bool FillMissing(const TypeInfo& type, nlohmann::ordered_json& file, const AssetDatabase& assets, std::string_view name);
    }

    // Reading and writing what a whole file or a meta holds, as the object of the type that is saved: its fields, and for a
    // scene its entities (AssetBody)
    namespace documents
    {
        // The text of a document: two spaces of indent and a line feed at the end, with lists of numbers staying on one
        // line, for vectors to read as vectors
        [[nodiscard]] std::string Dump(const nlohmann::ordered_json& file);

        // The value a key finds in an object, where a key with dots in it is nested in objects of those names, like
        // "environment.ambient". Null if it isn't there.
        [[nodiscard]] const nlohmann::ordered_json* FindKey(const nlohmann::ordered_json& object, std::string_view key);
        [[nodiscard]] nlohmann::ordered_json* FindKey(nlohmann::ordered_json& object, std::string_view key);

        // Sets the value under the key, making the objects of a key with dots on the way
        void SetKey(nlohmann::ordered_json& object, std::string_view key, nlohmann::ordered_json value);

        // Reads the file into the object, which is made with its defaults for a key that isn't there to keep. Returns false if
        // a value is of the wrong type, which is logged under the name.
        [[nodiscard]] bool Read(const nlohmann::ordered_json& file, MutAnyPtr object, const AssetDatabase& assets, std::string_view name);

        [[nodiscard]] nlohmann::ordered_json Write(ConstAnyPtr object, const AssetDatabase& assets);

        // Visits the references in the file of an object of the type, without loading it. Returns whether any visit changed one.
        bool WalkReferences(const TypeInfo& type, nlohmann::ordered_json& file, const TypeRegistry& types, const RefVisitor& visit);
    }
}
