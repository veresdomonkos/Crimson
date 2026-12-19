#pragma once
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/asset_references.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/field_builder.hpp"

namespace crimson
{
    class AssetManager;

    // For an asset: dropping such an asset in the Scene view makes an entity with this component (SpawnsFrom), or sets it
    // on the entity under the mouse (DropTarget, the first entry of a list)
    struct AssetHints
    {
        bool SpawnsFrom = false;
        bool DropTarget = false;

        // Whether the field offers to empty itself. Off for one that is no good empty, like a material's shader.
        bool Resettable = true;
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

    // What dropping an asset of a type on the scene does with a field that holds one: makes an entity with this component
    // (SpawnsFrom), or sets it on the entity under the mouse (DropTarget, the first entry of a list)
    struct AssetDrop
    {
        const TypeInfo* Type = nullptr;
        bool SpawnsFrom = false;
        bool DropTarget = false;

        // Sets the target's field to the asset. A list is sized to its entries first, and one without any has nowhere to
        // put it, which returns false.
        std::function<bool(MutAnyPtr target, AssetID asset, const AssetManager& assets)> Assign;
    };

    // What a field has that holds assets, which is attached to it by the traits of their type: the references in it, and what
    // dropping an asset on it does
    struct AssetFieldFacet
    {
        // On the JSON of the field's value: visits the references in it. Returns whether any visit did.
        std::function<bool(nlohmann::ordered_json& value, ConstAnyPtr document, const RefVisitor& visit)> WalkReferences;

        // Gives the ids a document needs to stay the same across loads, like a scene's entity ids, on the JSON of the field's
        // value. Returns whether it changed.
        std::function<bool(nlohmann::ordered_json& value)> FillIds;

        // The assets the target's value refers to
        std::function<void(ConstAnyPtr target, ConstAnyPtr document, const std::function<void(AssetID)>& visit)> ForEachReference;

        // Set for a field that holds an asset, or a list of them
        std::optional<AssetDrop> Drop;
    };

    template <>
    struct TypeDescription<AssetFieldFacet>
    {
        static constexpr std::string_view kId = "crimson.facet.asset_field";
        static constexpr std::string_view kName = "Asset field";
    };

    // What dropping an asset on the field does, or null for a field that takes none
    [[nodiscard]] inline const AssetDrop* DropOf(const FieldInfo& field)
    {
        const AssetFieldFacet* facet = field.Facets.Find<AssetFieldFacet>();
        return facet && facet->Drop ? &*facet->Drop : nullptr;
    }

    // The widgets of the asset fields, which the editor adds to the ones a field is drawn with (FieldWidgets::Extensions)
    struct AssetFieldWidgets
    {
        // An empty one shows what it is given for it, and a reset goes to its own reset value
        std::function<bool(std::string_view label, AssetID& id, const TypeInfo& type, AssetID empty, AssetID reset, bool resettable)> Asset;

        // The asset whose import settings these are, for fields about what its import made. Empty everywhere else.
        AssetID Owner;
    };

    template <>
    struct TypeDescription<AssetFieldWidgets>
    {
        static constexpr std::string_view kId = "crimson.widgets.asset_field";
        static constexpr std::string_view kName = "Asset field widgets";
    };

    // The asset database of an AssetManager, for what only has the manager declared
    [[nodiscard]] const AssetDatabase& DatabaseOf(const AssetManager& assets);

    // What reading and writing the manager's documents needs, for the same
    [[nodiscard]] DocumentContext ContextOf(const AssetManager& assets);

    namespace detail
    {
        // The context that reading and writing a document is given, which is logged and null if it is something else
        [[nodiscard]] inline const DocumentContext* DocumentOf(ConstAnyPtr document)
        {
            const DocumentContext* context = document.TryAs<DocumentContext>();
            if (!context)
                LOG_ERROR("[Assets] A field with an asset was read or written without the document it is part of");

            return context;
        }
    }

    // Written as a reference to the asset, which is read as the kind it is of. A missing asset keeps its id, for the file
    // to keep the reference until it is back.
    template <typename A>
    struct FieldTraits<TypedAssetID<A>>
    {
        using Hints = AssetHints;

        // False for a reference that names nothing, which a map leaves out. A warning is for one the file did name.
        static bool Read(const nlohmann::ordered_json& j, TypedAssetID<A>& value, const FieldReadContext& context)
        {
            const DocumentContext* document = detail::DocumentOf(context.Document);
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
            const DocumentContext* context = detail::DocumentOf(document);
            if (!context)
                return std::nullopt;

            return asset_references::Write(context->Assets, value);
        }

        // The references in the field, and what dropping an asset on it does
        template <typename T>
        static void Attach(FieldInfo& info, const FieldPath<T, TypedAssetID<A>>& path, const AssetHints& hints)
        {
            AssetFieldFacet& facet = info.Facets.Add<AssetFieldFacet>();

            facet.WalkReferences = [path](nlohmann::ordered_json& value, ConstAnyPtr, const RefVisitor& visit)
            {
                bool visited = false;
                path.ForEachJson(value, [&](nlohmann::ordered_json& reference, std::string_view place) { visited = visit(reference, TypeOf<A>(), place) || visited; });
                return visited;
            };

            facet.ForEachReference = [path](ConstAnyPtr target, ConstAnyPtr, const std::function<void(AssetID)>& visit)
            {
                path.ForEach(target, [&](const TypedAssetID<A>& value, std::string_view)
                {
                    if (value)
                        visit(value);
                });
            };

            if (path.HasFirst())
            {
                facet.Drop = AssetDrop{
                    .Type = &TypeOf<A>(),
                    .SpawnsFrom = hints.SpawnsFrom,
                    .DropTarget = hints.DropTarget,
                    .Assign = [path](MutAnyPtr target, AssetID asset, const AssetManager& assets)
                    {
                        TypedAssetID<A>* slot = path.First(target, &assets);
                        if (!slot)
                            return false;

                        const std::optional<TypedAssetID<A>> typed = DatabaseOf(assets).template TryAs<A>(asset);
                        if (!typed)
                            return false;

                        *slot = *typed;
                        return true;
                    } };
            }
        }

        // An empty field shows its reset value in its place, as a list's entries show what they use, and a reset empties it
        template <typename T>
        static bool Draw(std::string_view label, TypedAssetID<A>& value, const HintsFor<T, TypedAssetID<A>>& hints, const T&, const TypedAssetID<A>& reset, const FieldWidgets& widgets)
        {
            const AssetFieldWidgets* asset = widgets.Extensions.template Find<AssetFieldWidgets>();
            const AssetManager* assets = widgets.Context.template TryAs<AssetManager>();
            if (!asset || !asset->Asset || !assets)
                return false;

            AssetID id = value;
            if (!asset->Asset(label, id, TypeOf<A>(), reset, AssetID{}, hints.Resettable))
                return false;

            if (!id)
            {
                value = {};
                return true;
            }

            const std::optional<TypedAssetID<A>> typed = DatabaseOf(*assets).template TryAs<A>(id);
            if (!typed)
                return false;

            value = *typed;
            return true;
        }
    };

    // Written as the map it holds, with null for none. Drawn as one row per output of type A that the owner's last import
    // made, which shows the sub-asset itself while the row has no entry.
    template <typename A>
    struct FieldTraits<SubAssetRemap<A>>
    {
        using Hints = NoHints;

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
                if (FieldTraits<TypedAssetID<A>>::Read(element, asset, FieldReadContext{ context.Document, context.File, name }))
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
                else if (std::optional<nlohmann::ordered_json> written = FieldTraits<TypedAssetID<A>>::Write(asset, document))
                {
                    object[name] = std::move(*written);
                }
            }

            return object;
        }

        // The references are the map's
        template <typename T>
        static void Attach(FieldInfo& info, const FieldPath<T, SubAssetRemap<A>>& path, const NoHints&)
        {
            FieldTraits<std::map<std::string, TypedAssetID<A>>>::template Attach<T>(info, path.Through(&SubAssetRemap<A>::Assets), NoHints{});
        }

        template <typename T>
        static bool Draw(std::string_view label, SubAssetRemap<A>& value, const HintsFor<T, SubAssetRemap<A>>&, const T&, const SubAssetRemap<A>&, const FieldWidgets& widgets)
        {
            const AssetFieldWidgets* asset = widgets.Extensions.template Find<AssetFieldWidgets>();
            const AssetManager* assets = widgets.Context.template TryAs<AssetManager>();
            if (!asset || !asset->Asset || !asset->Owner || !assets)
                return false;

            const AssetDatabase& database = DatabaseOf(*assets);

            std::vector<std::string> names;
            for (const ImportedOutput& output : database.OutputsOf(asset->Owner))
            {
                if (output.Type == &TypeOf<A>())
                    names.push_back(output.Name);
            }

            if (names.empty())
                return false;

            return widgets.List(label, names.size(), [&]
            {
                bool changed = false;

                for (size_t index = 0; index < names.size(); ++index)
                {
                    changed = widgets.Entry(index, [&]
                    {
                        const std::string& name = names[index];
                        const AssetID own = AssetID::FromName(asset->Owner, name);

                        const auto found = value.Assets.find(name);
                        AssetID picked = found != value.Assets.end() ? AssetID(found->second) : own;

                        // An empty row is none, and a reset goes back to the sub-asset
                        if (!asset->Asset(name, picked, TypeOf<A>(), AssetID{}, own, true))
                            return false;

                        if (picked == own)
                        {
                            value.Assets.erase(name);
                            return true;
                        }

                        if (!picked)
                        {
                            value.Assets[name] = {};
                            return true;
                        }

                        const std::optional<TypedAssetID<A>> typed = database.TryAs<A>(picked);
                        if (!typed)
                            return false;

                        value.Assets[name] = *typed;
                        return true;
                    }) || changed;
                }

                return changed;
            });
        }
    };
}
