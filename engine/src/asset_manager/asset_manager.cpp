#include "crimson/asset_manager/asset_manager.hpp"

#include <algorithm>
#include <array>
#include <system_error>
#include <utility>

#include "crimson/core/file_read.hpp"
#include "crimson/core/file_write.hpp"
#include "crimson/core/log.hpp"

namespace fs = std::filesystem;

namespace crimson
{
    // What a file holds, or nothing if it can't be opened, which is logged
    static std::optional<std::string> ReadText(const fs::path& file)
    {
        std::optional<std::string> text = ReadFile(file);
        if (!text)
            LOG_ERROR("[Assets] Cannot open '{}'", file.string());

        return text;
    }

    AssetManager::AssetManager(fs::path root, fs::path cacheFolder)
        : m_database(std::move(root)), m_cache(std::move(cacheFolder), m_database.GetRoot())
    {
        RegisterNativeComponents(m_components);

        // What a new file of a kind has in its meta: its defaults for a kind whose document is there, and nothing for one
        // whose document is the file
        ForEachKind([this]<typename T>(std::type_identity<T>)
        {
            const bool inMeta = AssetTraits<T>::Stored == DocumentFile::Meta;
            const nlohmann::json defaults = inMeta ? nlohmann::json(documents::ToJson<T>(typename AssetTraits<T>::Document{}, Context())) : nlohmann::json::object();

            m_database.AddFileType(AssetType::Of<T>(), AssetTraits<T>::Extensions, defaults);
        });

        m_database.AddEngineResources();
        const AssetScan scan = m_database.Scan();

        // For the project's files to stop needing the old names
        UpdateReferencesTo(m_database.RenamedEnginePaths());

        MakeCompanions(scan.Added);
    }

    std::optional<fs::file_time_type> AssetManager::TimeOf(const fs::path& file)
    {
        std::error_code error;
        const fs::file_time_type time = fs::last_write_time(file, error);
        return error ? std::nullopt : std::optional(time);
    }

    bool AssetManager::IsChanged(const ImportRecord& record)
    {
        for (size_t index = 0; index < record.Files.size(); ++index)
        {
            const auto& [file, recorded] = record.Files[index];
            const std::optional<fs::file_time_type> now = TimeOf(file);

            // The asset's own file being gone is for a scan to find, and it may be in the middle of being saved
            if (index == 0 && !now)
                continue;

            if (now != recorded)
                return true;
        }

        return false;
    }

    void AssetManager::AcknowledgeFile(AssetID id)
    {
        const auto record = m_records.find(id);
        if (record == m_records.end() || record->second.Files.empty())
            return;

        auto& [file, time] = record->second.Files.front();
        time = TimeOf(file);
    }

    void AssetManager::RetargetRecord(AssetID id)
    {
        const auto record = m_records.find(id);
        if (record != m_records.end() && !record->second.Files.empty())
            record->second.Files.front().first = m_database.GetFilePath(id);
    }

    void AssetManager::NoteImported(AssetType type, AssetID id, bool existed)
    {
        ChangeSet& changes = m_changes[type];

        if (!existed)
        {
            // Removed and back before anyone looked is a change, not a new asset
            if (changes.Removed.erase(id))
                changes.Changed.insert(id);
            else
                changes.Added.insert(id);
        }
        else if (!changes.Added.contains(id))
        {
            changes.Changed.insert(id);
        }

        ForgetEdit(id);
    }

    void AssetManager::NoteEdited(AssetType type, AssetID id)
    {
        ChangeSet& changes = m_changes[type];

        if (!changes.Added.contains(id))
            changes.Changed.insert(id);
    }

    void AssetManager::NoteRemoved(AssetType type, AssetID id)
    {
        ChangeSet& changes = m_changes[type];

        changes.Added.erase(id);
        changes.Changed.erase(id);
        changes.Removed.insert(id);
    }

    AssetManager::ChangeSet AssetManager::TakeChangeSet(AssetType type)
    {
        const auto found = m_changes.find(type);
        if (found == m_changes.end())
            return {};

        return std::exchange(found->second, ChangeSet{});
    }

    std::optional<nlohmann::ordered_json> AssetManager::ReadStored(AssetID id, DocumentFile stored) const
    {
        const AssetInfo* info = m_database.GetInfo(id);
        if (!info)
            return std::nullopt;

        if (stored == DocumentFile::Meta)
            return info->Settings.is_object() ? nlohmann::ordered_json(info->Settings) : nlohmann::ordered_json::object();

        const EmbeddedFile* embedded = m_database.GetEmbedded(id);
        const std::optional<std::string> text = embedded ? std::optional(std::string(embedded->Text())) : ReadText(m_database.GetFilePath(id));

        return text ? ReadJsonObject(*text, info->Path) : std::nullopt;
    }

    bool AssetManager::WriteStored(AssetID id, DocumentFile stored, const nlohmann::ordered_json& document)
    {
        if (stored == DocumentFile::Meta)
            return m_database.SetSettings(id, nlohmann::json(document));

        return m_database.WriteFile(id, documents::Dump(document));
    }

    template <typename T>
    bool AssetManager::ImportOne(TypedAssetID<T> id)
    {
        const AssetInfo& info = *m_database.GetInfo(id);
        const std::string path = info.Path;
        const fs::path file = m_database.GetFilePath(id);
        const bool existed = std::get<AssetMap<T>>(m_assets).contains(id);

        // Its own file as it is before the import, for a save during it to count as a change, and also when it fails, for
        // a failed one not to be tried again until a file changes
        ImportRecord& record = m_records[id];
        record.Files.clear();

        if (!file.empty())
            record.Files.emplace_back(file, TimeOf(file));

        std::optional<T> imported;

        if (std::optional<nlohmann::ordered_json> stored = ReadStored(id, AssetTraits<T>::Stored))
        {
            // What the document lacks to stay the same across imports is written into it, and an engine's never is
            if (!info.ReadOnly && asset_references::FillMissing(documents::FieldsOf<T>(), *stored, Context(), path))
            {
                if (WriteStored(id, AssetTraits<T>::Stored, *stored))
                    LOG_INFO("[Assets] Wrote the missing ids into {}", path);

                // Not only when it works, as the document itself is fine
                AcknowledgeFile(id);
            }

            if (std::optional<typename AssetTraits<T>::Document> document = documents::Read<T>(*stored, Context(), path))
            {
                ImportSource source(info, file, m_database.GetEmbedded(id), CacheFor(info));
                imported = AssetTraits<T>::Import(std::move(*document), source);

                for (fs::path& other : source.TakeFiles())
                {
                    const std::optional<fs::file_time_type> time = TimeOf(other);
                    record.Files.emplace_back(std::move(other), time);
                }
            }
        }

        if (!imported)
        {
            if (existed)
                LOG_ERROR("[Assets] {} changed but doesn't load, so the last version that did stays", path);
            else
                LOG_ERROR("[Assets] Failed to load {}", path);

            return false;
        }

        std::get<AssetMap<T>>(m_assets).insert_or_assign(id, std::move(*imported));
        NoteImported(AssetType::Of<T>(), id, existed);

        if (existed)
            LOG_INFO("[Assets] Reloaded {}", path);

        return true;
    }

    bool AssetManager::ImportAsset(AssetID id)
    {
        bool imported = false;
        Visit(id, [&]<typename T>(TypedAssetID<T> typed) { imported = ImportOne(typed); });
        return imported;
    }

    bool AssetManager::Load(AssetID id)
    {
        std::unordered_set<AssetID> visited;
        return LoadWithReferences(id, visited);
    }

    bool AssetManager::LoadWithReferences(AssetID id, std::unordered_set<AssetID>& visited)
    {
        // A scene can use itself, and the same asset is used by many
        if (!m_database.GetInfo(id) || !visited.insert(id).second)
            return false;

        if (!m_records.contains(id))
            ImportAsset(id);

        bool loaded = false;

        Visit(id, [&]<typename T>(TypedAssetID<T> typed)
        {
            const T* asset = Find(typed);
            loaded = asset != nullptr;

            if (!asset)
                return;

            // Whatever its document says it refers to, as the one place that knows is the kind's fields
            const typename AssetTraits<T>::Document& document = AssetTraits<T>::DocumentOf(*asset);

            for (const FieldInfo& field : documents::FieldsOf<T>())
                field.ForEachReference(&document, Context(), [&](AssetID reference) { LoadWithReferences(reference, visited); });
        });

        return loaded;
    }

    template <typename T>
    void AssetManager::Erase(TypedAssetID<T> id)
    {
        if (std::get<AssetMap<T>>(m_assets).erase(id))
            NoteRemoved(AssetType::Of<T>(), id);
    }

    void AssetManager::RemoveAssets(std::span<const AssetID> ids)
    {
        // Before the database forgets them, as that is where their kind is
        for (const AssetID id : ids)
        {
            Visit(id, [this]<typename T>(TypedAssetID<T> typed) { Erase(typed); });

            m_records.erase(id);
            ForgetEdit(id);
        }

        m_database.Remove(ids);
    }

    std::vector<AssetID> AssetManager::Refresh()
    {
        AssetScan scan = m_database.Scan();

        RemoveAssets(scan.Gone);

        for (const auto& [oldPath, id] : scan.Moved)
            RetargetRecord(id);

        UpdateReferencesTo(scan.Moved);

        MakeCompanions(scan.Added);
        return std::move(scan.Gone);
    }

    template <typename T>
    void AssetManager::MakeCompanionsOf(TypedAssetID<T> id)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        if (!info || info->ReadOnly)
            return;

        // The companions are what the asset says, so it is imported, which is why a new file is the one thing opening a
        // project imports
        if (!m_records.contains(id))
            ImportOne(id);

        const T* asset = Find(id);
        if (!asset)
            return;

        // Copied, as making files adds assets, which can move the info
        const std::string sourcePath = info->Path;
        std::vector<AssetCompanion> companions = info->Companions;
        const size_t recorded = companions.size();

        const std::vector<CompanionFile> files = AssetTraits<T>::Companions(*asset, *info, *this);
        size_t made = 0;

        for (const CompanionFile& file : files)
        {
            // Recorded ones are never made again, so a deleted file stays deleted and an edited one is never replaced
            if (std::ranges::any_of(companions, [&](const AssetCompanion& companion) { return companion.Name == file.Name; }))
                continue;

            AssetID companion = m_database.FindId(file.Path);

            if (companion)
            {
                // Linked, not made: what an earlier version of the editor made, or the user did
                const AssetInfo* existing = m_database.GetInfo(companion);
                if (!existing || existing->Type != file.Type)
                {
                    LOG_WARN("[Assets] {} is not a {}, so it isn't {}'s companion {}", file.Path, file.Type.Name(), sourcePath, file.Name);
                    continue;
                }
            }
            else
            {
                std::error_code error;
                if (fs::exists(m_database.GetRoot() / fs::path(file.Path), error))
                {
                    LOG_WARN("[Assets] {} is a file the editor doesn't know, so it isn't {}'s companion {}", file.Path, sourcePath, file.Name);
                    continue;
                }

                const CompanionContents contents = file.Make();
                companion = m_database.CreateFile(file.Path, file.Type, contents.Text);
                if (!companion)
                    continue;

                ++made;
                ImportAsset(companion);
                MakeTexturesLinear(contents.LinearTextures);
            }

            companions.push_back({ file.Name, companion });
        }

        if (companions.size() == recorded)
            return;

        LOG_INFO("[Assets] {}: made {} companions, and linked {} that were there", sourcePath, made, companions.size() - recorded - made);
        m_database.SetCompanions(id, std::move(companions));
    }

    void AssetManager::MakeCompanions(std::span<const AssetID> sources)
    {
        for (const AssetID id : sources)
            Visit(id, [this]<typename T>(TypedAssetID<T> typed) { MakeCompanionsOf(typed); });
    }

    void AssetManager::MakeTexturesLinear(std::span<const TextureID> textures)
    {
        for (const TextureID texture : textures)
        {
            const AssetInfo* info = m_database.GetInfo(texture);
            if (!info || info->ReadOnly)
                continue;

            TextureSettings settings = StoredDocument(texture);
            if (!settings.Srgb)
                continue;

            settings.Srgb = false;
            SaveDocument(texture, settings);
        }
    }

    void AssetManager::UpdateReferencesTo(const std::unordered_map<std::string, AssetID>& moved)
    {
        if (moved.empty())
            return;

        for (const AssetInfo* info : m_database.ListAll())
        {
            if (info->ReadOnly)
                continue;

            const AssetID id = info->Id;

            Visit(id, [&]<typename T>(TypedAssetID<T>)
            {
                // Only a kind whose file is its document names assets in it
                if (AssetTraits<T>::Stored != DocumentFile::Asset)
                    return;

                const fs::path file = m_database.GetFilePath(id);
                const std::optional<std::string> text = ReadText(file);
                const std::optional<std::string> updated = text ? asset_references::UpdateMoved(documents::FieldsOf<T>(), *text, moved, Context()) : std::nullopt;
                if (!updated)
                    return;

                if (!WriteFileSafely(file, *updated))
                {
                    LOG_ERROR("[Assets] Can't write {}", info->Path);
                    return;
                }

                AcknowledgeFile(id);
                LOG_INFO("[Assets] Updated the references in {}", info->Path);
            });
        }
    }

    AssetID AssetManager::CreateAsset(std::string_view path, AssetType type, std::string_view text)
    {
        const AssetID id = m_database.CreateFile(path, type, text);
        if (id)
            ImportAsset(id);

        return id;
    }

    bool AssetManager::Rename(AssetID id, std::string_view newPath)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        const std::string oldPath = info ? info->Path : std::string();

        if (!m_database.Rename(id, newPath))
            return false;

        RetargetRecord(id);
        UpdateReferencesTo({ { oldPath, id } });
        return true;
    }

    bool AssetManager::Delete(AssetID id)
    {
        if (!m_database.DeleteFile(id))
            return false;

        const std::array removed = { id };
        RemoveAssets(removed);
        return true;
    }

    bool AssetManager::Reimport(AssetID id)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        if (!info || info->ReadOnly)
        {
            LOG_ERROR("[Assets] This asset can't be reimported");
            return false;
        }

        const bool imported = ImportAsset(id);

        // What the file gained since, such as a material in an .mtl
        const std::array sources = { id };
        MakeCompanions(sources);
        return imported;
    }

    std::vector<AssetID> AssetManager::ReimportChanged()
    {
        std::vector<AssetID> changed;

        for (const auto& [id, record] : m_records)
        {
            const AssetInfo* info = m_database.GetInfo(id);
            if (info && !info->ReadOnly && IsChanged(record))
                changed.push_back(id);
        }

        // The same order every time, whatever order the records are in
        std::ranges::sort(changed, {}, [&](AssetID id) -> const std::string& { return m_database.GetInfo(id)->Path; });

        std::vector<AssetID> reimported;

        for (const AssetID id : changed)
        {
            if (IsUnsaved(id))
            {
                // Said once, as the change is taken in, and what was edited here is kept
                LOG_WARN("[Assets] {} changed, but it has unsaved changes, so it isn't imported again", m_database.GetInfo(id)->Path);
                AcknowledgeFile(id);
                continue;
            }

            if (ImportAsset(id))
                reimported.push_back(id);
        }

        return reimported;
    }

    template <typename T>
    bool AssetManager::SaveOne(TypedAssetID<T> id)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        const T* asset = Find(id);
        if (!info || info->ReadOnly || !asset)
        {
            LOG_ERROR("[Assets] {} can't be saved", info ? info->Path : "This asset");
            return false;
        }

        if (!WriteStored(id, AssetTraits<T>::Stored, documents::ToJson<T>(AssetTraits<T>::DocumentOf(*asset), Context())))
            return false;

        ForgetEdit(id);
        AcknowledgeFile(id);

        // What it imported as depends on its settings, which are in the meta, so they are applied by importing it again
        if (AssetTraits<T>::Stored == DocumentFile::Meta)
            ImportOne(id);

        return true;
    }

    bool AssetManager::Save(AssetID id)
    {
        bool saved = false;

        if (!Visit(id, [&]<typename T>(TypedAssetID<T> typed) { saved = SaveOne(typed); }))
            LOG_ERROR("[Assets] This asset can't be saved");

        return saved;
    }

    bool AssetManager::SaveAll()
    {
        bool saved = true;

        for (const AssetID id : Unsaved())
            saved = Save(id) && saved;

        return saved;
    }

    std::vector<AssetID> AssetManager::Unsaved() const
    {
        std::vector<AssetID> unsaved(m_unsaved.begin(), m_unsaved.end());

        // The same order every time
        std::ranges::sort(unsaved, {}, [this](AssetID id) -> const std::string& { return m_database.GetInfo(id)->Path; });
        return unsaved;
    }
}
