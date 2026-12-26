#include "crimson/editor/panels/asset_tiles.hpp"

#include <filesystem>
#include <system_error>

#include "crimson/editor/panels/asset_browser_panel.hpp"

namespace fs = std::filesystem;

namespace crimson::editor
{
    // The folder of a path, empty at the top
    static std::string ParentOf(std::string_view path)
    {
        const size_t slash = path.find_last_of('/');
        return slash == std::string_view::npos ? std::string{} : std::string(path.substr(0, slash));
    }

    std::string AssetFileName(const std::string& path)
    {
        const size_t slash = path.find_last_of('/');
        return slash == std::string::npos ? path : path.substr(slash + 1);
    }

    std::string AssetSourcePath(const AssetInfo& info)
    {
        // The path of a sub-asset is its source's, then '#' and its name, and either may hold a '#' of its own
        if (!info.IsSubAsset() || info.Path.size() <= info.SubName.size())
            return info.Path;

        return info.Path.substr(0, info.Path.size() - info.SubName.size() - 1);
    }

    std::string AssetSourceName(const AssetInfo& info)
    {
        return info.IsSubAsset() ? AssetFileName(AssetSourcePath(info)) : std::string{};
    }

    std::string AssetTooltip(const AssetInfo& info)
    {
        return info.IsSubAsset() ? info.SubName + " (" + AssetSourcePath(info) + ")" : info.Path;
    }

    std::string AssetDisplayName(const AssetInfo& info)
    {
        return info.IsSubAsset() ? info.SubName : AssetFileName(info.Path);
    }

    std::string AssetReferenceName(const AssetInfo& info)
    {
        const std::string name = AssetDisplayName(info);
        const size_t dot = name.rfind('.');

        // A file that is only an extension keeps it, and a sub-asset's name is as its source has it
        return info.IsSubAsset() || dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
    }

    namespace asset_tiles
    {
        Index Build(const AssetDatabase& assets)
        {
            Index index;

            for (const AssetInfo* info : assets.ListAll())
            {
                // What an import made is part of its source, and listed after it
                if (!ListsAsset(*info) || info->IsSubAsset())
                    continue;

                std::vector<Tile> subs;
                for (const AssetInfo* sub : assets.SubAssetsOf(info->Id))
                    subs.push_back({ .Id = sub->Id, .Type = sub->Type, .Name = sub->SubName, .Path = sub->Path, .Kind = TileKind::Sub, .ReadOnly = sub->ReadOnly, .Source = info->Id });

                index.Files.push_back({ .Id = info->Id, .Type = info->Type, .Name = AssetFileName(info->Path), .Path = info->Path,
                                        .Foldable = !subs.empty(), .ReadOnly = info->ReadOnly });

                if (!subs.empty())
                    index.SubAssets.emplace(info->Id, std::move(subs));
            }

            return index;
        }

        std::vector<Tile> InGrid(const Index& index, std::string_view folder, const std::function<bool(std::string_view)>& matches, const std::unordered_set<AssetID>& unfolded)
        {
            std::vector<Tile> tiles;

            for (const Tile& file : index.Files)
            {
                const auto found = index.SubAssets.find(file.Id);
                const std::vector<Tile> none;
                const std::vector<Tile>& subs = found != index.SubAssets.end() ? found->second : none;

                if (matches)
                {
                    if (IsEngineFolder(file.Path) != IsEngineFolder(folder))
                        continue;

                    std::vector<const Tile*> matching;
                    for (const Tile& sub : subs)
                    {
                        if (matches(sub.Name))
                            matching.push_back(&sub);
                    }

                    if (!matches(file.Path) && matching.empty())
                        continue;

                    tiles.push_back(file);
                    for (const Tile* sub : matching)
                        tiles.push_back(*sub);

                    continue;
                }

                if (ParentOf(file.Path) != folder)
                    continue;

                tiles.push_back(file);

                if (!file.Foldable || !unfolded.contains(file.Id))
                    continue;

                tiles.insert(tiles.end(), subs.begin(), subs.end());
            }

            return tiles;
        }

        std::string NewFileExtension(const TypeRegistry& types, const TypeInfo* type)
        {
            const TypeInfo* listed = types.Listed(type);
            if (!listed)
                return {};

            if (const AssetTypeInfo* asset = AssetOf(*listed); asset && asset->IsData())
                return asset->Extension;

            for (const TypeInfo& importerType : Importers(types))
            {
                const ImporterInfo& importer = *ImporterOf(importerType);

                if (importer.Main == type && !importer.Extensions.empty())
                    return importer.Extensions.front();
            }

            return {};
        }

        static std::string PathIn(std::string_view folder, const std::string& file)
        {
            return folder.empty() ? file : std::string(folder) + "/" + file;
        }

        // The folder of the source a sub-asset is part of
        static std::string SourceFolder(const AssetDatabase& assets, const AssetInfo& sub)
        {
            const AssetInfo* source = assets.GetInfo(sub.Source);
            return source ? ParentOf(source->Path) : std::string();
        }

        std::string FreePath(const AssetDatabase& assets, std::string_view folder, std::string_view name, std::string_view extension, const std::unordered_set<std::string>& taken)
        {
            const auto isTaken = [&](const std::string& path)
            {
                std::error_code error;
                return taken.contains(path) || fs::exists(assets.GetRoot() / fs::path(path), error);
            };

            std::string path = PathIn(folder, std::string(name) + std::string(extension));
            for (int number = 2; isTaken(path); ++number)
                path = PathIn(folder, std::string(name) + "_" + std::to_string(number) + std::string(extension));

            return path;
        }

        std::string ExtractPath(const AssetDatabase& assets, const TypeRegistry& types, AssetID subAsset, std::string_view name)
        {
            const AssetInfo* info = assets.GetInfo(subAsset);

            const std::string folder = info ? SourceFolder(assets, *info) : std::string();
            return PathIn(folder, std::string(name) + (info ? NewFileExtension(types, info->Type) : std::string()));
        }

        std::vector<SubAssetExtraction> ExtractPaths(const AssetDatabase& assets, const TypeRegistry& types, std::span<const AssetID> subAssets)
        {
            std::vector<SubAssetExtraction> extractions;
            std::unordered_set<std::string> taken;

            for (const AssetID sub : subAssets)
            {
                const AssetInfo* info = assets.GetInfo(sub);
                if (!info)
                    continue;

                std::string path = FreePath(assets, SourceFolder(assets, *info), info->SubName, NewFileExtension(types, info->Type), taken);

                taken.insert(path);
                extractions.push_back({ sub, std::move(path) });
            }

            return extractions;
        }

        std::vector<NewEntry> NewMenu(const AssetManager& assets)
        {
            std::vector<NewEntry> entries;

            for (const TypeInfo* type : assets.CreatableTypes())
                entries.push_back({ type, "New " + type->Name });

            return entries;
        }
    }
}
