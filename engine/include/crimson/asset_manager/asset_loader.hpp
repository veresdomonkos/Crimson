#pragma once
#include <cassert>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/asset_manager/asset_formats.hpp"
#include "crimson/asset_manager/asset_importer.hpp"
#include "crimson/asset_manager/asset_references.hpp"
#include "crimson/asset_manager/asset_store.hpp"
#include "crimson/asset_manager/import_cache.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    class AssetManager;

    template <typename T>
    class FileStore;

    template <typename T>
    class DataStore;

    // Loads the assets of an AssetDatabase on first use, keeps what it loaded and the data in use, and loads them again
    // when their files change. It owns the importers, which only make GPU things, and the stores that hold what they
    // made. It reads data through the formats and loads what a data asset uses before making it, so an importer never loads
    // or parses. Destroying it frees what it loaded. What exists, and where, is the database's.
    //
    // A load that can't give the asset returns null, logs once and isn't tried again. An invalid id does the same without
    // logging, so a component's empty asset slot needs no check.
    //
    // What changes or removes GPU resources has to run between frames: Apply and ReloadChanged, and what the manager
    // does that reaches the loader. Handles and pointers that were kept elsewhere stop working when these remove what
    // they refer to.
    class AssetLoader
    {
    public:
        // What importing the project's files makes is kept in cacheFolder, or only in memory if it is empty, with the
        // dependencies on files under the database's root relative to it. The engine's own assets have their own,
        // ImportCache::Engine(). The database and the formats have to outlive the loader.
        AssetLoader(GpuResourceManager& gpuResources, const AssetDatabase& database, const AssetFormats& formats, std::filesystem::path cacheFolder);
        ~AssetLoader();

        AssetLoader(const AssetLoader&) = delete;
        AssetLoader& operator=(const AssetLoader&) = delete;

        // What exists and where, which every lookup goes to
        [[nodiscard]] const AssetDatabase& Database() const { return m_database; }

        [[nodiscard]] bool IsLoaded(AssetID id) const;

        // What it loaded as, loading it first if it isn't yet. Null if it can't be had: invalid, missing, of another type,
        // or failed to load. Valid until assets change between frames, so keep the id, not this.
        template <LoadableAsset T>
        [[nodiscard]] const LoadedAsset<T>* Get(TypedAssetID<T> id);

        // A shortcut for code that knows its asset's path, which warns if nothing of that type is there
        template <LoadableAsset T>
        [[nodiscard]] const LoadedAsset<T>* Get(std::string_view path) { return Get(FindOrWarn<T>(path)); }

        // What it loaded as, only if that is already so: it never loads, so it is for importers and for what only looks.
        template <LoadableAsset T>
        [[nodiscard]] const LoadedAsset<T>* Find(TypedAssetID<T> id) const;

        // What a loaded shader's materials can set
        [[nodiscard]] const ShaderInterface& GetShaderInterface(ShaderHandle shader) const { return m_gpuResources.GetShaderInterface(shader); }

        // The bytes of a project or engine asset's file. Logs when it fails.
        // A file that lacks ids its type keeps across loads gets them written in first. It is const as that changes
        // no loader state, only the asset's own file.
        [[nodiscard]] std::optional<std::string> ReadSource(AssetID id) const;

        // What an asset's file says, for a type whose files hold data (see its struct). Nothing if it can't be read or parsed.
        template <HasAssetData T>
        [[nodiscard]] std::optional<AssetData<T>> Read(TypedAssetID<T> id) const
        {
            const AssetInfo* info = m_database.GetInfo(id);
            if (!info || !info->Type.Is<T>())
                return std::nullopt;

            const std::optional<std::string> text = ReadSource(id);
            return text ? Parse<T>(*text, info->Path) : std::nullopt;
        }

        // What a text says as data, and the text of data, without a file: for text from elsewhere (a recovery copy) or that
        // goes elsewhere. The type is always given (Write<SceneAsset>(data)), as AssetData<T> doesn't deduce it. Parsing
        // gives nothing if the text can't be read, which is logged under the name, and a reference to an asset that isn't
        // there keeps its id. Writing gives each reference with both its id and its path, so they survive either changing.
        template <HasAssetData T>
        [[nodiscard]] std::optional<AssetData<T>> Parse(std::string_view text, std::string_view name) const
        {
            return asset_references::ParseData(m_formats.Of<T>(), text, m_database, name);
        }

        template <HasAssetData T>
        [[nodiscard]] std::string Write(const AssetData<T>& data) const
        {
            return asset_references::WriteData(m_formats.Of<T>(), data, m_database);
        }

        // What the asset is using right now, which edits may have made different from its file
        template <HasAssetData T>
            requires LoadableAsset<T>
        [[nodiscard]] const AssetData<T>* GetData(TypedAssetID<T> id);

        // Shows the data on the asset, leaving its file alone
        template <HasAssetData T>
            requires LoadableAsset<T>
        AssetUpdate Apply(TypedAssetID<T> id, const AssetData<T>& data);

        // Loads the project's assets again whose file or included files changed since they were loaded, if their type
        // does that, and updates what uses them. One that no longer loads keeps the old version. Returns the ids of
        // what was loaded or made again. It only looks at the assets that were loaded, or tried.
        std::vector<AssetID> ReloadChanged();
    private:
        friend class AssetManager;
        template <typename>
        friend class FileStore;
        template <typename>
        friend class DataStore;

        // What a registered type is made of
        struct TypeRecord
        {
            AssetType Type;
            std::unique_ptr<AssetStoreBase> Store; // which owns the importer
        };

        // Makes the store of the type, which owns the importer. One that loads files from an importer of that, and one
        // that makes assets from data from an importer of that.
        template <typename T>
        static std::unique_ptr<AssetStoreBase> MakeStore(std::unique_ptr<AssetImporter<T>> importer);

        template <typename T>
        static std::unique_ptr<AssetStoreBase> MakeStore(std::unique_ptr<DataImporter<T>> importer);

        template <LoadableAsset T, ImporterFor<T> Importer>
        void AddType();

        // Unloads the assets that were removed from the database, after what uses them moved off them
        void Forget(std::span<const AssetID> ids);

        // Loads it again if it is loaded, for what uses it, or lets it be tried again if it isn't. False if it was loaded
        // and didn't load again.
        bool Reimport(AssetID id);

        // Loads each of the assets the database knows, in order. Others are skipped.
        void LoadAll(std::span<const AssetID> ids);

        // Loads it again and updates what uses it. Returns it and what was replaced, or nothing if it didn't load.
        std::vector<AssetID> Reload(AssetID id);

        // What uses the asset, which was loaded again or removed, gets updated. The ids of those that got a new handle go in replaced.
        void UpdateUsersOf(AssetID used, bool removed, std::vector<AssetID>* replaced);

        [[nodiscard]] ImportContext Context(const AssetInfo& info);

        // The engine's own assets have a cache of their own, as every project uses them
        [[nodiscard]] ImportCache& CacheFor(const AssetInfo& info) { return info.ReadOnly ? ImportCache::Engine() : m_cache; }

        [[nodiscard]] GpuResourceManager& Gpu() { return m_gpuResources; }

        // Null for a type that is not registered, and for one that doesn't load
        [[nodiscard]] AssetStoreBase* StoreOf(AssetType type) const;
        [[nodiscard]] const TypeRecord* RecordOf(AssetType type) const;

        // Writes what the type's format says the file lacks (entity ids, guids of references) into it. False only when it
        // lacked some and the write failed. Engine files are never written.
        bool WriteMissingIds(const AssetSource& source) const;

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
        const AssetDatabase& m_database;
        const AssetFormats& m_formats;
        ImportCache m_cache;

        std::vector<TypeRecord> m_types; // in the order they were registered, each after the types it uses
    };

    template <LoadableAsset T>
    const LoadedAsset<T>* AssetLoader::Find(TypedAssetID<T> id) const
    {
        // Without a hash of anything but the id, nor any file access, as drawing looks up every frame. A removed one is
        // gone, even while it is still loaded for what used it to move off it.
        if (!m_database.GetInfo(id))
            return nullptr;

        const auto* store = static_cast<const AssetStore<T>*>(StoreOf(AssetType::Of<T>()));
        if (!store)
            return nullptr;

        const auto* slot = store->Find(id);
        return slot && slot->Loaded ? &*slot->Loaded : nullptr;
    }

    template <LoadableAsset T>
    const LoadedAsset<T>* AssetLoader::Get(TypedAssetID<T> id)
    {
        if (const LoadedAsset<T>* found = Find(id))
            return found;

        auto* store = static_cast<AssetStore<T>*>(StoreOf(AssetType::Of<T>()));
        if (!store || !m_database.GetInfo(id))
            return nullptr;

        store->Load(id, *this);

        const auto* slot = store->Find(id);
        return slot && slot->Loaded ? &*slot->Loaded : nullptr;
    }

    template <LoadableAsset T, ImporterFor<T> Importer>
    void AssetLoader::AddType()
    {
        m_types.push_back({ .Type = AssetType::Of<T>(), .Store = MakeStore<T>(std::make_unique<Importer>()) });
    }

    // Loads a type whose files hold no data, with the importer reading the file
    template <typename T>
    class FileStore final : public AssetStore<T>
    {
    public:
        explicit FileStore(std::unique_ptr<AssetImporter<T>> importer) : m_importer(std::move(importer)) {}

        AssetImporterBase& Importer() override { return *m_importer; }

        void Load(AssetID id, AssetLoader& loader) override
        {
            if (const Slot* found = Base::Find(id); found && found->Tried())
                return;

            const std::optional<AssetSource> source = loader.Database().Source(id);
            if (!source)
                return;

            Slot& slot = Base::GetOrCreate(id);
            slot.Loaded = Import(slot, *source, loader);
            slot.Failed = !slot.Loaded;

            if (slot.Failed)
                LOG_ERROR("[Assets] Failed to load {}", source->Info.Path);
        }

        bool Reload(AssetID id, AssetLoader& loader, const std::function<void()>& updateUsers) override
        {
            Slot* slot = Base::Find(id);
            const std::optional<AssetSource> source = loader.Database().Source(id);
            if (!slot || !source)
                return false;

            std::optional<LoadedAsset<T>> replacement = Import(*slot, *source, loader);
            if (!replacement)
                return false;

            // In place before the users are updated, as they get what they use from here
            std::optional<LoadedAsset<T>> previous = std::exchange(slot->Loaded, std::move(replacement));
            slot->Failed = false;

            updateUsers();

            if (previous)
                m_importer->Unload(*previous, loader.Gpu());

            return true;
        }

        // What a file asset loads from is its file, so it uses no other asset
        bool UpdateUser(AssetID, AssetID, bool, AssetLoader&) override { return false; }
    protected:
        void UnloadAsset(LoadedAsset<T>& asset, GpuResourceManager& gpu) override { m_importer->Unload(asset, gpu); }
    private:
        using Base = AssetStore<T>;
        using Slot = typename Base::Slot;

        // Records what it was made from even when that fails, so a failed one isn't tried again until it changes
        std::optional<LoadedAsset<T>> Import(Slot& slot, const AssetSource& source, AssetLoader& loader)
        {
            ImportContext ctx = loader.Context(source.Info);
            Base::RecordFiles(slot, source);

            std::optional<LoadedAsset<T>> loaded = m_importer->Load(source, ctx);

            Base::AddDependencies(slot, ctx);
            return loaded;
        }

        std::unique_ptr<AssetImporter<T>> m_importer;
    };

    // Makes a type whose files hold data from the data, which it reads through the format and keeps while the asset is
    // loaded. What the data uses is loaded first.
    template <typename T>
    class DataStore final : public AssetStore<T>
    {
    public:
        explicit DataStore(std::unique_ptr<DataImporter<T>> importer) : m_importer(std::move(importer)) {}

        AssetImporterBase& Importer() override { return *m_importer; }

        void Load(AssetID id, AssetLoader& loader) override
        {
            if (const Slot* found = Base::Find(id); found && found->Tried())
                return;

            const std::optional<AssetSource> source = loader.Database().Source(id);
            if (!source)
                return;

            Slot& slot = Base::GetOrCreate(id);

            // A failed write was logged, and the file still loads
            loader.WriteMissingIds(*source);
            Base::RecordFiles(slot, *source);

            // The data stays even when it doesn't make anything, for a later load not to read it again
            if (!slot.Data)
            {
                const std::optional<std::string> text = source->Read();
                slot.Data = text ? loader.Parse<T>(*text, source->Info.Path) : std::nullopt;
            }

            slot.Loaded = slot.Data ? Make(slot, *source, *slot.Data, loader) : std::nullopt;
            slot.Failed = !slot.Loaded;

            if (slot.Failed)
                LOG_ERROR("[Assets] Failed to load {}", source->Info.Path);
        }

        bool Reload(AssetID id, AssetLoader& loader, const std::function<void()>& updateUsers) override
        {
            Slot* slot = Base::Find(id);
            const std::optional<AssetSource> source = loader.Database().Source(id);
            if (!slot || !source)
                return false;

            // From the file, as importing again starts over from the source. What was only edited is for saving to keep.
            const std::optional<std::string> text = source->Read();
            std::optional<AssetData<T>> data = text ? loader.Parse<T>(*text, source->Info.Path) : std::nullopt;

            Base::RecordFiles(*slot, *source);

            std::optional<LoadedAsset<T>> replacement = data ? Make(*slot, *source, *data, loader) : std::nullopt;
            if (!replacement)
                return false;

            slot->Data = std::move(data);

            // In place before the users are updated, as they get what they use from here
            std::optional<LoadedAsset<T>> previous = std::exchange(slot->Loaded, std::move(replacement));
            slot->Failed = false;

            updateUsers();

            if (previous)
                m_importer->Unload(*previous, loader.Gpu());

            return true;
        }

        bool UpdateUser(AssetID user, AssetID used, bool removed, AssetLoader& loader) override
        {
            Slot* slot = Base::Find(user);
            const std::optional<AssetSource> source = loader.Database().Source(user);
            if (!slot || !source)
                return false;

            // It may have failed because of what it uses, so it gets another go on its next load
            if (slot->Failed && !removed)
            {
                slot->Failed = false;
                return false;
            }

            if (!slot->Loaded)
                return false;

            // What it was made from is kept while it is loaded
            assert(slot->Data);

            ImportContext ctx = loader.Context(source->Info);
            if (m_importer->UpdateUse(*slot->Loaded, *slot->Data, used, ctx))
                return false;

            if (removed)
            {
                Base::Unload(*slot, loader.Gpu());
                slot->Data.reset();
                return true;
            }

            // Unsaved edits survive, as it is made again from what it is using
            std::optional<LoadedAsset<T>> recreated = Make(*slot, *source, *slot->Data, loader);

            // The old one can't stay, as what it used is about to go
            Base::Unload(*slot, loader.Gpu());
            slot->Failed = !recreated;
            slot->Loaded = std::move(recreated);
            return true;
        }

        // What it is using, read from its file if that wasn't yet. Null if there is none.
        const AssetData<T>* GetData(TypedAssetID<T> id, AssetLoader& loader)
        {
            Slot& slot = Base::GetOrCreate(id);

            if (!slot.Data)
                slot.Data = loader.Read(id);

            return slot.Data ? &*slot.Data : nullptr;
        }

        AssetUpdate Apply(TypedAssetID<T> id, const AssetData<T>& data, AssetLoader& loader)
        {
            Load(id, loader);
            const AssetData<T>* current = GetData(id, loader);

            Slot& slot = Base::GetOrCreate(id);
            const AssetSource source = *loader.Database().Source(id);

            const std::vector<AssetID> uses = m_importer->Uses(data);
            loader.LoadAll(uses);

            ImportContext ctx = loader.Context(source.Info);

            if (slot.Loaded && current && m_importer->Update(*slot.Loaded, *current, data, ctx))
            {
                slot.Data = data;
                slot.Uses = uses;
                return AssetUpdate::Updated;
            }

            std::optional<LoadedAsset<T>> replacement = m_importer->Create(data, source, ctx);
            if (!replacement)
                return AssetUpdate::Failed;

            Base::Unload(slot, loader.Gpu());
            slot.Loaded = std::move(replacement);
            slot.Failed = false;
            slot.Data = data;
            slot.Uses = uses;
            return AssetUpdate::Replaced;
        }
    protected:
        void UnloadAsset(LoadedAsset<T>& asset, GpuResourceManager& gpu) override { m_importer->Unload(asset, gpu); }
    private:
        using Base = AssetStore<T>;
        using Slot = typename Base::Slot;

        // What the data makes, after loading what it uses. The uses are recorded even when it makes nothing, for it to be
        // tried again when what it uses changes.
        std::optional<LoadedAsset<T>> Make(Slot& slot, const AssetSource& source, const AssetData<T>& data, AssetLoader& loader)
        {
            slot.Uses = m_importer->Uses(data);
            loader.LoadAll(slot.Uses);

            ImportContext ctx = loader.Context(source.Info);
            std::optional<LoadedAsset<T>> made = m_importer->Create(data, source, ctx);

            Base::AddDependencies(slot, ctx);
            return made;
        }

        std::unique_ptr<DataImporter<T>> m_importer;
    };

    template <typename T>
    std::unique_ptr<AssetStoreBase> AssetLoader::MakeStore(std::unique_ptr<AssetImporter<T>> importer)
    {
        return std::make_unique<FileStore<T>>(std::move(importer));
    }

    template <typename T>
    std::unique_ptr<AssetStoreBase> AssetLoader::MakeStore(std::unique_ptr<DataImporter<T>> importer)
    {
        return std::make_unique<DataStore<T>>(std::move(importer));
    }

    // Without a lookup of its own, as ImporterFor made the type's store a DataStore when it registered
    template <HasAssetData T>
        requires LoadableAsset<T>
    const AssetData<T>* AssetLoader::GetData(TypedAssetID<T> id)
    {
        auto* store = static_cast<DataStore<T>*>(StoreOf(AssetType::Of<T>()));
        return store && m_database.GetInfo(id) ? store->GetData(id, *this) : nullptr;
    }

    template <HasAssetData T>
        requires LoadableAsset<T>
    AssetUpdate AssetLoader::Apply(TypedAssetID<T> id, const AssetData<T>& data)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        auto* store = static_cast<DataStore<T>*>(StoreOf(AssetType::Of<T>()));
        if (!store || !info || info->ReadOnly)
            return AssetUpdate::Failed;

        return store->Apply(id, data, *this);
    }
}
