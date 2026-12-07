#pragma once
#include <concepts>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>
#include "crimson/asset_manager/asset_types.hpp"
#include "crimson/renderer/resource_manager.hpp"

namespace crimson
{
    class AssetDatabase;
    class AssetLoader;
    class ImportCache;

    // What loading a type of asset gives, as the type's struct names it
    template <typename T>
    using LoadedAsset = typename T::Loaded;

    enum class AssetUpdate
    {
        Failed,
        Updated,  // the asset's handle is the same
        Replaced  // the asset was made again, with a new handle, which lookups give from now on
    };

    struct ImportContext
    {
        GpuResourceManager&  Gpu;
        ImportCache&         Cache; // where this import's results are kept, chosen by where its source comes from
        const AssetDatabase& Database;
        const AssetLoader&   Loader; // for finding what is loaded already: an import never loads anything
        std::vector<std::filesystem::path> Dependencies{}; // other files the asset was made from, for reloading it when they change
    };

    // A change to what an asset is imported with, merged into the settings it has (a JSON merge patch)
    struct SettingsPatch
    {
        AssetID Asset;
        nlohmann::json Settings;
    };

    struct CompanionContents
    {
        std::string Text; // what the file holds
        std::vector<SettingsPatch> UsedSettings; // what the assets it uses need to be imported with for it, as a normal map needs sRGB off
    };

    // A file an import can make besides the asset, such as a material for each one an .mtl names. Its settings apply only
    // if it is made, as they are what that file needs.
    struct CompanionFile
    {
        std::string Name; // what the source calls it, which tells it from the others and is recorded with the asset
        AssetType Type;
        std::string Path; // where it goes, relative to the asset folder
        std::function<CompanionContents()> Make;
    };

    // What loads the files of a type of asset. What its files hold, and what a new one starts as, is the type's format.
    class AssetImporterBase
    {
    public:
        virtual ~AssetImporterBase() = default;

        [[nodiscard]] virtual AssetType Type() const = 0;

        // The files an import of the source can make besides the asset. It runs outside any load, so it may load, such as
        // a material's shader to leave out what is its default. Make is only called for a file that will be written.
        [[nodiscard]] virtual std::vector<CompanionFile> Companions(const AssetSource&, AssetLoader&) const { return {}; }

        // Whether a change to the file on disk should load the asset again
        [[nodiscard]] virtual bool ReloadsWhenChanged() const { return false; }

        // Frees what the importer made to share between its assets, once they are all unloaded
        virtual void ReleaseShared(GpuResourceManager&) {}
    };

    // One that loads the files of a type that holds no data itself. Errors go to the log and give nothing.
    template <typename T>
    class AssetImporter : public AssetImporterBase
    {
    public:
        [[nodiscard]] AssetType Type() const final { return AssetType::Of<T>(); }

        virtual std::optional<LoadedAsset<T>> Load(const AssetSource& source, ImportContext& ctx) = 0;
        virtual void Unload(LoadedAsset<T>& asset, GpuResourceManager& gpu) = 0;
    };

    // One that makes the assets of a type from its data, which the loader read through the format and kept. It never
    // loads or parses: the assets Uses names are loaded before Create, and an importer only finds them (ctx.Loader).
    // Errors go to the log and give nothing.
    template <typename T>
    class DataImporter : public AssetImporterBase
    {
    public:
        [[nodiscard]] AssetType Type() const final { return AssetType::Of<T>(); }

        // The assets the data is made from, for the loader to load first and to update this one when they change
        [[nodiscard]] virtual std::vector<AssetID> Uses(const AssetData<T>& data) const = 0;

        virtual std::optional<LoadedAsset<T>> Create(const AssetData<T>& data, const AssetSource& source, ImportContext& ctx) = 0;

        // Shows other data on the loaded asset without making it again. False means it has to be made again.
        virtual bool Update(LoadedAsset<T>&, const AssetData<T>& /*from*/, const AssetData<T>& /*to*/, ImportContext&) { return false; }

        // Points the asset, made from the data, at one it uses that was loaded again or removed. False means it has to be
        // made again.
        virtual bool UpdateUse(LoadedAsset<T>&, const AssetData<T>& /*data*/, AssetID /*used*/, ImportContext&) { return false; }

        virtual void Unload(LoadedAsset<T>& asset, GpuResourceManager& gpu) = 0;
    };

    // Whether a type of asset loads as something. Scenes don't: they are read as data instead.
    template <typename T>
    concept LoadableAsset = requires { typename T::Loaded; };

    // What the struct of an asset type has to say for AssetManager::RegisterType to take it: what it is called,
    // what its file holds, and the types it is made from. How its files are parsed and written is its format's.
    template <typename T>
    concept CompleteAssetType =
        requires
        {
            typename T::Data;
            { T::Uses } -> std::convertible_to<std::span<const AssetType>>;
        }
        && std::same_as<decltype(T::Name), const std::string_view>; // a constant, as it is the type's identity

    // Whether an importer can make the assets of a type: it is made without arguments, and is the kind of importer the type
    // needs, one that makes it from data if its files hold any, and one that loads its files if not
    template <typename Importer, typename T>
    concept ImporterFor = std::default_initializable<Importer>
        && ((HasAssetData<T> && std::derived_from<Importer, DataImporter<T>>) || (!HasAssetData<T> && std::derived_from<Importer, AssetImporter<T>>));
}
