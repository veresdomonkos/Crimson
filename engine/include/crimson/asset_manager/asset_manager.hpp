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
#include <type_traits>

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/asset_manager/asset_importer.hpp"
#include "crimson/asset_manager/asset_store.hpp"
#include "crimson/asset_manager/import_cache.hpp"
#include "crimson/asset_manager/material_data.hpp"
#include "crimson/asset_manager/scene_data.hpp"
#include "crimson/core/log.hpp"
#include "crimson/scene/component_registry.hpp"

namespace crimson
{
    // Loads the assets of an AssetDatabase on first use, and changes them: it runs what spans the database, the loaded
    // assets and the files that reference them. Destroying it frees what it loaded. What exists, and where, is the
    // database's (Database()), which every lookup goes to.
    //
    // A load that can't give the asset returns null, logs once and isn't tried again. An invalid id does the same without
    // logging, so a component's empty asset slot needs no check.
    //
    // What changes or removes GPU resources has to run between frames: Refresh, Delete, Apply, Reimport, ReloadChanged
    // and slot_materials::Create, which reimports.
    // Handles and pointers that were kept elsewhere stop working when these remove what they refer to.
    class AssetManager
    {
    public:
        // What importing the project's files makes is kept in cacheFolder, or only in memory if it is empty, with the
        // dependencies on files under root relative to it. The engine's own assets have their own, ImportCache::Engine().
        AssetManager(GpuResourceManager& gpuResources, std::filesystem::path root, std::filesystem::path cacheFolder = {});
        ~AssetManager();

        AssetManager(const AssetManager&) = delete;
        AssetManager& operator=(const AssetManager&) = delete;

        // Makes the assets of a type known, made by the importer, with a store for a type that loads. A type is registered after
        // the types it uses, so Types() lists each after what it uses, and unloading goes the other way round. It is refused,
        // with an error in the log, when it is registered already, uses a type that isn't yet, its importer is for another
        // type or one of its extensions has an importer. The files of a type registered after the manager was made are found
        // by the next Refresh.
        template <CompleteAssetType T, ImporterFor<T> Importer>
        bool RegisterType();

        // The registered types, in the order they were registered
        [[nodiscard]] std::vector<AssetType> Types() const;

        // What exists and where, which nothing here changes: that goes through the manager, which also updates the references
        // to an asset and what is loaded.
        [[nodiscard]] const AssetDatabase& Database() const { return m_database; }

        [[nodiscard]] bool IsLoaded(AssetID id) const;

        // Changes when assets are added, removed, renamed or loaded again (Refresh, Create, Rename, Delete, Reimport,
        // ReloadChanged). First loads and Apply leave it. For whatever keeps something worked out from the assets.
        [[nodiscard]] uint64_t Version() const { return m_database.Version() + m_reloads; }

        // What it loaded as, loading it first if it isn't yet. Null if it can't be had: invalid, missing, of another type,
        // or failed to load. Valid until assets change between frames, so keep the id, not this.
        template <LoadableAsset T>
        [[nodiscard]] const LoadedAsset<T>* Get(TypedAssetID<T> id);

        // A shortcut for code that knows its asset's path, which warns if nothing of that type is there
        template <LoadableAsset T>
        [[nodiscard]] const LoadedAsset<T>* Get(std::string_view path) { return Get(FindOrWarn<T>(path)); }

        // The kinds of components the project's scenes can have, the engine's own and any registered since
        [[nodiscard]] ComponentRegistry& Components() { return m_components; }
        [[nodiscard]] const ComponentRegistry& Components() const { return m_components; }

        // What a loaded shader's materials can set
        [[nodiscard]] const ShaderInterface& GetShaderInterface(ShaderHandle shader) const { return m_gpuResources.GetShaderInterface(shader); }

        // Looks at the folder again: new files appear, files moved along with their meta keep their id,
        // and the assets whose files are gone are removed. Returns the ids of those.
        std::vector<AssetID> Refresh();

        bool Rename(AssetID id, std::string_view newPath);
        bool Delete(AssetID id);

        // The bytes of a project or engine asset's file. Logs when it fails.
        // A file that lacks ids its type keeps across loads gets them written in first. It is const as that changes
        // no manager state, only the asset's own file.
        [[nodiscard]] std::optional<std::string> ReadSource(AssetID id) const;

        // What an asset's file says, for a type whose files hold data (see its struct). Nothing if it can't be read or parsed.
        template <typename T>
        [[nodiscard]] std::optional<AssetData<T>> Read(TypedAssetID<T> id) const
        {
            const AssetInfo* info = m_database.GetInfo(id);
            if (!info || !info->Type.Is<T>())
                return std::nullopt;

            const std::optional<std::string> text = ReadSource(id);
            return text ? T::Parse(*text, *this, info->Path) : std::nullopt;
        }

        // Writes the data to the asset's file. Engine assets can't be saved.
        template <typename T>
        bool Save(TypedAssetID<T> id, const AssetData<T>& data)
        {
            return m_database.WriteFile(id, T::Write(data, *this));
        }

        // Makes a file at the path, a new one of the type or one with the data, and the asset for it. These report failures
        // in the log. Engine assets can't be changed, and project assets can't go under "engine/".
        template <typename T>
        TypedAssetID<T> Create(std::string_view path) { return m_database.As<T>(CreateFile(path, AssetType::Of<T>(), std::nullopt)); }

        template <typename T>
        TypedAssetID<T> Create(std::string_view path, const AssetData<T>& data) { return m_database.As<T>(CreateFile(path, AssetType::Of<T>(), T::Write(data, *this))); }

        // What the asset is using right now, which edits may have made different from its file
        template <typename T>
        [[nodiscard]] const AssetData<T>* GetData(TypedAssetID<T> id);

        // Shows the data on the asset, leaving its file alone
        template <typename T>
        AssetUpdate Apply(TypedAssetID<T> id, const AssetData<T>& data);

        // Stores the settings in the asset's meta file, and if it is loaded, loads it again for what uses it.
        bool Reimport(AssetID id, nlohmann::json settings);

        // Loads the project's assets again whose file or included files changed since they were loaded, if their type
        // does that, and updates what uses them. One that no longer loads keeps the old version. Returns the ids of
        // what was loaded or made again.
        std::vector<AssetID> ReloadChanged();
    private:
        // What a registered type is made of
        struct TypeRecord
        {
            AssetType Type;
            std::unique_ptr<AssetImporterBase> Importer;
            std::unique_ptr<AssetStoreBase> Store; // null for a type that doesn't load
        };

        void RemoveAssets(std::span<const AssetID> ids);
        void UpdateReferencesTo(const std::unordered_map<std::string, AssetID>& moved); // old path to id

        // The contents are a new file of the type if none are given
        AssetID CreateFile(std::string_view path, AssetType type, std::optional<std::string> contents);

        // Loads it again and updates what uses it. Returns it and what was replaced, or nothing if it didn't load.
        std::vector<AssetID> Reload(AssetID id);

        // What uses the asset, which was loaded again or removed, gets updated. The ids of those that got a new handle go in replaced.
        void UpdateUsersOf(AssetID used, bool removed, std::vector<AssetID>* replaced);

        template <typename T>
        AssetStore<T>& Store();

        // Null for a type that is not registered, and for one that doesn't load
        [[nodiscard]] AssetStoreBase* StoreOf(AssetType type) const;
        [[nodiscard]] const TypeRecord* RecordOf(AssetType type) const;

        // Where an asset of a type keeps what it loaded. Null if there is no such asset of that type.
        template <typename T>
        typename AssetStore<T>::Slot* SlotFor(AssetID id);

        // Writes what the importer says the file lacks (entity ids, guids of references) into it. False only when it lacked
        // some and the write failed. Engine files are never written.
        bool WriteMissingIds(const AssetSource& source) const;

        // The engine's own assets have a cache of their own, as every project uses them
        [[nodiscard]] ImportCache& CacheFor(const AssetInfo& info) { return info.ReadOnly ? ImportCache::Engine() : m_cache; }

        template <typename T>
        TypedAssetID<T> FindOrWarn(std::string_view path) const
        {
            const AssetID id = m_database.FindId(path);
            if (!id)
            {
                LOG_WARN("[Assets] No asset at '{}'", path);
                return {};
            }

            const TypedAssetID<T> typed = m_database.As<T>(id);
            if (!typed)
                LOG_WARN("[Assets] '{}' isn't a {}", path, AssetType::Of<T>().Name());
            return typed;
        }

        GpuResourceManager& m_gpuResources;
        AssetDatabase m_database;
        ComponentRegistry m_components{ m_database };
        ImportCache m_cache;

        std::vector<TypeRecord> m_types; // in the order they were registered, each after the types it uses
        uint64_t m_reloads = 0; // how many times assets were loaded again, for Version
    };

    template <typename T>
    AssetStore<T>& AssetManager::Store()
    {
        // Made when the type was registered
        return static_cast<AssetStore<T>&>(*StoreOf(AssetType::Of<T>()));
    }

    template <typename T>
    typename AssetStore<T>::Slot* AssetManager::SlotFor(AssetID id)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        if (!info || !info->Type.Is<T>())
            return nullptr;

        return &Store<T>().GetOrCreate(id, static_cast<AssetImporter<T>&>(*RecordOf(info->Type)->Importer));
    }

    template <LoadableAsset T>
    const LoadedAsset<T>* AssetManager::Get(TypedAssetID<T> id)
    {
        // Without a hash of anything but the id, nor any file access, as drawing looks up every frame. A removed one is
        // gone, even while it is still loaded for what used it to move off it.
        const AssetInfo* info = m_database.GetInfo(id);
        if (!info)
            return nullptr;

        const AssetStoreBase* base = StoreOf(AssetType::Of<T>());
        if (!base)
            return nullptr;

        if (const auto* found = static_cast<const AssetStore<T>&>(*base).Find(id); found && found->Loaded)
            return &*found->Loaded;

        auto* slot = SlotFor<T>(id);

        if (slot && !slot->Tried())
        {
            ImportContext ctx{ m_gpuResources, *this, CacheFor(*info) };
            const AssetSource source = *m_database.Source(id);

            // Materials and instanced scenes load here, not through ReadSource. A failed write was logged, and the file still loads.
            WriteMissingIds(source);

            slot->Loaded = slot->Import(source, ctx);
            slot->Failed = !slot->Loaded;

            if (slot->Failed)
                LOG_ERROR("[Assets] Failed to load {}", info->Path);
        }

        return slot && slot->Loaded ? &*slot->Loaded : nullptr;
    }

    template <typename T>
    const AssetData<T>* AssetManager::GetData(TypedAssetID<T> id)
    {
        auto* slot = SlotFor<T>(id);
        if (!slot)
            return nullptr;

        if (!slot->Data)
            slot->Data = Read(id);

        return slot->Data ? &*slot->Data : nullptr;
    }

    template <typename T>
    AssetUpdate AssetManager::Apply(TypedAssetID<T> id, const AssetData<T>& data)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        if (!info || info->ReadOnly)
            return AssetUpdate::Failed;

        (void)Get(id);
        const AssetData<T>* current = GetData(id);

        auto& slot = *SlotFor<T>(id);
        ImportContext ctx{ m_gpuResources, *this, CacheFor(*info) };

        if (slot.Loaded && current && slot.Importer->Update(*slot.Loaded, *current, data, ctx))
        {
            slot.Data = data;
            slot.Uses = std::move(ctx.Uses);
            return AssetUpdate::Updated;
        }

        ctx.Uses.clear();

        std::optional<LoadedAsset<T>> replacement = slot.Importer->Create(data, *m_database.Source(id), ctx);
        if (!replacement)
            return AssetUpdate::Failed;

        slot.Unload(m_gpuResources);
        slot.Loaded = std::move(replacement);
        slot.Failed = false;
        slot.Data = data;
        slot.Uses = std::move(ctx.Uses);
        return AssetUpdate::Replaced;
    }

    template <CompleteAssetType T, ImporterFor<T> Importer>
    bool AssetManager::RegisterType()
    {
        const AssetType type = AssetType::Of<T>();

        if (!type)
        {
            LOG_ERROR("[Assets] Can't register a type with no name");
            return false;
        }

        if (RecordOf(type))
        {
            LOG_ERROR("[Assets] {} is registered already", type.Name());
            return false;
        }

        for (const AssetType used : T::Uses)
        {
            if (!RecordOf(used))
            {
                LOG_ERROR("[Assets] Can't register {}: the {} it uses isn't registered yet", type.Name(), used.Name());
                return false;
            }
        }

        auto importer = std::make_unique<Importer>();

        if (importer->Type() != type)
        {
            LOG_ERROR("[Assets] Can't register {}: its importer is for {}", type.Name(), importer->Type().Name());
            return false;
        }

        if (!m_database.AddFileType(type, importer->Extensions(), importer->DefaultSettings()))
            return false;

        TypeRecord record{ .Type = type, .Importer = std::move(importer) };

        if constexpr (LoadableAsset<T>)
            record.Store = std::make_unique<AssetStore<T>>();

        m_types.push_back(std::move(record));
        return true;
    }

    // Registers the engine's own types of asset, each after the types it uses. This is the one place that names them all,
    // as RegisterNativeComponents is for components.
    void RegisterBuiltinAssetTypes(AssetManager& assets);
}
