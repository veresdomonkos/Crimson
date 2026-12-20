#pragma once
#include <algorithm>
#include <cassert>
#include <concepts>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "crimson/assets/asset_builder.hpp"
#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/asset_fields.hpp"
#include "crimson/assets/asset_references.hpp"
#include "crimson/assets/asset_store.hpp"
#include "crimson/assets/import_cache.hpp"
#include "crimson/assets/material.hpp"
#include "crimson/assets/mesh.hpp"
#include "crimson/assets/shader.hpp"
#include "crimson/assets/texture.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    // Imports the assets that are used into plain data in memory, and keeps it: what exists and where is the database's
    // (Database()), and what an asset is, is here, found by its id. It knows nothing of the GPU. What shows changed is for
    // whoever draws to follow (ReadChanges).
    //
    // Opening a project finds what is there, and imports only the sources that are new or changed since they were last
    // imported, for what they make to be known, without keeping any of it: the import cache has what an import made, and
    // a stamp, found by the source's id, of what it was made with and from which files, and which entries it uses. An
    // asset is loaded into memory when it is used (Load), with everything it refers to: a scene loads its meshes, their
    // materials and those materials' shaders and textures.
    // Nothing else loads, and looking an asset up, or drawing, never does.
    //
    // The types of assets and importers are the registry's, and the assets of each are kept in a store of its own, made from
    // its registration. A file is read by the importer of its extension, with the settings its meta holds, which the manager
    // keeps apart from what they made. A data asset, like a material, is its file, saved whole. An import makes one main
    // asset and any number of sub-assets, which are part of it and have the same ids every time. What the import read
    // besides is recorded, for a change to it to import the asset again.
    //
    // A lookup is by the typed id, where the type is known. Code that has only an AssetID goes through the registry, and only there:
    // never in the code that draws, nor per frame.
    // A sub-asset and the path of the file it is extracted to
    struct SubAssetExtraction
    {
        AssetID SubAsset;
        std::string Path;
    };

    class AssetManager
    {
    public:
        // What importing the project's files makes is kept in cacheFolder, or only in memory if it is empty, and what it holds
        // that no stamp uses and nothing has hit for a month is deleted when the project is opened. The engine's own assets
        // have their own, ImportCache::Engine().
        // The types are looked up in the registry whenever they are needed, so a type registered, retired or revived later is known
        // from the next call that SyncTypes is part of. Nothing is loaded by the time this returns, and only the sources
        // that are new or changed since their last import are imported, for their outputs.
        // engineResources are the engine's own files (AssetDatabase::AddEngineResources), which must outlive the manager.
        AssetManager(const TypeRegistry& types, std::span<const EmbeddedFile> engineResources, std::filesystem::path root, std::filesystem::path cacheFolder = {});

        AssetManager(const AssetManager&) = delete;
        AssetManager& operator=(const AssetManager&) = delete;

        // What exists and where, which nothing here changes: that goes through the manager, which also updates the
        // references to an asset and what was imported.
        [[nodiscard]] const AssetDatabase& Database() const { return m_database; }

        [[nodiscard]] const TypeRegistry& Types() const { return m_types; }

        [[nodiscard]] DocumentContext Context() const { return { m_database, m_types }; }

        // The id with its type, as the database has them (AssetDatabase::TryAs and As)
        template <typename T>
        [[nodiscard]] std::optional<TypedAssetID<T>> TryAs(AssetID id) const { return m_database.TryAs<T>(id); }

        template <typename T>
        [[nodiscard]] TypedAssetID<T> As(AssetID id) const { return m_database.As<T>(id); }

        // The asset at the path, for code that knows it, which warns if nothing of that type is there. Loads it (Load).
        template <typename T>
        TypedAssetID<T> Load(std::string_view path);

        // Imports the asset if it wasn't yet, then everything it refers to, and what those refer to. A sub-asset imports
        // its source. One that failed to import isn't tried again until a file of it changes. Calling it again for an asset
        // that is loaded loads what it gained since, which a scene does when something in it was changed to refer to more.
        // Returns whether the asset is imported.
        bool Load(AssetID id);

        // What it imported as, which is the last version that did if the file doesn't import now. Get asserts that there
        // is one, and Find gives null: for an invalid or removed id, one of another type, and one that never imported.
        // Valid until the assets change, so keep the id, not this. A type that isn't registered asserts.
        template <typename T>
        [[nodiscard]] const T& Get(TypedAssetID<T> id) const
        {
            const T* found = Find(id);
            assert(found && "The asset isn't imported");
            return *found;
        }

        // Without anything but a hash of the id, as drawing looks up every frame
        template <typename T>
        [[nodiscard]] const T* Find(TypedAssetID<T> id) const { return StoreOf<T>().Get(id); }

        // The one way to change an asset, which marks it as changed, and unsaved until it is saved or imported again
        template <typename T>
        T& Edit(TypedAssetID<T> id)
        {
            T* asset = nullptr;
            StoreOf<T>().Patch(id, [&asset](T& found) { asset = &found; });
            assert(asset && "The asset isn't imported");

            m_records[id].Unsaved = true;
            return *asset;
        }

        // A reader of the changes of the assets of the type, for whoever keeps something made from them. Each reader takes
        // what happened since it last did, and its first Take gives every asset there is as added. The manager has to outlive it.
        template <typename T>
        [[nodiscard]] AssetChangeReader<T> ReadChanges() { return AssetChangeReader<T>(StoreOf<T>()); }

        // Imports the asset again from its file, which discards what was edited and not saved, and records the sub-assets
        // its import makes. One that doesn't import keeps the version it had, with an error in the log. Fails for engine
        // assets and sub-assets.
        bool Reimport(AssetID id);

        // Goes back to what the file says, which is Reimport
        bool Revert(AssetID id) { return Reimport(id); }

        // Writes what is stored (FindStored) to its file, or to its meta for an imported one, which is imported again, as
        // what it imported as depends on its settings. Engine assets and sub-assets can't be saved.
        bool Save(AssetID id);

        // Saves a data asset that is written to by whoever has the live copy of it, which is what a scene is while it is open:
        // runs write on the stored asset, and then saves it. Its readers see it as changed (ReadChanges), so what uses the
        // asset, like another scene's instances, follows it. It is a save and not an edit, so the asset is not marked unsaved,
        // and it is the only change an open scene's asset gets. Refused, without running write, for an asset that is imported,
        // the engine's or not imported.
        template <typename T, std::invocable<T&> F>
        bool Save(TypedAssetID<T> id, F&& write);

        bool SaveAll();

        // Whether it was edited since it was saved or imported. It is a mark and nothing is compared, so an edit that is
        // changed back counts, unless whoever knows it is as stored again says so with MarkSaved.
        [[nodiscard]] bool IsUnsaved(AssetID id) const;
        [[nodiscard]] bool HasUnsaved() const;

        // The editor knows it is as its file says again when undo goes back to the step it was saved at, which clears the mark
        void MarkSaved(AssetID id) { ForgetEdit(id); }

        // Every asset that IsUnsaved, in path order
        [[nodiscard]] std::vector<AssetID> Unsaved() const;

        // What Save writes, and the type whose fields it is written by: the asset itself for a data asset, and for an
        // imported one the settings it was imported with, with its importer. Nothing for one that isn't imported. A
        // sub-asset's is the asset, which can be looked at.
        [[nodiscard]] ConstAnyPtr FindStored(AssetID id) const;

        // Changes the same, through a pointer that lasts for the call, which marks it unsaved. A data asset is marked changed
        // too, while settings change nothing until they are applied by saving. Nothing for an engine asset and a sub-asset.
        // Returns whether there was something to change.
        bool PatchStored(AssetID id, const std::function<void(MutAnyPtr stored)>& change);

        // The settings the source was imported with, which are null for a source that isn't imported
        template <typename I>
        [[nodiscard]] const I* ImportSettings(AssetID source) const { return StoreOf<I>().Get(source); }

        // The settings as the meta stores them, which can differ from what the source was imported with. A key that isn't
        // there has the default.
        template <typename I>
        [[nodiscard]] I SavedImportSettings(AssetID source) const;

        // Changes the settings the meta stores, and imports the source again, which keeps what it made only if it was loaded.
        // Returns whether it did.
        template <typename I>
        bool ChangeImportSettings(AssetID source, const std::function<void(I&)>& change);

        // A data asset as it is stored, which can differ from what the asset imported as. A key that isn't there has the
        // default. The type's defaults if it can't be read. These are for the types that are saved whole.
        template <typename T>
        [[nodiscard]] T SavedAsset(TypedAssetID<T> id) const;

        // The text of an asset and an asset of text, without a file, for text from elsewhere (a recovery copy) or that
        // goes elsewhere. Parsing gives nothing if the text can't be read, which is logged under the name.
        template <typename T>
        [[nodiscard]] std::string WriteAsset(const T& asset) const;

        template <typename T>
        [[nodiscard]] std::optional<T> ParseAsset(std::string_view text, std::string_view name) const;

        // Makes the file of a data asset (a material, a scene), and imports it. These report failures in the log. Engine
        // assets can't be changed, and project assets can't go under "engine/".
        template <typename T>
        TypedAssetID<T> Create(std::string_view path, const T& asset);

        // Makes a source file of an imported type, with its text, such as a new shader
        template <typename T>
        TypedAssetID<T> CreateFile(std::string_view path, std::string_view text) { return m_database.As<T>(CreateAsset(path, TypeOf<T>(), text)); }

        // Makes a new file of a type that says what one starts as: a data asset, or one whose importer does. Logs if it
        // can't be made.
        AssetID CreateNew(const TypeInfo& type, std::string_view path);

        // The types CreateNew can make, in the order they were registered
        [[nodiscard]] std::vector<const TypeInfo*> CreatableTypes() const;

        // Copies the sub-asset to a file of its own, which is an asset like any other, and which its source's import settings
        // hand out in its place from now on. The sub-asset stays as it is, and so does every reference to it. Only for a type
        // that is saved whole, from a source that is the project's and whose importer declares it. Returns the new asset.
        AssetID Extract(AssetID subAsset, std::string_view path);

        // Extracts many at once, which is much less work than one at a time as each source's settings are written and its
        // import done once, however many of its sub-assets are in it. Returns the files made, in the order given, and an empty
        // id for each that couldn't be, which is logged and doesn't stop the rest.
        std::vector<AssetID> Extract(std::span<const SubAssetExtraction> extractions);

        // Takes in the types that were registered, retired or revived since it last did, which every call that loads, looks at the
        // folder or imports does first. A file that waited for an importer of its extension is an asset now, and what a type that
        // was retired made is dropped, with its files waiting again. Returns the assets that appeared.
        std::vector<AssetID> SyncTypes();

        // Looks at the folder again: new files appear, files moved along with their meta keep their id, and the assets whose
        // files are gone are removed. Returns the ids of those. The sources that are new or changed are imported for what
        // they make, as when the project opens, and what appears is loaded when it is used.
        std::vector<AssetID> Refresh();

        // Imports again the assets that are imported and a file they read changed since, appeared or vanished: their own, or
        // one they include. In path order. One with unsaved changes is left as it is, with a warning. Returns what was imported again.
        std::vector<AssetID> ReimportChanged();

        bool Rename(AssetID id, std::string_view newPath);
        bool Delete(AssetID id);
    private:
        // What the manager knows of an asset besides what it is: the files it was imported from, as they were then, to tell
        // when it needs to be again, and whether it was edited. A file that wasn't there has no time. The first is its own,
        // if it has a file. An asset that has files has been tried, and isn't again until one of them changes, whether it
        // imported or not.
        struct AssetRecord
        {
            std::vector<std::pair<std::filesystem::path, std::optional<std::filesystem::file_time_type>>> Files;
            bool Failed = false;
            bool Kept = false;    // imported into memory, as opposed to only looked at to make what it makes known
            bool Unsaved = false; // edited since it was saved or imported

            // Imported, or looked at, as the files say
            [[nodiscard]] bool WasTried() const { return !Files.empty(); }
        };

        // The store of a type that is registered, which is made when it is first asked for
        template <typename T>
        [[nodiscard]] TypedAssetStore<T>& StoreOf() const
        {
            AssetStore* store = StoreFor(TypeOf<T>());
            assert(store && "The type isn't registered");
            return static_cast<TypedAssetStore<T>&>(*store);
        }

        [[nodiscard]] AssetStore* StoreFor(const TypeInfo& type) const;

        // The type that is saved whole, which asserts that it is
        template <typename T>
        [[nodiscard]] const TypeInfo& DataType() const
        {
            const TypeInfo& type = TypeOf<T>();
            assert(m_types.Contains(type) && AssetOf(type) && AssetOf(type)->IsData() && "The type isn't saved whole");
            return type;
        }

        // Imports the asset, or the source of a sub-asset, from its file and settings. Keeps the old one if it doesn't
        // import, and says so once. Without keep it only records what the import made and stamps it, and keeps nothing of
        // it in memory, which is how a source that isn't used is imported.
        bool ImportOne(AssetID id, bool keep = true);

        // The project's files that are imported by an importer, as opposed to the engine's and the data assets
        [[nodiscard]] std::vector<AssetID> ProjectSources() const;

        // Imports, without keeping them, the sources among the ids that aren't loaded and whose stamp is missing or doesn't
        // match their settings and the files they read as they are now. One that was looked at is looked at again once a
        // file it read changes.
        void ImportStale(std::span<const AssetID> ids);

        bool SaveOne(AssetID id);

        // Loads the asset and what it refers to, except what is in the set, which is where it has been already
        bool LoadWithReferences(AssetID id, std::unordered_set<AssetID>& visited);

        // Forgets that the asset was edited, after it was saved or imported again, or is gone
        void ForgetEdit(AssetID id);

        [[nodiscard]] bool IsKept(AssetID id) const;

        void RemoveAssets(std::span<const AssetID> ids);

        // The settings or the file of the asset, as its type stores them
        [[nodiscard]] std::optional<nlohmann::ordered_json> ReadStored(AssetID id) const;
        bool WriteStored(AssetID id, const nlohmann::ordered_json& stored);

        AssetID CreateAsset(std::string_view path, const TypeInfo& type, std::string_view text);

        void UpdateReferencesTo(const std::unordered_map<std::string, AssetID>& moved); // old path to id

        [[nodiscard]] ImportCache& CacheFor(const AssetInfo& info) { return info.ReadOnly ? ImportCache::Engine() : m_cache; }
        [[nodiscard]] static std::optional<std::filesystem::file_time_type> TimeOf(const std::filesystem::path& file);
        [[nodiscard]] static bool IsChanged(const AssetRecord& record);

        // Records what the file of an asset is now, after the manager itself wrote it, for that not to count as a change
        void AcknowledgeFile(AssetID id);

        // Points the record of an asset at its file, after it moved
        void RetargetRecord(AssetID id);

        // In the order they are declared, as each is made from the ones before it
        const TypeRegistry& m_types;
        AssetDatabase m_database;
        ImportCache m_cache;

        // One for each type of assets that was used, and each importer, which keeps the settings of what it imported
        mutable std::unordered_map<const TypeInfo*, std::unique_ptr<AssetStore>> m_stores;

        std::unordered_map<AssetID, AssetRecord> m_records;
    };

    template <typename T>
    TypedAssetID<T> AssetManager::Load(std::string_view path)
    {
        SyncTypes();
        const AssetID found = m_database.FindId(path);
        if (!found)
        {
            LOG_WARN("[Assets] No asset at '{}'", path);
            return {};
        }

        const std::optional<TypedAssetID<T>> id = m_database.TryAs<T>(found);
        if (!id)
        {
            LOG_WARN("[Assets] '{}' isn't a {}", path, TypeOf<T>().Name);
            return {};
        }

        Load(AssetID(*id));
        return *id;
    }

    template <typename T, std::invocable<T&> F>
    bool AssetManager::Save(TypedAssetID<T> id, F&& write)
    {
        const AssetInfo* info = m_database.GetInfo(id);

        // The file has to be the asset itself, as what is saved is what write made of it
        if (!info || !IsOwnAsset(*info))
        {
            LOG_ERROR("[Assets] {} can't be saved", info ? info->Path : "This asset");
            return false;
        }

        const bool found = StoreOf<T>().Patch(id, std::forward<F>(write));
        if (!found)
        {
            LOG_ERROR("[Assets] {} isn't imported, so it can't be saved", info->Path);
            return false;
        }

        return SaveOne(id);
    }

    template <typename I>
    I AssetManager::SavedImportSettings(AssetID source) const
    {
        const TypeInfo& importer = TypeOf<I>();
        assert(m_types.Contains(importer) && ImporterOf(importer) && "The type isn't an importer");

        const AssetInfo* info = m_database.GetInfo(source);
        const std::optional<nlohmann::ordered_json> stored = info ? ReadStored(source) : std::nullopt;

        I settings{};
        if (stored)
        {
            if (!documents::ReadFields(importer.Fields, *stored, &settings, Context(), info->Path))
                return I{};
        }

        return settings;
    }

    template <typename I>
    bool AssetManager::ChangeImportSettings(AssetID source, const std::function<void(I&)>& change)
    {
        const TypeInfo& importer = TypeOf<I>();
        const AssetInfo* info = m_database.GetInfo(source);

        if (!m_types.Contains(importer) || !ImporterOf(importer) || !info || info->Importer != &importer)
        {
            LOG_ERROR("[Assets] {} isn't imported by a {}", info ? info->Path : "This asset", importer.Name);
            return false;
        }

        const I before = SavedImportSettings<I>(source);
        I settings = before;
        change(settings);

        if (settings == before)
            return true;

        if (!WriteStored(source, documents::WriteFields(importer.Fields, &settings, Context())))
            return false;

        // What it imported as depends on its settings, and so can what it makes besides
        return ImportOne(source, IsKept(source));
    }

    template <typename T>
    T AssetManager::SavedAsset(TypedAssetID<T> id) const
    {
        const TypeInfo& type = DataType<T>();

        const AssetInfo* info = m_database.GetInfo(id);
        const std::optional<nlohmann::ordered_json> stored = info ? ReadStored(id) : std::nullopt;

        T asset{};
        if (stored && documents::ReadFields(type.Fields, *stored, &asset, Context(), info->Path))
            return asset;

        return T{};
    }

    template <typename T>
    std::string AssetManager::WriteAsset(const T& asset) const
    {
        return documents::Dump(documents::WriteFields(DataType<T>().Fields, &asset, Context()));
    }

    template <typename T>
    std::optional<T> AssetManager::ParseAsset(std::string_view text, std::string_view name) const
    {
        const std::optional<nlohmann::ordered_json> file = ReadJsonObject(text, name);
        if (!file)
            return std::nullopt;

        T asset{};
        if (!documents::ReadFields(DataType<T>().Fields, *file, &asset, Context(), name))
            return std::nullopt;

        return std::optional<T>(std::move(asset));
    }

    template <typename T>
    TypedAssetID<T> AssetManager::Create(std::string_view path, const T& asset)
    {
        return m_database.As<T>(CreateAsset(path, TypeOf<T>(), WriteAsset(asset)));
    }
}
