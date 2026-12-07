#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/asset_manager/asset_formats.hpp"
#include "crimson/asset_manager/asset_importer.hpp"
#include "crimson/asset_manager/asset_loader.hpp"
#include "crimson/asset_manager/import_cache.hpp"
#include "crimson/asset_manager/material_data.hpp"
#include "crimson/asset_manager/scene_data.hpp"
#include "crimson/core/log.hpp"
#include "crimson/scene/component_registry.hpp"

namespace crimson
{
    // Owns the pieces of the asset system in dependency order, and runs what spans them: registering a type, and
    // refreshing, creating, renaming, deleting, saving and reimporting assets, which change the database, the files that
    // reference them and what is loaded. It has no lookup or load of its own: what exists, and where, is the database's
    // (Database()), and loading is the loader's (Loader()). Destroying it frees what was loaded.
    //
    // What changes or removes GPU resources has to run between frames: Refresh, Delete, Reimport, and the loader's Apply
    // and ReloadChanged. Handles and pointers that were kept elsewhere stop working when these remove what they refer to.
    class AssetManager
    {
    public:
        // What importing the project's files makes is kept in cacheFolder, or only in memory if it is empty, with the
        // dependencies on files under root relative to it. The engine's own assets have their own, ImportCache::Engine().
        AssetManager(GpuResourceManager& gpuResources, std::filesystem::path root, std::filesystem::path cacheFolder = {});

        AssetManager(const AssetManager&) = delete;
        AssetManager& operator=(const AssetManager&) = delete;

        // Makes the assets of a type known, as its format says its files are. A type that loads is registered with its
        // importer, which the loader makes a store for, and one that doesn't (a scene, which is read as data) with the
        // format alone. The format is given by value and owned: a FileFormat description for a type with no data, or a
        // format class, which for a type with data has to be one of that data (FormatFor). The importer has to be the
        // kind the type needs (ImporterFor). A type is registered after the types it uses, so Types() lists each after what
        // it uses, and unloading goes the other way round. It is refused, with an error in the log, when it is registered
        // already, uses a type that isn't yet or one of its extensions has a format. The files of a type registered after
        // the manager was made are found by the next Refresh.
        template <CompleteAssetType T, ImporterFor<T> Importer, FormatFor<T> Format>
            requires LoadableAsset<T>
        bool RegisterType(Format format);

        template <CompleteAssetType T, FormatFor<T> Format>
            requires (!LoadableAsset<T>)
        bool RegisterType(Format format);

        // The registered types, in the order they were registered
        [[nodiscard]] std::vector<AssetType> Types() const { return m_types; }

        // What the files of each registered type are, such as their extensions and where their references are. Their data
        // is the loader's Parse and Write, not the format.
        [[nodiscard]] const AssetFormats& Formats() const { return m_formats; }

        // What exists and where, which nothing here changes: that goes through the manager, which also updates the references
        // to an asset and what is loaded.
        [[nodiscard]] const AssetDatabase& Database() const { return m_database; }

        // What loads the assets, keeps what is loaded and reads their data
        [[nodiscard]] AssetLoader& Loader() { return m_loader; }
        [[nodiscard]] const AssetLoader& Loader() const { return m_loader; }

        // The kinds of components the project's scenes can have, the engine's own and any registered since
        [[nodiscard]] ComponentRegistry& Components() { return m_components; }
        [[nodiscard]] const ComponentRegistry& Components() const { return m_components; }

        // Looks at the folder again: new files appear and get their companions, files moved along with their meta keep their id,
        // and the assets whose files are gone are removed. Returns the ids of those.
        std::vector<AssetID> Refresh();

        bool Rename(AssetID id, std::string_view newPath);
        bool Delete(AssetID id);

        // Writes the data to the asset's file. Engine assets can't be saved.
        template <HasAssetData T>
        bool Save(TypedAssetID<T> id, const AssetData<T>& data)
        {
            return m_database.WriteFile(id, m_loader.Write<T>(data));
        }

        // Makes a file at the path, a new one of the type or one with the data, and the asset for it. These report failures
        // in the log. Engine assets can't be changed, and project assets can't go under "engine/".
        template <typename T>
        TypedAssetID<T> Create(std::string_view path) { return m_database.As<T>(CreateFile(path, AssetType::Of<T>(), std::nullopt)); }

        template <HasAssetData T>
        TypedAssetID<T> Create(std::string_view path, const AssetData<T>& data) { return m_database.As<T>(CreateFile(path, AssetType::Of<T>(), m_loader.Write<T>(data))); }

        // Stores the settings in the asset's meta file, and if it is loaded, loads it again for what uses it. Makes the
        // companions its importer names that it hasn't made before. Fails for engine assets and for data assets such as
        // materials, which are their own source.
        bool Reimport(AssetID id, nlohmann::json settings);
    private:
        // What both RegisterType do, in one place that isn't a template
        bool AddType(AssetType type, std::span<const AssetType> uses, std::unique_ptr<AssetFormat> format);

        void RemoveAssets(std::span<const AssetID> ids);

        // Makes the files each source's importer names that it hasn't made before, and links ones that are there already.
        // Reimports textures, so it has to run between frames.
        void MakeCompanions(std::span<const AssetID> sources);
        void ApplySettingsPatches(std::span<const SettingsPatch> patches);
        void UpdateReferencesTo(const std::unordered_map<std::string, AssetID>& moved); // old path to id

        // The contents are a new file of the type if none are given
        AssetID CreateFile(std::string_view path, AssetType type, std::optional<std::string> contents);

        // What a new file of the type holds, with the guids of its references. Nothing if the type can't be created.
        [[nodiscard]] std::optional<std::string> NewFileContents(std::string_view path, AssetType type) const;

        // In the order they are declared, as each is made from the ones before it
        AssetDatabase m_database;
        ComponentRegistry m_components{ m_database };
        AssetFormats m_formats;
        AssetLoader m_loader;

        std::vector<AssetType> m_types; // in the order they were registered, each after the types it uses
    };

    template <CompleteAssetType T, ImporterFor<T> Importer, FormatFor<T> Format>
        requires LoadableAsset<T>
    bool AssetManager::RegisterType(Format format)
    {
        if (!AddType(AssetType::Of<T>(), T::Uses, MakeAssetFormat(std::move(format))))
            return false;

        m_loader.AddType<T, Importer>();
        return true;
    }

    template <CompleteAssetType T, FormatFor<T> Format>
        requires (!LoadableAsset<T>)
    bool AssetManager::RegisterType(Format format)
    {
        return AddType(AssetType::Of<T>(), T::Uses, MakeAssetFormat(std::move(format)));
    }

    // Registers the engine's own types of asset, each after the types it uses. This is the one place that names them all,
    // as RegisterNativeComponents is for components.
    void RegisterBuiltinAssetTypes(AssetManager& assets);
}
