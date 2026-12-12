#pragma once
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/asset_manager/asset_references.hpp"
#include "crimson/asset_manager/asset_traits.hpp"
#include "crimson/asset_manager/assets/material.hpp"
#include "crimson/asset_manager/assets/mesh.hpp"
#include "crimson/asset_manager/assets/scene.hpp"
#include "crimson/asset_manager/assets/shader.hpp"
#include "crimson/asset_manager/assets/texture.hpp"
#include "crimson/asset_manager/field_builder.hpp"
#include "crimson/asset_manager/import_cache.hpp"
#include "crimson/core/log.hpp"
#include "crimson/scene/component_registry.hpp"

namespace crimson
{
    // What changed in the assets of one kind since TakeChanges was last called, by id
    template <typename T>
    struct AssetChanges
    {
        std::vector<TypedAssetID<T>> Added;   // imported for the first time
        std::vector<TypedAssetID<T>> Changed; // imported again, or edited
        std::vector<TypedAssetID<T>> Removed; // gone, so Find gives nothing for them
    };

    // Imports the assets that are used into plain data in memory, and keeps it: what exists and where is the database's
    // (Database()), and what an asset is, is here, found by its id. It knows nothing of the GPU. What shows changed is for
    // whoever draws to take (TakeChanges).
    //
    // Opening a project only finds what is there. An asset is imported when it is loaded (Load), with everything it refers
    // to: a scene loads its meshes, their materials and those materials' shaders and textures. Nothing else loads, and
    // looking an asset up, or drawing, never does.
    //
    // The assets are of the engine's closed list of kinds, each described by its AssetTraits, and kept in one map each. An
    // asset is imported from its document, which is in its meta or is its file. What the import read besides is recorded,
    // for a change to it to import the asset again.
    //
    // A lookup is by the typed id, where the kind is known. Code that has only an AssetID, like the editor's actions and
    // the file watcher, goes over the kinds with Visit, and only there: never in the code that draws, nor per frame.
    class AssetManager
    {
    public:
        // What importing the project's files makes is kept in cacheFolder, or only in memory if it is empty, with the
        // dependencies on files under root relative to it. The engine's own assets have their own, ImportCache::Engine().
        // Nothing is imported by the time this returns, except what new files need to make their companions.
        AssetManager(std::filesystem::path root, std::filesystem::path cacheFolder = {});

        AssetManager(const AssetManager&) = delete;
        AssetManager& operator=(const AssetManager&) = delete;

        // What exists and where, which nothing here changes: that goes through the manager, which also updates the
        // references to an asset and what was imported.
        [[nodiscard]] const AssetDatabase& Database() const { return m_database; }

        // The kinds of components the project's scenes can have, the engine's own and any registered since
        [[nodiscard]] ComponentRegistry& Components() { return m_components; }
        [[nodiscard]] const ComponentRegistry& Components() const { return m_components; }

        [[nodiscard]] DocumentContext Context() const { return { m_database, m_components }; }

        // The id with its kind, or an empty one if there is no such asset or it is of another kind
        template <typename T>
        [[nodiscard]] TypedAssetID<T> As(AssetID id) const { return m_database.As<T>(id); }

        // The asset at the path, for code that knows it, which warns if nothing of that kind is there. Loads it (Load).
        template <typename T>
        TypedAssetID<T> Load(std::string_view path);

        // Imports the asset if it wasn't yet, then everything it refers to, and what those refer to. One that failed to
        // import isn't tried again until a file of it changes. Calling it again for an asset that is loaded loads what it
        // gained since, which a scene does when something in it was changed to refer to more. Returns whether the asset is
        // imported.
        bool Load(AssetID id);

        // What it imported as, which is the last version that did if the file doesn't import now. Get asserts that there
        // is one, and Find gives null: for an invalid or removed id, one of another kind, and one that never imported.
        // Valid until the assets change, so keep the id, not this.
        template <typename T>
        [[nodiscard]] const T& Get(TypedAssetID<T> id) const
        {
            const T* found = Find(id);
            assert(found && "The asset isn't imported");
            return *found;
        }

        // Without anything but a hash of the id, as drawing looks up every frame
        template <typename T>
        [[nodiscard]] const T* Find(TypedAssetID<T> id) const
        {
            const auto& assets = std::get<AssetMap<T>>(m_assets);
            const auto found = assets.find(id);
            return found != assets.end() ? &found->second : nullptr;
        }

        // The one way to change an asset, which marks it as changed, and unsaved until it is saved or imported again
        template <typename T>
        T& Edit(TypedAssetID<T> id)
        {
            auto& assets = std::get<AssetMap<T>>(m_assets);
            const auto found = assets.find(id);
            assert(found != assets.end() && "The asset isn't imported");

            m_unsaved.insert(id);
            NoteEdited(AssetType::Of<T>(), id);
            return found->second;
        }

        // What changed in the assets of the kind since the last call
        template <typename T>
        [[nodiscard]] AssetChanges<T> TakeChanges();

        // Imports the asset again from its file, which discards what was edited and not saved, and makes the companions
        // its import names that it hasn't made before. One that doesn't import keeps the version it had, with an error
        // in the log. Fails for engine assets.
        bool Reimport(AssetID id);

        // Goes back to what the file says, which is Reimport
        bool Revert(AssetID id) { return Reimport(id); }

        // Writes what it is now to its file, or its meta for a kind whose document is in there, and imports it again if
        // that is the meta, as what it imported as depends on its settings. Engine assets can't be saved.
        bool Save(AssetID id);
        bool SaveAll();

        // Whether it was edited since it was saved or imported. It is a mark and nothing is compared, so an edit that is
        // changed back counts, unless whoever knows it is as stored again says so with MarkSaved.
        [[nodiscard]] bool IsUnsaved(AssetID id) const { return m_unsaved.contains(id); }
        [[nodiscard]] bool HasUnsaved() const { return !m_unsaved.empty(); }

        // The editor knows it is as its file says again when undo goes back to the step it was saved at, which clears the mark
        void MarkSaved(AssetID id) { m_unsaved.erase(id); }

        // Every asset that IsUnsaved, in path order
        [[nodiscard]] std::vector<AssetID> Unsaved() const;

        // The document as it is stored, which can differ from what the asset imported as. A key that isn't there has the
        // default. The kind's defaults if it can't be read.
        template <typename T>
        [[nodiscard]] typename AssetTraits<T>::Document StoredDocument(TypedAssetID<T> id) const;

        // The text of a document and a document of text, without a file, for text from elsewhere (a recovery copy) or that
        // goes elsewhere. Parsing gives nothing if the text can't be read, which is logged under the name.
        template <typename T>
        [[nodiscard]] std::string WriteDocument(const typename AssetTraits<T>::Document& document) const { return documents::Write<T>(document, Context()); }

        template <typename T>
        [[nodiscard]] std::optional<typename AssetTraits<T>::Document> ParseDocument(std::string_view text, std::string_view name) const { return documents::Read<T>(text, Context(), name); }

        // Makes the file of an asset whose file is its document (a material, a scene), and imports it. These report
        // failures in the log. Engine assets can't be changed, and project assets can't go under "engine/".
        template <typename T>
        TypedAssetID<T> Create(std::string_view path, const typename AssetTraits<T>::Document& document);

        // Makes a source file of a kind, with its text, such as a new shader
        template <typename T>
        TypedAssetID<T> CreateFile(std::string_view path, std::string_view text) { return m_database.As<T>(CreateAsset(path, AssetType::Of<T>(), text)); }

        // Looks at the folder again: new files appear and get their companions, files moved along with their meta keep their
        // id, and the assets whose files are gone are removed. Returns the ids of those. What appears is loaded when it is used.
        std::vector<AssetID> Refresh();

        // Imports again the assets that are imported and a file they read changed since, appeared or vanished: their own, or
        // one they include. In path order. One with unsaved changes is left as it is, with a warning. Returns what was imported again.
        std::vector<AssetID> ReimportChanged();

        bool Rename(AssetID id, std::string_view newPath);
        bool Delete(AssetID id);

        // The one fold over the kinds, which calls f(std::type_identity<T>{}) for each. Only code for the untyped edge
        // uses it.
        template <typename F>
        void ForEachKind(F&& f) const
        {
            std::apply([&f](const auto&... assets)
            {
                (f(std::type_identity<typename std::remove_cvref_t<decltype(assets)>::mapped_type>{}), ...);
            }, m_assets);
        }

        // Finds the kind of the asset and calls f with its typed id. Returns whether there was such an asset.
        template <typename F>
        bool Visit(AssetID id, F&& f) const
        {
            const AssetInfo* info = m_database.GetInfo(id);
            if (!info)
                return false;

            bool visited = false;

            ForEachKind([&]<typename T>(std::type_identity<T>)
            {
                if (!visited && info->Type == AssetType::Of<T>())
                {
                    visited = true;
                    f(TypedAssetID<T>(id));
                }
            });

            return visited;
        }
    private:
        template <typename T>
        using AssetMap = std::unordered_map<AssetID, T>;

        // What was added, changed and removed of one kind, until it is taken
        struct ChangeSet
        {
            std::unordered_set<AssetID> Added;
            std::unordered_set<AssetID> Changed;
            std::unordered_set<AssetID> Removed;
        };

        // The files an asset was imported from, as they were then, to tell when it needs to be again. A file that wasn't
        // there has no time. The first is its own, if it has a file. An asset with a record has been tried, and isn't again
        // until one of them changes, whether it imported or not.
        struct ImportRecord
        {
            std::vector<std::pair<std::filesystem::path, std::optional<std::filesystem::file_time_type>>> Files;
        };

        // Imports the asset from its document and files. Keeps the old one if it doesn't import, and says so once.
        template <typename T>
        bool ImportOne(TypedAssetID<T> id);

        // Imports whatever kind the asset is, which is the one place importing is untyped
        bool ImportAsset(AssetID id);

        template <typename T>
        bool SaveOne(TypedAssetID<T> id);

        template <typename T>
        void MakeCompanionsOf(TypedAssetID<T> id);

        // Loads the asset and what it refers to, except what is in the set, which is where it has been already
        bool LoadWithReferences(AssetID id, std::unordered_set<AssetID>& visited);

        // Forgets that the asset was edited, after it was saved or imported again, or is gone
        void ForgetEdit(AssetID id) { m_unsaved.erase(id); }

        // Stores the document, which is its meta's settings or its file, and imports it again from there. Only what companions
        // do to the settings of the textures they use.
        template <typename T>
        bool SaveDocument(TypedAssetID<T> id, const typename AssetTraits<T>::Document& document);

        template <typename T>
        void Erase(TypedAssetID<T> id);

        void RemoveAssets(std::span<const AssetID> ids);

        // The settings or the file of the asset, as the kind stores its document
        [[nodiscard]] std::optional<nlohmann::ordered_json> ReadStored(AssetID id, DocumentFile stored) const;
        bool WriteStored(AssetID id, DocumentFile stored, const nlohmann::ordered_json& document);

        AssetID CreateAsset(std::string_view path, AssetType type, std::string_view text);

        // Makes the files each source's kind names that it hasn't made before, and links ones that are there already
        void MakeCompanions(std::span<const AssetID> sources);

        // Temporary, with the companions: gives the textures a mesh's materials need as values sRGB off
        void MakeTexturesLinear(std::span<const TextureID> textures);

        void UpdateReferencesTo(const std::unordered_map<std::string, AssetID>& moved); // old path to id

        [[nodiscard]] ImportCache& CacheFor(const AssetInfo& info) { return info.ReadOnly ? ImportCache::Engine() : m_cache; }
        [[nodiscard]] static std::optional<std::filesystem::file_time_type> TimeOf(const std::filesystem::path& file);
        [[nodiscard]] static bool IsChanged(const ImportRecord& record);

        // Records what the file of an asset is now, after the manager itself wrote it, for that not to count as a change
        void AcknowledgeFile(AssetID id);

        // Points the record of an asset at its file, after it moved
        void RetargetRecord(AssetID id);

        void NoteImported(AssetType type, AssetID id, bool existed);
        void NoteEdited(AssetType type, AssetID id);
        void NoteRemoved(AssetType type, AssetID id);
        [[nodiscard]] ChangeSet TakeChangeSet(AssetType type);

        // In the order they are declared, as each is made from the ones before it
        AssetDatabase m_database;
        ComponentRegistry m_components{ m_database };
        ImportCache m_cache;

        // One map for each kind, written out: this is the line to add one to
        std::tuple<AssetMap<Texture>, AssetMap<Mesh>, AssetMap<Shader>, AssetMap<Material>, AssetMap<Scene>> m_assets;

        std::unordered_map<AssetID, ImportRecord> m_records;
        std::unordered_map<AssetType, ChangeSet> m_changes;
        std::unordered_set<AssetID> m_unsaved; // edited since the last save or import
    };

    template <typename T>
    TypedAssetID<T> AssetManager::Load(std::string_view path)
    {
        const AssetID found = m_database.FindId(path);
        if (!found)
        {
            LOG_WARN("[Assets] No asset at '{}'", path);
            return {};
        }

        const TypedAssetID<T> id = m_database.As<T>(found);
        if (!id)
        {
            LOG_WARN("[Assets] '{}' isn't a {}", path, AssetType::Of<T>().Name());
            return {};
        }

        Load(AssetID(id));
        return id;
    }

    template <typename T>
    AssetChanges<T> AssetManager::TakeChanges()
    {
        ChangeSet taken = TakeChangeSet(AssetType::Of<T>());

        // The same order every time, whatever order the sets keep them in
        const auto typed = [](const std::unordered_set<AssetID>& ids)
        {
            std::vector<TypedAssetID<T>> result;
            result.reserve(ids.size());

            for (const AssetID id : ids)
                result.push_back(TypedAssetID<T>(id));

            std::ranges::sort(result, {}, [](TypedAssetID<T> id) { return AssetID(id).Bytes; });
            return result;
        };

        return { typed(taken.Added), typed(taken.Changed), typed(taken.Removed) };
    }

    template <typename T>
    bool AssetManager::SaveDocument(TypedAssetID<T> id, const typename AssetTraits<T>::Document& document)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        if (!info || info->ReadOnly)
        {
            LOG_ERROR("[Assets] {} can't be saved", info ? info->Path : "This asset");
            return false;
        }

        if (!WriteStored(id, AssetTraits<T>::Stored, documents::ToJson<T>(document, Context())))
            return false;

        return Reimport(id);
    }

    template <typename T>
    typename AssetTraits<T>::Document AssetManager::StoredDocument(TypedAssetID<T> id) const
    {
        const AssetInfo* info = m_database.GetInfo(id);
        const std::optional<nlohmann::ordered_json> stored = info ? ReadStored(id, AssetTraits<T>::Stored) : std::nullopt;

        if (stored)
        {
            if (auto document = documents::Read<T>(*stored, Context(), info->Path))
                return std::move(*document);
        }

        return typename AssetTraits<T>::Document{};
    }

    template <typename T>
    TypedAssetID<T> AssetManager::Create(std::string_view path, const typename AssetTraits<T>::Document& document)
    {
        return m_database.As<T>(CreateAsset(path, AssetType::Of<T>(), documents::Write<T>(document, Context())));
    }
}
