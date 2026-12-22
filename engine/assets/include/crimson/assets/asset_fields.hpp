#pragma once
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/asset_id.hpp"
#include "crimson/assets/asset_references.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    class AssetManager;

    // What a value that holds an asset is, like a MaterialID
    struct AssetRefFacet
    {
        const TypeInfo* Asset = nullptr; // the type of asset it holds
        AssetID (*Get)(ConstAnyPtr value) = nullptr;

        // An empty id empties it. False, and nothing set, for an asset of another type.
        bool (*Set)(MutAnyPtr value, AssetID asset, const AssetDatabase& assets) = nullptr;
    };

    // What an asset that is dropped on a value of the type is set on: the value, or the first element of a list. Null if
    // that holds no asset, and for a map, which has no first one.
    [[nodiscard]] const AssetRefFacet* DropReferenceOf(const TypeInfo& type);

    // A value with references of its own, in a shape only it knows, like a scene's entities
    struct ReferenceFacet
    {
        // On the JSON of the value: visits the references in it. Returns whether any visit did.
        bool (*WalkReferences)(nlohmann::ordered_json& json, const DocumentContext& context, const RefVisitor& visit) = nullptr;

        // The assets the value refers to
        void (*ForEachReference)(ConstAnyPtr value, const DocumentContext& context, const std::function<void(AssetID)>& visit) = nullptr;

        // Gives the ids a document needs to stay the same across loads, like a scene's entity ids, on the JSON of the value.
        // Returns whether it changed.
        bool (*FillIds)(nlohmann::ordered_json& json) = nullptr;
    };

    // What an importer's settings hand out for some of the outputs of type A its import makes, by the output's name: an
    // entry with an asset is that asset, an entry with an empty id is none, and an output without an entry is its own
    // sub-asset. A row is only the default the model gives out, so it changes nothing that refers to the sub-asset.
    template <typename A>
    struct SubAssetRemap
    {
        std::map<std::string, TypedAssetID<A>> Assets;

        bool operator==(const SubAssetRemap&) const = default;
    };

    // Says that the Inspector draws a remap as one row per output of its type that the owner's last import made, which
    // shows the sub-asset itself while the row has no entry
    struct SubAssetRowsFacet {};

    // Sets the row of an output in a remap to the asset, or to none for an empty id. False, and nothing set, for an asset of
    // another type.
    bool SetSubAssetRow(MutAnyPtr remap, const std::string& output, AssetID asset, const AssetDatabase& assets);

    // The asset database of an AssetManager and its types, for what only has the manager declared
    [[nodiscard]] DocumentContext ContextOf(const AssetManager& assets);

    // The document that reading and writing a value with a reference is given, which is logged and null if it is something else
    [[nodiscard]] const DocumentContext* DocumentOf(ConstAnyPtr document);

    // Written as a reference to the asset, which is read as the kind it is of. A missing asset keeps its id, for the file
    // to keep the reference until it is back.
    template <typename A>
    struct TypeDescription<TypedAssetID<A>>
    {
        static constexpr std::string_view kId = "asset_ref";
        static constexpr std::string_view kName = "Asset reference";

        // False for a reference that names nothing, which a map leaves out. A warning is for one the file did name.
        static bool Read(const nlohmann::ordered_json& j, TypedAssetID<A>& value, const FieldReadContext& context)
        {
            const DocumentContext* document = DocumentOf(context.Document);
            if (!document)
                return false;

            const std::string where = context.Place.empty() ? std::string(context.File) : std::format("{} {}", context.File, context.Place);

            value = asset_references::Read<A>(document->Assets, j, where);
            if (!value && !j.is_null())
                LOG_WARN("[Assets] '{}': no asset for {}", where, j.dump());

            return static_cast<bool>(value);
        }

        static std::optional<nlohmann::ordered_json> Write(const TypedAssetID<A>& value, ConstAnyPtr document)
        {
            const DocumentContext* context = DocumentOf(document);
            if (!context)
                return std::nullopt;

            return asset_references::Write(context->Assets, value);
        }

        static void Describe(TypeBuilder<TypedAssetID<A>>& type)
        {
            type.With(AssetRefFacet{
                .Asset = &TypeOf<A>(),
                .Get = [](ConstAnyPtr value) { return AssetID(value.As<TypedAssetID<A>>()); },
                .Set = [](MutAnyPtr value, AssetID asset, const AssetDatabase& assets)
                {
                    const std::optional<TypedAssetID<A>> typed = asset ? assets.TryAs<A>(asset) : TypedAssetID<A>{};
                    if (!typed)
                        return false;

                    value.As<TypedAssetID<A>>() = *typed;
                    return true;
                } });
        }
    };

    // Written as the map it holds, with null for none
    template <typename A>
    struct TypeDescription<SubAssetRemap<A>>
    {
        static constexpr std::string_view kId = "remap";
        static constexpr std::string_view kName = "Remap";

        // Not through the map's, which drops an element that reads false, and that would turn a null into no entry
        static bool Read(const nlohmann::ordered_json& j, SubAssetRemap<A>& value, const FieldReadContext& context)
        {
            value.Assets.clear();

            if (!j.is_object())
                return true;

            for (const auto& [name, element] : j.items())
            {
                if (element.is_null())
                {
                    value.Assets.emplace(name, TypedAssetID<A>{});
                    continue;
                }

                TypedAssetID<A> asset{};
                if (TypeDescription<TypedAssetID<A>>::Read(element, asset, FieldReadContext{ context.Document, context.File, name }))
                    value.Assets.emplace(name, asset);
            }

            return true;
        }

        static std::optional<nlohmann::ordered_json> Write(const SubAssetRemap<A>& value, ConstAnyPtr document)
        {
            if (value.Assets.empty())
                return std::nullopt;

            nlohmann::ordered_json object = nlohmann::ordered_json::object();

            for (const auto& [name, asset] : value.Assets)
            {
                if (!asset)
                {
                    object[name] = nullptr;
                }
                else if (std::optional<nlohmann::ordered_json> written = TypeDescription<TypedAssetID<A>>::Write(asset, document))
                {
                    object[name] = std::move(*written);
                }
            }

            return object;
        }

        // The references are the map's
        static void Describe(TypeBuilder<SubAssetRemap<A>>& type)
        {
            type.With(MakeMapFacet<SubAssetRemap<A>, &SubAssetRemap<A>::Assets>()).With(SubAssetRowsFacet{});
        }
    };
}
