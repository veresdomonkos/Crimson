#pragma once
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <crimson/assets/asset_manager.hpp>

namespace crimson::editor
{
    // The last part of an asset's path
    [[nodiscard]] std::string AssetFileName(const std::string& path);

    // What an asset is called where it is shown: its file's name, and for a sub-asset its own name, as "Stone"
    [[nodiscard]] std::string AssetDisplayName(const AssetInfo& info);

    // What a field and its picker call it: without the extension, as its tooltip has the whole of it
    [[nodiscard]] std::string AssetReferenceName(const AssetInfo& info);

    // The path of the file the asset is in: a sub-asset's source, and any other asset's own path
    [[nodiscard]] std::string AssetSourcePath(const AssetInfo& info);

    // The file name of the source a sub-asset is part of, for what is shown beside its name, and empty for any other asset
    [[nodiscard]] std::string AssetSourceName(const AssetInfo& info);

    // What hovering an asset shows, the same in every panel: a file's path, and a sub-asset's name with its source's path
    // after it, as "Paint (models/car.glb)"
    [[nodiscard]] std::string AssetTooltip(const AssetInfo& info);

    // What the Assets panel's grid shows and offers, worked out from the assets without drawing anything
    namespace asset_tiles
    {
        enum class TileKind
        {
            File, // a file of the folder
            Sub   // a sub-asset of an unfolded source
        };

        struct Tile
        {
            AssetID Id;
            const TypeInfo* Type = nullptr;
            std::string Name;
            std::string Path;
            TileKind Kind = TileKind::File;
            bool Foldable = false; // a source with sub-assets to show, which shows its arrow
            bool ReadOnly = false;
            AssetID Source; // of a sub-asset
        };

        // The files the grid can list, sorted by path, and the sub-assets of each source, in the order its import made them
        struct Index
        {
            std::vector<Tile> Files;
            std::unordered_map<AssetID, std::vector<Tile>> SubAssets;
        };

        // The engine's assets are in it only when they are shown, and the renderer's own never
        [[nodiscard]] Index Build(const AssetDatabase& assets, bool showEngine);

        // The tiles of the folder, each unfolded source followed by its sub-assets. While searching
        // (matches is set) they are of every folder: the files whose path matches, and the ones with sub-assets whose name
        // does, each followed by those.
        [[nodiscard]] std::vector<Tile> InGrid(const Index& index, std::string_view folder, const std::function<bool(std::string_view)>& matches, const std::unordered_set<AssetID>& unfolded);

        // The extension a new file of the type has, which is its first one: its own for a data asset, or its importer's
        [[nodiscard]] std::string NewFileExtension(const TypeRegistry& types, const TypeInfo* type);

        // The path of a new file in the folder, named name, and then numbered (name_2, name_3) while a file is at that path in
        // the project or it is taken. The extension has its dot.
        [[nodiscard]] std::string FreePath(const AssetDatabase& assets, std::string_view folder, std::string_view name, std::string_view extension, const std::unordered_set<std::string>& taken = {});

        // Where an extracted sub-asset goes: next to its source, named name, with the extension its type has
        [[nodiscard]] std::string ExtractPath(const AssetDatabase& assets, const TypeRegistry& types, AssetID subAsset, std::string_view name);

        // Where each of the sub-assets goes when they are extracted together: as ExtractPath says with its own name, and then
        // numbered (name_2, name_3) while a file is at that path in the project or an earlier one of these takes it. Those
        // that aren't known are left out.
        [[nodiscard]] std::vector<SubAssetExtraction> ExtractPaths(const AssetDatabase& assets, const TypeRegistry& types, std::span<const AssetID> subAssets);

        // One entry of the menu that makes new assets
        struct NewEntry
        {
            const TypeInfo* Type = nullptr;
            std::string Label; // "New " and the type's name
        };

        // The types that can be made new, in the order they were registered
        [[nodiscard]] std::vector<NewEntry> NewMenu(const AssetManager& assets);
    }
}
