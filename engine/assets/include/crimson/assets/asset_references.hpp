#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include <nlohmann/json.hpp>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/asset_id.hpp"
#include "crimson/assets/value_json.hpp"
#include "crimson/reflection/type_info.hpp"

namespace crimson
{
    class TypeRegistry;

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
        // of it as it is, in the newest version of its type's files. Nothing if the text can't be read, or no reference moved.
        [[nodiscard]] std::optional<std::string> UpdateMoved(const TypeInfo& type, std::string_view text, const std::unordered_map<std::string, AssetID>& moved, const AssetDatabase& assets);

        // The text with the ids the document needs to stay the same across loads (like a scene's entity ids), and the guid
        // written into each reference that finds its asset by path alone, or by a guid that is unreadable or stale.
        // In the newest version too. Nothing if the text can't be read, or it lacked none. The name is what warnings report.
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

        // The JSON of an asset's file, in the newest version of its type's files. Nothing if the text isn't an object, is
        // from a newer version or can't be upgraded, which is logged under the name, as is that an older one was upgraded.
        [[nodiscard]] std::optional<nlohmann::ordered_json> Parse(const TypeInfo& type, std::string_view text, std::string_view name);

        // Reads the file into the object, which is made with its defaults for a key that isn't there to keep. Returns false if
        // a value is of the wrong type, which is logged under the name, as is each key that the type doesn't have.
        [[nodiscard]] bool Read(const nlohmann::ordered_json& file, MutAnyPtr object, const AssetDatabase& assets, std::string_view name);

        [[nodiscard]] nlohmann::ordered_json Write(ConstAnyPtr object, const AssetDatabase& assets);

        // Visits the references in the file of an object of the type, without loading it. Returns whether any visit changed one.
        bool WalkReferences(const TypeInfo& type, nlohmann::ordered_json& file, const TypeRegistry& types, const RefVisitor& visit);
    }
}
