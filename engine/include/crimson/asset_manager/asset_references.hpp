#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include <nlohmann/json.hpp>

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/asset_manager/asset_format.hpp"

namespace crimson
{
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

        // What the text says as data, with its references resolved against the assets first. Missing references leave
        // their fields empty, and only a file that can't be read gives nothing. The name is what errors report.
        template <typename Data>
        [[nodiscard]] std::optional<Data> ParseData(const DataFormat<Data>& format, std::string_view text, const AssetDatabase& assets, std::string_view name)
        {
            std::optional<nlohmann::ordered_json> file = ReadJsonObject(text, name);
            if (!file)
                return std::nullopt;

            const ResolvedRefs refs = Resolve(format, *file, assets, name);
            return format.FromJson(*file, refs, name);
        }

        // The text of the data, its references written with both id and path, so they survive either changing
        template <typename Data>
        [[nodiscard]] std::string WriteData(const DataFormat<Data>& format, const Data& data, const AssetDatabase& assets)
        {
            nlohmann::ordered_json file = format.ToJson(data);
            Expand(format, file, assets);
            return format.Dump(file);
        }
    }
}
