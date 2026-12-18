#include "crimson/asset_manager/asset_manager.hpp"

#include <algorithm>
#include <array>
#include <system_error>
#include <utility>

#include "crimson/core/file_read.hpp"
#include "crimson/core/file_write.hpp"
#include "crimson/core/hash.hpp"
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

    // What an import ran with: its importer, the importer's version and tools, and all the settings, including the rows
    // that replace sub-assets, as the meta has to follow those even though the cache doesn't. A different one makes the
    // stamp stale.
    static uint64_t ImportInputs(const AssetInfo& info, const TypeRegistration& importer)
    {
        uint64_t hash = Fnv1a(std::string_view(reinterpret_cast<const char*>(&importer.Importer->Version), sizeof(importer.Importer->Version)));
        const std::string_view tools = importer.Importer->Tools ? importer.Importer->Tools() : std::string_view();
        const std::string settings = info.Settings.dump();

        for (const std::string_view part : { std::string_view(importer.Id), tools, std::string_view(settings) })
        {
            const uint64_t size = part.size();
            hash = Fnv1a(std::string_view(reinterpret_cast<const char*>(&size), sizeof(size)), hash);
            hash = Fnv1a(part, hash);
        }

        return hash;
    }

    AssetManager::AssetManager(const TypeRegistry& types, fs::path root, fs::path cacheFolder)
        : m_types(types), m_database(types, std::move(root)), m_cache(std::move(cacheFolder))
    {
        m_database.AddEngineResources();
        const AssetScan scan = m_database.Scan();

        // For the project's files to stop needing the old names
        UpdateReferencesTo(m_database.RenamedEnginePaths());

        const std::vector<AssetID> sources = ProjectSources();
        ImportStale(sources);

        // After, as the imports above store the entries their stamps use
        m_cache.Sweep(sources);
    }

    IAssetStore* AssetManager::StoreFor(AssetType type) const
    {
        const auto found = m_stores.find(type);
        if (found != m_stores.end())
            return found->second.get();

        // Made by the type's own registration the first time it is needed, as a type can be registered after the manager
        const TypeRegistration* registration = m_types.Find(type);
        if (!registration)
            return nullptr;

        if (registration->Asset)
            return m_stores.emplace(type, registration->Asset->MakeStore()).first->second.get();

        if (registration->Importer)
            return m_stores.emplace(type, registration->Importer->MakeStore()).first->second.get();

        return nullptr;
    }

    std::vector<AssetID> AssetManager::SyncTypes()
    {
        AssetDatabase::TypeSync sync = m_database.SyncTypes();

        // What a type or importer that was taken back made goes, with the settings it kept. Its files wait for it to be back.
        for (const AssetInfo& info : sync.Dropped)
        {
            const auto erase = [this](AssetType type, AssetID id)
            {
                const auto store = m_stores.find(type);
                if (store != m_stores.end() && store->second->Erase(id))
                    NoteRemoved(type, id);
            };

            erase(info.Type, info.Id);

            for (const ImportedOutput& output : info.Outputs)
                erase(output.Type, AssetID::FromName(info.Id, output.Name));

            if (info.Importer)
                erase(info.Importer, info.Id);

            m_records.erase(info.Id);
            m_checked.erase(info.Id);
            ForgetEdit(info.Id);
        }

        // A store of a type that isn't registered is of nothing that can be used
        std::erase_if(m_stores, [this](const auto& store) { return !m_types.Find(store.first); });

        ImportStale(sync.Added);
        return std::move(sync.Added);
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
        for (std::unordered_map<AssetID, ImportRecord>* records : { &m_records, &m_checked })
        {
            const auto record = records->find(id);
            if (record != records->end() && !record->second.Files.empty())
                record->second.Files.front().first = m_database.GetFilePath(id);
        }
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

    std::optional<nlohmann::ordered_json> AssetManager::ReadStored(AssetID id) const
    {
        const AssetInfo* info = m_database.GetInfo(id);
        if (!info)
            return std::nullopt;

        // The settings of an imported file are in its meta, and a data asset's are its file
        if (info->Importer)
            return info->Settings.is_object() ? nlohmann::ordered_json(info->Settings) : nlohmann::ordered_json::object();

        const EmbeddedFile* embedded = m_database.GetEmbedded(id);
        const std::optional<std::string> text = embedded ? std::optional(std::string(embedded->Text())) : ReadText(m_database.GetFilePath(id));

        return text ? ReadJsonObject(*text, info->Path) : std::nullopt;
    }

    bool AssetManager::WriteStored(AssetID id, const nlohmann::ordered_json& stored)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        if (info && info->Importer)
        {
            if (!m_database.SetSettings(id, nlohmann::json(stored)))
                return false;

            // Here, as it is the one place that writes the rows that replace outputs, whoever's they are
            FollowReplaced();
            return true;
        }

        return m_database.WriteFile(id, documents::Dump(stored));
    }

    bool AssetManager::ImportOne(AssetID id, bool keep)
    {
        const AssetInfo* found = m_database.GetInfo(id);
        if (!found)
            return false;

        // What a sub-asset is made by is its source
        if (found->IsSubAsset())
            return ImportOne(found->Source, keep);

        // Copied, as what an import records changes the database
        const AssetInfo info = *found;
        const TypeRegistration* type = m_types.Find(info.Type);
        const TypeRegistration* importer = info.Importer ? m_types.Find(info.Importer) : nullptr;
        IAssetStore* store = StoreFor(info.Type);

        if (!type || !store || (info.Importer && (!importer || !importer->Importer || !importer->Value)))
        {
            LOG_ERROR("[Assets] {} can't be imported: its type isn't registered", info.Path);
            return false;
        }

        const fs::path file = m_database.GetFilePath(id);
        const bool existed = store->Contains(id);

        // Its own file as it is before the import, for a save during it to count as a change, and also when it fails, for
        // a failed one not to be tried again until a file changes
        ImportRecord& record = (keep ? m_records : m_checked)[id];
        record.Files.clear();
        record.Failed = false;

        if (!file.empty())
            record.Files.emplace_back(file, TimeOf(file));

        ImportOutputs outputs;
        entt::any settings;
        bool imported = false;
        std::optional<ImportStamp> stamp;

        if (std::optional<nlohmann::ordered_json> stored = ReadStored(id))
        {
            const TypeRegistration& saved = importer ? *importer : *type;

            // What it lacks to stay the same across imports is written into it, and an engine's never is
            if (!info.ReadOnly && asset_references::FillMissing(saved.Fields, *stored, Context(), info.Path))
            {
                if (WriteStored(id, *stored))
                    LOG_INFO("[Assets] Wrote the missing ids into {}", info.Path);

                // Not only when it works, as the file itself is fine
                AcknowledgeFile(id);
            }

            // With the settings as they are now, which FillMissing can have written
            const AssetInfo& current = *m_database.GetInfo(id);
            const std::optional<ImportStamp> previous = CacheFor(info).FindStamp(id);
            ImportSource source(current, file, m_database.GetEmbedded(id), CacheFor(info), m_database, importer ? &*importer->Importer : nullptr, previous ? &*previous : nullptr);

            if (importer)
            {
                settings = importer->Value->Construct();

                if (documents::ReadFields(importer->Fields, *stored, settings.data(), Context(), info.Path))
                    imported = importer->Importer->Import(settings.data(), source, outputs);
            }
            else
            {
                imported = type->Asset->Load(*stored, Context(), source, outputs);
            }

            for (fs::path& other : source.OtherFiles())
            {
                const std::optional<fs::file_time_type> time = TimeOf(other);
                record.Files.emplace_back(std::move(other), time);
            }

            if (importer)
                stamp = source.Stamp(ImportInputs(*m_database.GetInfo(id), *importer));
        }

        std::optional<SubOutput>& main = outputs.GetMain();

        if (imported && (!main || main->Type != info.Type))
        {
            LOG_ERROR("[Assets] {}'s import didn't make a {}", info.Path, m_types.NameOf(info.Type));
            imported = false;
        }

        if (!imported)
        {
            record.Failed = true;

            if (existed)
                LOG_ERROR("[Assets] {} changed but doesn't load, so the last version that did stays", info.Path);
            else
                LOG_ERROR("[Assets] Failed to load {}", info.Path);

            return false;
        }

        // What it made besides, which an importer can only make of the types it declared, by the name it gave each
        std::vector<ImportedOutput> made;
        std::vector<SubOutput*> values;

        for (SubOutput& sub : outputs.Subs())
        {
            if (!importer || !importer->Importer->SubAssetOf(sub.Type))
            {
                LOG_ERROR("[Assets] {}'s import made '{}', which is a {} that its importer doesn't declare, so it is left out", info.Path, sub.Name, m_types.NameOf(sub.Type));
                continue;
            }

            if (std::ranges::any_of(made, [&](const ImportedOutput& output) { return output.Name == sub.Name; }))
            {
                LOG_WARN("[Assets] {}'s import made two outputs named '{}', and only the first is kept", info.Path, sub.Name);
                continue;
            }

            made.push_back({ sub.Name, sub.Type });
            values.push_back(&sub);
        }

        if (importer)
        {
            m_database.SetOutputs(id, made);

            // For the next run to know that it is imported as it is, and not import it again when it opens
            if (stamp)
                CacheFor(info).StoreStamp(id, *stamp);
        }

        if (!keep)
            return true;

        store->Insert(id, std::move(main->Value));
        NoteImported(info.Type, id, existed);

        if (importer)
            StoreFor(info.Importer)->Insert(id, std::move(settings));

        // Each output is the sub-asset its name gives an id to, unless the settings replace it
        std::vector<AssetID> kept;

        for (SubOutput* sub : values)
        {
            const AssetID subId = AssetID::FromName(id, sub->Name);
            IAssetStore* subStore = StoreFor(sub->Type);

            if (m_database.Output(id, sub->Name) != subId || !subStore)
                continue;

            const bool subExisted = subStore->Contains(subId);
            if (!subStore->Insert(subId, std::move(sub->Value)))
                continue;

            NoteImported(sub->Type, subId, subExisted);
            kept.push_back(subId);
        }

        // What it made before and doesn't keep now, as it is gone or replaced
        for (const ImportedOutput& output : info.Outputs)
        {
            const AssetID subId = AssetID::FromName(id, output.Name);
            if (std::ranges::find(kept, subId) != kept.end())
                continue;

            if (IAssetStore* goneStore = StoreFor(output.Type); goneStore && goneStore->Erase(subId))
                NoteRemoved(output.Type, subId);
        }

        if (existed)
            LOG_INFO("[Assets] Reloaded {}", info.Path);

        return true;
    }

    std::vector<AssetID> AssetManager::ProjectSources() const
    {
        std::vector<AssetID> sources;

        for (const AssetInfo* info : m_database.ListAll())
        {
            if (!info->ReadOnly && !info->IsSubAsset() && info->Importer)
                sources.push_back(info->Id);
        }

        return sources;
    }

    void AssetManager::ImportStale(std::span<const AssetID> ids)
    {
        for (const AssetID id : ids)
        {
            const AssetInfo* info = m_database.GetInfo(id);
            if (!info || info->ReadOnly || info->IsSubAsset() || !info->Importer || m_records.contains(id))
                continue;

            // Looked at again only once a file it read changed
            if (const auto checked = m_checked.find(id); checked != m_checked.end() && !IsChanged(checked->second))
                continue;

            const TypeRegistration* importer = m_types.Find(info->Importer);
            if (!importer || !importer->Importer)
                continue;

            const fs::path file = m_database.GetFilePath(id);
            const fs::path folder = file.parent_path();
            const std::optional<ImportStamp> stamp = m_cache.FindStamp(id);

            // Stale when it ran with something else, or a file it read is not what it was
            const auto stale = [&]
            {
                if (!stamp || stamp->Inputs != ImportInputs(*info, *importer))
                    return true;

                const auto source = ReadFile(file);
                if (!source || stamp->SourceHash != Fnv1a(*source))
                    return true;

                return std::ranges::any_of(stamp->Dependencies, [&](const ImportDependency& dependency) { return dependency.CurrentHash(folder) != dependency.Hash; });
            };

            if (stale())
            {
                ImportOne(id, false);
                continue;
            }

            // Imported as it is now, so what it makes is what its meta says
            ImportRecord& record = m_checked[id];
            record.Files.clear();
            record.Failed = false;
            record.Files.emplace_back(file, TimeOf(file));

            for (const ImportDependency& dependency : stamp->Dependencies)
            {
                if (dependency.From == ImportDependency::Origin::File)
                {
                    const fs::path path = dependency.ResolvedIn(folder);
                    record.Files.emplace_back(path, TimeOf(path));
                }
            }
        }
    }

    bool AssetManager::Load(AssetID id)
    {
        SyncTypes();

        std::unordered_set<AssetID> visited;
        return LoadWithReferences(id, visited);
    }

    bool AssetManager::LoadWithReferences(AssetID id, std::unordered_set<AssetID>& visited)
    {
        const AssetInfo* info = m_database.GetInfo(id);

        // A scene can use itself, and the same asset is used by many
        if (!info || !visited.insert(id).second)
            return false;

        // A sub-asset comes with its source
        const AssetID source = info->IsSubAsset() ? info->Source : id;

        // One that failed when it was found, and is as it was then, would fail again, which was said already
        if (const auto checked = m_checked.find(source); !m_records.contains(source) && checked != m_checked.end() && checked->second.Failed && !IsChanged(checked->second))
            m_records.insert(*checked);

        if (!m_records.contains(source))
            ImportOne(source);

        // Importing can add and remove assets
        info = m_database.GetInfo(id);
        const IAssetStore* store = info ? StoreFor(info->Type) : nullptr;
        const entt::any asset = store ? store->Find(id) : entt::any{};

        if (!asset)
            return false;

        // Whatever it says it refers to, as the one place that knows is its type's fields
        if (const TypeRegistration* type = m_types.Find(info->Type))
        {
            for (const FieldInfo& field : type->Fields)
                field.ForEachReference(asset.data(), Context(), [&](AssetID reference) { LoadWithReferences(reference, visited); });
        }

        return true;
    }

    void AssetManager::RemoveAssets(std::span<const AssetID> ids)
    {
        // Before the database forgets them, as that is where their type is
        for (const AssetID id : ids)
        {
            if (const AssetInfo* info = m_database.GetInfo(id))
            {
                const auto erase = [this](AssetType type, AssetID asset)
                {
                    if (IAssetStore* store = StoreFor(type); store && store->Erase(asset))
                        NoteRemoved(type, asset);
                };

                erase(info->Type, id);

                for (const ImportedOutput& output : info->Outputs)
                    erase(output.Type, AssetID::FromName(id, output.Name));

                if (info->Importer)
                    erase(info->Importer, id);
            }

            m_records.erase(id);
            m_checked.erase(id);
            ForgetEdit(id);
        }

        m_database.Remove(ids);
    }

    std::vector<AssetID> AssetManager::Refresh()
    {
        SyncTypes();
        AssetScan scan = m_database.Scan();

        RemoveAssets(scan.Gone);

        for (const auto& [oldPath, id] : scan.Moved)
            RetargetRecord(id);

        UpdateReferencesTo(scan.Moved);

        ImportStale(ProjectSources());
        return std::move(scan.Gone);
    }

    void AssetManager::UpdateReferencesTo(const std::unordered_map<std::string, AssetID>& moved)
    {
        if (moved.empty())
            return;

        for (const AssetInfo* info : m_database.ListAll())
        {
            if (info->ReadOnly || info->IsSubAsset() || info->Importer)
                continue;

            // Only a type whose file is the asset names assets in it
            const TypeRegistration* type = m_types.Find(info->Type);
            if (!type || !type->Asset || !type->Asset->IsData())
                continue;

            const AssetID id = info->Id;
            const fs::path file = m_database.GetFilePath(id);
            const std::optional<std::string> text = ReadText(file);
            const std::optional<std::string> updated = text ? asset_references::UpdateMoved(type->Fields, *text, moved, Context()) : std::nullopt;
            if (!updated)
                continue;

            if (!WriteFileSafely(file, *updated))
            {
                LOG_ERROR("[Assets] Can't write {}", info->Path);
                continue;
            }

            AcknowledgeFile(id);
            LOG_INFO("[Assets] Updated the references in {}", info->Path);
        }
    }

    void AssetManager::FollowReplaced()
    {
        const std::vector<AssetDatabase::ReplacedOutput> replaced = m_database.TakeReplaced();
        if (replaced.empty())
            return;

        std::unordered_map<std::string, AssetID> paths;
        std::unordered_map<AssetID, AssetID> ids;

        for (const AssetDatabase::ReplacedOutput& output : replaced)
        {
            paths[output.Path] = output.By;
            ids[output.Id] = output.By;
        }

        // The files name the new ones, so deleting the source later doesn't leave them missing
        UpdateReferencesTo(paths);
        RetargetLoaded(ids);

        for (const auto& [from, to] : ids)
            m_retargeted.insert_or_assign(from, to);
    }

    void AssetManager::RetargetLoaded(const std::unordered_map<AssetID, AssetID>& to)
    {
        const RefRetarget retarget = [&to](AssetID id)
        {
            const auto found = to.find(id);
            return found != to.end() ? found->second : id;
        };

        for (const TypeRegistration& type : m_types.AssetTypes())
        {
            IAssetStore* store = type.Asset->IsData() ? StoreFor(type.Key) : nullptr;
            if (!store)
                continue;

            for (const AssetInfo* info : m_database.List(type.Key))
            {
                if (info->ReadOnly || info->IsSubAsset())
                    continue;

                // What is saved already says the same, as the files were pointed at them the same way
                entt::any asset = store->Find(info->Id);
                if (!asset)
                    continue;

                for (const FieldInfo& field : type.Fields)
                    field.RetargetReferences(asset.data(), Context(), retarget);
            }
        }
    }

    AssetID AssetManager::CreateAsset(std::string_view path, AssetType type, std::string_view text)
    {
        const AssetID id = m_database.CreateFile(path, type, text);
        if (id)
            ImportOne(id);

        return id;
    }

    AssetID AssetManager::CreateNew(AssetType type, std::string_view path)
    {
        SyncTypes();

        const TypeRegistration* registration = m_types.Find(type);
        std::optional<std::string> text;
        bool creatable = false;

        if (registration && registration->Asset && registration->Asset->NewFile)
        {
            creatable = true;
            text = registration->Asset->NewFile(*this);
        }
        else
        {
            // An imported type is made by the new source its importer starts with
            for (const TypeRegistration& importer : m_types.Importers())
            {
                if (importer.Importer->Main == type && importer.Importer->NewFile)
                {
                    creatable = true;
                    text = importer.Importer->NewFile();
                    break;
                }
            }
        }

        if (!creatable)
        {
            LOG_ERROR("[Assets] A {} can't be made new", m_types.NameOf(type));
            return {};
        }

        return text ? CreateAsset(path, type, *text) : AssetID{};
    }

    std::vector<AssetType> AssetManager::CreatableTypes() const
    {
        std::vector<AssetType> types;

        for (const TypeRegistration& type : m_types.AssetTypes())
        {
            bool creatable = static_cast<bool>(type.Asset->NewFile);

            for (const TypeRegistration& importer : m_types.Importers())
                creatable = creatable || (importer.Importer->Main == type.Key && importer.Importer->NewFile);

            if (creatable)
                types.push_back(type.Key);
        }

        return types;
    }

    AssetID AssetManager::Extract(AssetID subAsset, std::string_view path)
    {
        const SubAssetExtraction one{ subAsset, std::string(path) };
        return Extract(std::span(&one, 1)).front();
    }

    std::vector<AssetID> AssetManager::Extract(std::span<const SubAssetExtraction> extractions)
    {
        // What each one that can be extracted needs, copied as importing changes the database. They are grouped by source,
        // which is imported and has its settings written once for all of its.
        struct Item
        {
            size_t Index;
            AssetID SubAsset;
            AssetType Type;
            std::string Name;
            std::string Path;
            const TypeRegistration* Registration;
            const SubAssetKind* Kind;
            std::string Text;
        };

        struct Group
        {
            AssetID Source;
            std::string SourcePath;
            const TypeRegistration* Importer;
            std::vector<Item> Items;
        };

        std::vector<AssetID> made(extractions.size());
        std::vector<Group> groups;

        for (size_t index = 0; index < extractions.size(); ++index)
        {
            const AssetInfo* info = m_database.GetInfo(extractions[index].SubAsset);
            const AssetInfo* source = info ? m_database.GetInfo(info->Source) : nullptr;

            if (!info || !info->IsSubAsset() || !source)
            {
                LOG_ERROR("[Assets] Only a sub-asset can be extracted");
                continue;
            }

            const TypeRegistration* type = m_types.Find(info->Type);
            const TypeRegistration* importer = m_types.Find(source->Importer);
            const SubAssetKind* kind = importer && importer->Importer ? importer->Importer->SubAssetOf(info->Type) : nullptr;

            if (source->ReadOnly || !type || !type->Asset || !type->Asset->IsData() || !kind || !kind->Remap || !importer->Value)
            {
                LOG_ERROR("[Assets] {} can't be extracted: only what is saved whole, from the project's own files, whose importer declares it", info->Path);
                continue;
            }

            auto group = std::ranges::find(groups, info->Source, &Group::Source);
            if (group == groups.end())
                group = groups.insert(groups.end(), Group{ info->Source, source->Path, importer, {} });

            group->Items.push_back(Item{ index, info->Id, info->Type, info->SubName, extractions[index].Path, type, kind, {} });
        }

        for (Group& group : groups)
        {
            // What is written is the sub-asset as it is imported
            if (!m_records.contains(group.Source))
                ImportOne(group.Source);

            std::erase_if(group.Items, [&](Item& item)
            {
                const IAssetStore* store = StoreFor(item.Type);
                const entt::any object = store ? store->Find(item.SubAsset) : entt::any{};

                if (!object)
                {
                    LOG_ERROR("[Assets] {}#{} doesn't import, so it can't be extracted", group.SourcePath, item.Name);
                    return true;
                }

                item.Text = documents::Dump(documents::WriteFields(item.Registration->Fields, object.data(), Context()));
                return false;
            });

            // An edit of the settings that isn't saved yet gets the files too, for saving it later not to take the rows back
            entt::any edited;
            if (IsUnsaved(group.Source))
            {
                if (const StoredRef stored = StoredObject(group.Source); stored && stored.Type == group.Importer)
                    edited = group.Importer->Value->Copy(stored.Object);
            }

            // Every file before any row that replaces its output, for the references to be followed in one pass
            std::vector<const Item*> extracted;

            for (const Item& item : group.Items)
            {
                made[item.Index] = CreateAsset(item.Path, item.Type, item.Text);
                if (made[item.Index])
                    extracted.push_back(&item);
            }

            if (extracted.empty())
                continue;

            // The files replace the outputs in the source's import settings, which is what makes the import leave them out from
            // now on, and what their ids follow
            const std::optional<nlohmann::ordered_json> stored = ReadStored(group.Source);
            entt::any settings = group.Importer->Value->Construct();

            if (!stored || !documents::ReadFields(group.Importer->Fields, *stored, settings.data(), Context(), group.SourcePath))
                continue;

            for (const Item* item : extracted)
                item->Kind->Remap(settings.data(), item->Name, made[item->Index], m_database);

            if (WriteStored(group.Source, documents::WriteFields(group.Importer->Fields, settings.data(), Context())))
                ImportOne(group.Source);

            if (edited)
            {
                for (const Item* item : extracted)
                    item->Kind->Remap(edited.data(), item->Name, made[item->Index], m_database);

                StoreFor(group.Importer->Key)->Insert(group.Source, std::move(edited));
                m_unsaved.insert(group.Source);
            }
        }

        return made;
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
        if (!info || !CanEdit(*info))
        {
            LOG_ERROR("[Assets] This asset can't be reimported");
            return false;
        }

        return ImportOne(id);
    }

    std::vector<AssetID> AssetManager::ReimportChanged()
    {
        SyncTypes();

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

            if (ImportOne(id))
                reimported.push_back(id);
        }

        return reimported;
    }

    StoredRef AssetManager::StoredObject(AssetID id) const
    {
        const AssetInfo* info = m_database.GetInfo(id);
        if (!info)
            return {};

        // A source's settings are kept by its importer, and an asset that is its own file is its own
        const AssetType type = info->Importer ? info->Importer : info->Type;
        const IAssetStore* store = StoreFor(type);
        const TypeRegistration* registration = m_types.Find(type);
        const entt::any object = store ? store->Find(id) : entt::any{};

        return object && registration ? StoredRef{ registration, object.data() } : StoredRef{};
    }

    MutableStoredRef AssetManager::EditStored(AssetID id)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        if (!info || !CanEdit(*info))
            return {};

        const AssetType type = info->Importer ? info->Importer : info->Type;
        IAssetStore* store = StoreFor(type);
        const TypeRegistration* registration = m_types.Find(type);
        entt::any found = store ? store->Find(id) : entt::any{};
        void* object = found.data();

        if (!object || !registration)
            return {};

        m_unsaved.insert(id);

        // Settings change nothing until they are applied
        if (!info->Importer)
            NoteEdited(info->Type, id);

        return { registration, object };
    }

    bool AssetManager::SaveOne(AssetID id)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        const StoredRef stored = StoredObject(id);

        if (!info || !CanEdit(*info) || !stored)
        {
            LOG_ERROR("[Assets] {} can't be saved", info ? info->Path : "This asset");
            return false;
        }

        // Kept, as saving a source's settings imports it again
        const bool imported = static_cast<bool>(info->Importer);

        if (!WriteStored(id, documents::WriteFields(stored.Type->Fields, stored.Object, Context())))
            return false;

        ForgetEdit(id);
        AcknowledgeFile(id);

        // What it imported as depends on its settings, which are in the meta, so they are applied by importing it again
        if (imported)
            ImportOne(id);

        return true;
    }

    bool AssetManager::Save(AssetID id)
    {
        return SaveOne(id);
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
