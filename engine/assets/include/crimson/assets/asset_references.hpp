#pragma once
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include "crimson/assets/asset_database.hpp"
#include "crimson/types/field_info.hpp"
#include "crimson/types/type_info.hpp"

namespace crimson
{
    class AssetManager;
    class TypeRegistry;

    // What reading and writing a document needs besides its fields: the assets its references name, and the types of
    // the components the entities of a scene have
    struct DocumentContext
    {
        const AssetDatabase& Assets;
        const TypeRegistry& Types;
    };

    template <>
    struct TypeDescription<DocumentContext>
    {
        static constexpr std::string_view kId = "crimson.document_context";
        static constexpr std::string_view kName = "Document context";
    };

    // The context of the asset widgets and of the lists' entries: what the editor draws the assets of
    template <>
    struct TypeDescription<AssetManager>
    {
        static constexpr std::string_view kId = "crimson.asset_manager";
        static constexpr std::string_view kName = "Asset manager";
    };

    // Gets one reference of a document, the type it is expected to be, and where in the document it sits (like a texture's
    // slot, empty if the field has no more than one place for it). Returns whether it changed the reference.
    using RefVisitor = std::function<bool(nlohmann::ordered_json& ref, const TypeInfo& expected, std::string_view place)>;

    // The JSON object the text holds. Nothing if it isn't one, which is logged under the name.
    [[nodiscard]] std::optional<nlohmann::ordered_json> ReadJsonObject(std::string_view text, std::string_view name);

    // How the JSON documents point to other assets: { "guid": ..., "path": ... }, or only a path when written by hand.
    // Reading and writing a reference, updating them after a move and filling guids are the same for every document, over
    // the fields its kind says it has.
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
        [[nodiscard]] std::optional<std::string> UpdateMoved(std::span<const FieldInfo> fields, std::string_view text, const std::unordered_map<std::string, AssetID>& moved, const DocumentContext& context);

        // The text with the ids the document needs to stay the same across loads (like a scene's entity ids), and the guid
        // written into each reference that finds its asset by path alone, or by a guid that is unreadable or stale.
        // Nothing if the text isn't an object, or it lacked none. The name is what warnings report.
        [[nodiscard]] std::optional<std::string> FillMissing(std::span<const FieldInfo> fields, std::string_view text, const DocumentContext& context, std::string_view name);

        // The same on a document that was read already. Returns whether it changed anything.
        bool FillMissing(std::span<const FieldInfo> fields, nlohmann::ordered_json& file, const DocumentContext& context, std::string_view name);
    }

    // Reading and writing what a file or a meta holds, as the struct of the type that is saved, over the fields it is
    // registered with (TypeInfo::Fields).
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

        // Reads each field's value from its key into the target, which is made with its defaults for a key that isn't
        // there to keep. Returns false if a value is of the wrong type, which is logged under the name.
        [[nodiscard]] bool ReadFields(std::span<const FieldInfo> fields, const nlohmann::ordered_json& file, MutAnyPtr target, const DocumentContext& context, std::string_view name);

        // The JSON of the target's fields, each under its key
        [[nodiscard]] nlohmann::ordered_json WriteFields(std::span<const FieldInfo> fields, ConstAnyPtr target, const DocumentContext& context);

        // Visits the references in the fields' values, in the target that has them. Returns whether any visit did.
        bool WalkReferences(nlohmann::ordered_json& object, std::span<const FieldInfo> fields, const DocumentContext& context, const RefVisitor& visit);
    }
}
