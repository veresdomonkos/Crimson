#pragma once
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include <nlohmann/json.hpp>

#include "crimson/asset_manager/asset_database.hpp"

namespace crimson
{
    class ReferenceWalk;

    // Gets one reference of a file, the type it is expected to be, and where in the file it sits (like a texture's slot,
    // empty if the file has no more than one place for it). Returns whether it changed the reference.
    using RefVisitor = std::function<bool(nlohmann::ordered_json& ref, AssetType expected, std::string_view place)>;

    // The assets a file's references name, found by where each is in the file, with the type each was expected to be. It
    // holds no database: a format reads ids from it and nothing else of the asset system. The JSON must not change
    // between resolving and reading, as that is what the addresses it is keyed by belong to.
    class ResolvedRefs
    {
    public:
        void Add(const nlohmann::ordered_json& ref, AssetID id, AssetType expected) { m_refs[&ref] = { id, expected }; }

        // Invalid for a node the walk didn't visit
        [[nodiscard]] AssetID At(const nlohmann::ordered_json& ref) const
        {
            const auto found = m_refs.find(&ref);
            return found != m_refs.end() ? found->second.Id : AssetID{};
        }

        // Invalid too for one that was expected to be another type than T
        template <typename T>
        [[nodiscard]] TypedAssetID<T> At(const nlohmann::ordered_json& ref) const
        {
            const auto found = m_refs.find(&ref);
            return found != m_refs.end() && found->second.Type.Is<T>() ? TypedAssetID<T>(found->second.Id) : TypedAssetID<T>();
        }
    private:
        struct Entry
        {
            AssetID Id;
            AssetType Type;
        };

        std::unordered_map<const nlohmann::ordered_json*, Entry> m_refs;
    };

    // How the JSON asset formats point to other assets: { "guid": ..., "path": ... }, or only a path when written by hand.
    // Reading, updating after a move and filling guids are the same for every format, over its ReferenceWalk.
    namespace asset_references
    {
        // The id goes first, and the path is what's left if the id went away. One whose asset isn't there keeps its id
        // (made up from the path if it had none), and AssetDatabase remembers how it was written and as what type, for
        // Write. One to an asset of another type is dropped, with a warning.
        [[nodiscard]] AssetID Read(const AssetDatabase& assets, const nlohmann::ordered_json& ref, AssetType expected, std::string_view context);

        template <typename T>
        [[nodiscard]] TypedAssetID<T> Read(const AssetDatabase& assets, const nlohmann::ordered_json& ref, std::string_view context)
        {
            return assets.As<T>(Read(assets, ref, AssetType::Of<T>(), context));
        }

        [[nodiscard]] nlohmann::ordered_json Write(const AssetDatabase& assets, AssetID id);

        // What a format's ToJson writes for a reference, the id alone, for Expand to give the rest. Null for no asset.
        [[nodiscard]] nlohmann::ordered_json Bare(AssetID id);

        // Writes the references ToJson left bare as Write has them, with the asset's path too, so they survive either
        // changing. The walk is the format's, so only the places it names are expanded.
        void Expand(const ReferenceWalk& walk, nlohmann::ordered_json& file, const AssetDatabase& assets);

        // Reads every reference of the file, walking it once. A texture's warnings name its slot after the name.
        [[nodiscard]] ResolvedRefs Resolve(const ReferenceWalk& walk, nlohmann::ordered_json& file, const AssetDatabase& assets, std::string_view name);

        // The text with the references to assets that moved (old path to id) pointed at where they are now, and the rest
        // of it as it is. Nothing if the text isn't an object, or no reference moved.
        [[nodiscard]] std::optional<std::string> UpdateMoved(const ReferenceWalk& walk, std::string_view text, const std::unordered_map<std::string, AssetID>& moved, const AssetDatabase& assets);

        // The text with the ids the file needs to stay the same across loads (like a scene's entity ids), and the guid
        // written into each reference that finds its asset by path alone, or by a guid that is unreadable or stale.
        // Nothing if the text isn't an object, or it lacked none. The name is what warnings report.
        [[nodiscard]] std::optional<std::string> FillMissing(const ReferenceWalk& walk, std::string_view text, const AssetDatabase& assets, std::string_view name);
    }
}
