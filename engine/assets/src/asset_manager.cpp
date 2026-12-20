#include "crimson/assets/asset_manager.hpp"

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
    static uint64_t ImportInputs(const AssetInfo& info, const TypeInfo& importer, const DocumentContext& context)
    {
        const ImporterFacet& facet = *ImporterOf(importer);
        uint64_t hash = Fnv1a(std::string_view(reinterpret_cast<const char*>(&facet.Version), sizeof(facet.Version)));
        const std::string_view tools = facet.Tools ? facet.Tools() : std::string_view();
        const std::string settings = info.Settings ? documents::WriteFields(importer.Fields, info.Settings.View(), context).dump() : std::string();

        for (const std::string_view part : { std::string_view(importer.Id), tools, std::string_view(settings) })
        {
            const uint64_t size = part.size();
            hash = Fnv1a(std::string_view(reinterpret_cast<const char*>(&size), sizeof(size)), hash);
            hash = Fnv1a(part, hash);
        }

        return hash;
    }

    AssetManager::AssetManager(const TypeRegistry& types, std::span<const EmbeddedFile> engineResources, fs::path root, fs::path cacheFolder)
        : m_types(types), m_database(types, std::move(root)), m_cache(std::move(cacheFolder))
    {
        m_database.AddEngineResources(engineResources);
        const AssetScan scan = m_database.Scan();

        // For the project's files to stop needing the old names
        UpdateReferencesTo(m_database.RenamedEnginePaths());

        const std::vector<AssetID> sources = ProjectSources();
        ImportStale(sources);

        // After, as the imports above store the entries their stamps use
        m_cache.Sweep(sources);
    }

    AssetStore* AssetManager::StoreFor(const TypeInfo& type) const
    {
        // A type that isn't registered has nothing that can be used, though its store is kept for it to come back to
        if (!m_types.Contains(type))
            return nullptr;

        const auto found = m_stores.find(&type);
        if (found != m_stores.end())
            return found->second.get();

        // Made by the type's own facet the first time it is needed, as a type can be registered after the manager
        if (const AssetFacet* asset = AssetOf(type))
            return m_stores.emplace(&type, asset->MakeStore()).first->second.get();

        return nullptr;
    }

    std::vector<AssetID> AssetManager::SyncTypes()
    {
        AssetDatabase::TypeSync sync = m_database.SyncTypes();

        // What a type or importer that was retired made goes. Its files wait for it to be back.
        for (const AssetInfo& info : sync.Dropped)
        {
            const auto erase = [this](const TypeInfo* type, AssetID id)
            {
                if (const auto store = m_stores.find(type); store != m_stores.end())
                    store->second->Erase(id);
            };

            erase(info.Type, info.Id);

            for (const ImportedOutput& output : info.Outputs)
                erase(output.Type, AssetID::FromName(info.Id, output.Name));

            m_records.erase(info.Id);
        }

        ImportStale(sync.Added);
        return std::move(sync.Added);
    }

    std::optional<fs::file_time_type> AssetManager::TimeOf(const fs::path& file)
    {
        std::error_code error;
        const fs::file_time_type time = fs::last_write_time(file, error);
        return error ? std::nullopt : std::optional(time);
    }

    bool AssetManager::IsChanged(const AssetRecord& record)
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
        if (record == m_records.end() || !record->second.Kept || !record->second.WasTried())
            return;

        auto& [file, time] = record->second.Files.front();
        time = TimeOf(file);
    }

    void AssetManager::RetargetRecord(AssetID id)
    {
        const auto record = m_records.find(id);
        if (record != m_records.end() && record->second.WasTried())
            record->second.Files.front().first = m_database.GetFilePath(id);
    }

    bool AssetManager::IsKept(AssetID id) const
    {
        const auto record = m_records.find(id);
        return record != m_records.end() && record->second.Kept;
    }

    bool AssetManager::IsUnsaved(AssetID id) const
    {
        const auto record = m_records.find(id);
        return record != m_records.end() && record->second.Unsaved;
    }

    bool AssetManager::HasUnsaved() const
    {
        return std::ranges::any_of(m_records, [](const auto& record) { return record.second.Unsaved; });
    }

    void AssetManager::ForgetEdit(AssetID id)
    {
        if (const auto record = m_records.find(id); record != m_records.end())
            record->second.Unsaved = false;
    }

    std::optional<nlohmann::ordered_json> AssetManager::ReadStored(AssetID id) const
    {
        const AssetInfo* info = m_database.GetInfo(id);
        if (!info)
            return std::nullopt;

        const EmbeddedFile* embedded = m_database.GetEmbedded(id);
        const std::optional<std::string> text = embedded ? std::optional(std::string(embedded->Text())) : ReadText(m_database.GetFilePath(id));

        return text ? ReadJsonObject(*text, info->Path) : std::nullopt;
    }

    bool AssetManager::WriteStored(AssetID id, const nlohmann::ordered_json& stored)
    {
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
        const TypeInfo* type = m_types.Listed(info.Type);
        const TypeInfo* importer = info.Importer ? m_types.Listed(info.Importer) : nullptr;
        AssetStore* store = type ? StoreFor(*type) : nullptr;

        if (!type || !store || (info.Importer && (!importer || !ImporterOf(*importer) || !importer->Value)))
        {
            LOG_ERROR("[Assets] {} can't be imported: its type isn't registered", info.Path);
            return false;
        }

        const fs::path file = m_database.GetFilePath(id);
        const bool existed = store->Contains(id);

        // Its own file as it is before the import, for a save during it to count as a change, and also when it fails, for
        // a failed one not to be tried again until a file changes
        AssetRecord& record = m_records[id];
        record.Kept = record.Kept || keep;
        record.Files.clear();
        record.Failed = false;

        if (!file.empty())
            record.Files.emplace_back(file, TimeOf(file));

        ImportOutputs outputs;
        bool imported = false;
        std::optional<ImportStamp> stamp;

        // What a source is read with is its settings, and what a data asset is, is its file
        std::optional<nlohmann::ordered_json> stored = importer ? std::nullopt : ReadStored(id);

        if (importer ? static_cast<bool>(info.Settings) : stored.has_value())
        {
            // What a data asset lacks to stay the same across imports is written into it, and an engine's never is
            if (stored && !info.ReadOnly && asset_references::FillMissing(type->Fields, *stored, Context(), info.Path))
            {
                if (WriteStored(id, *stored))
                    LOG_INFO("[Assets] Wrote the missing ids into {}", info.Path);

                // Not only when it works, as the file itself is fine
                AcknowledgeFile(id);
            }

            const AssetInfo& current = *m_database.GetInfo(id);
            const std::optional<ImportStamp> previous = CacheFor(info).FindStamp(id);
            ImportSource source(current, file, m_database.GetEmbedded(id), CacheFor(info), m_database, importer ? ImporterOf(*importer) : nullptr, previous ? &*previous : nullptr);

            if (importer)
                imported = ImporterOf(*importer)->Import(current.Settings.View(), source, outputs);
            else
                imported = AssetOf(*type)->Load(*stored, Context(), source, outputs);

            for (fs::path& other : source.OtherFiles())
            {
                const std::optional<fs::file_time_type> time = TimeOf(other);
                record.Files.emplace_back(std::move(other), time);
            }

            if (importer)
                stamp = source.Stamp(ImportInputs(*m_database.GetInfo(id), *importer, Context()));
        }

        std::optional<SubOutput>& main = outputs.GetMain();

        if (imported && (!main || main->Type() != info.Type))
        {
            LOG_ERROR("[Assets] {}'s import didn't make a {}", info.Path, info.Type->Name);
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
            if (!importer || !sub.Type() || !ImporterOf(*importer)->SubAssetOf(*sub.Type()))
            {
                LOG_ERROR("[Assets] {}'s import made '{}', which is a {} that its importer doesn't declare, so it is left out", info.Path, sub.Name, sub.Type() ? sub.Type()->Name : "value with no type");
                continue;
            }

            if (std::ranges::any_of(made, [&](const ImportedOutput& output) { return output.Name == sub.Name; }))
            {
                LOG_WARN("[Assets] {}'s import made two outputs named '{}', and only the first is kept", info.Path, sub.Name);
                continue;
            }

            made.push_back({ sub.Name, sub.Type() });
            values.push_back(&sub);
        }

        if (importer)
        {
            m_database.SetOutputs(id, made);

            // For the next run to know that it is imported as it is, and not import it again when it opens
            if (stamp)
                CacheFor(info).StoreStamp(id, *stamp);
        }

        // What it imports as changed, kept or not, and what it no longer makes is gone. Every import counts, so the first
        // Load of an asset that was imported as it is makes what follows its imports, like a preview, once more.
        LogImport(id, info.Type, AssetChangeKind::Changed);

        for (const ImportedOutput& output : made)
            LogImport(AssetID::FromName(id, output.Name), output.Type, AssetChangeKind::Changed);

        for (const ImportedOutput& output : info.Outputs)
        {
            if (std::ranges::find(made, output.Name, &ImportedOutput::Name) == made.end())
                LogImport(AssetID::FromName(id, output.Name), output.Type, AssetChangeKind::Removed);
        }

        if (!keep)
            return true;

        store->Insert(id, std::move(main->Value));
        ForgetEdit(id);

        // Each output is the sub-asset its name gives an id to
        std::vector<AssetID> kept;

        for (SubOutput* sub : values)
        {
            const AssetID subId = AssetID::FromName(id, sub->Name);
            AssetStore* subStore = StoreFor(*sub->Type());

            if (!subStore)
                continue;

            if (!subStore->Insert(subId, std::move(sub->Value)))
                continue;

            ForgetEdit(subId);
            kept.push_back(subId);
        }

        // What it made before and doesn't keep now, as it is gone
        for (const ImportedOutput& output : info.Outputs)
        {
            const AssetID subId = AssetID::FromName(id, output.Name);
            if (std::ranges::find(kept, subId) != kept.end())
                continue;

            if (AssetStore* goneStore = StoreFor(*output.Type))
                goneStore->Erase(subId);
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
            if (!info || info->ReadOnly || info->IsSubAsset() || !info->Importer || IsKept(id))
                continue;

            // Looked at again only once a file it read changed
            if (const auto checked = m_records.find(id); checked != m_records.end() && checked->second.WasTried() && !IsChanged(checked->second))
                continue;

            const TypeInfo* importer = m_types.Listed(info->Importer);
            if (!importer || !ImporterOf(*importer))
                continue;

            const fs::path file = m_database.GetFilePath(id);
            const fs::path folder = file.parent_path();
            const std::optional<ImportStamp> stamp = m_cache.FindStamp(id);

            // Stale when it ran with something else, or a file it read is not what it was
            const auto stale = [&]
            {
                if (!stamp || stamp->Inputs != ImportInputs(*info, *importer, Context()))
                    return true;

                const auto source = ReadFile(file);
                if (!source || stamp->SourceHash != Fnv1a(*source))
                    return true;

                return std::ranges::any_of(stamp->Dependencies, [&](const ImportDependency& dependency) { return dependency.CurrentHash(folder, m_database.EngineResources()) != dependency.Hash; });
            };

            if (stale())
            {
                ImportOne(id, false);
                continue;
            }

            // Imported as it is now, so what it makes is what its meta says
            AssetRecord& record = m_records[id];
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
        if (const auto tried = m_records.find(source); tried != m_records.end() && !tried->second.Kept && tried->second.WasTried() && tried->second.Failed && !IsChanged(tried->second))
            tried->second.Kept = true;

        if (!IsKept(source))
            ImportOne(source);

        // Importing can add and remove assets
        info = m_database.GetInfo(id);
        const AssetStore* store = info ? StoreFor(*info->Type) : nullptr;
        const ConstAnyPtr asset = store ? store->Find(id) : ConstAnyPtr();

        if (!asset)
            return false;

        ForEachReference(asset, [&](AssetID reference) { LoadWithReferences(reference, visited); });
        return true;
    }

    void AssetManager::ForEachReference(ConstAnyPtr value, const std::function<void(AssetID)>& visit) const
    {
        // Whatever it says it refers to, as the one place that knows is its type's fields
        const TypeInfo* type = value ? m_types.Listed(value.Type()) : nullptr;
        if (!type)
            return;

        const DocumentContext context = Context();

        for (const FieldInfo& field : type->Fields)
        {
            if (const AssetFieldFacet* facet = field.Facets.Find<AssetFieldFacet>(); facet && facet->ForEachReference)
                facet->ForEachReference(value, &context, visit);
        }
    }

    void AssetManager::LoadReferences(ConstAnyPtr value)
    {
        SyncTypes();

        std::unordered_set<AssetID> visited;
        ForEachReference(value, [&](AssetID reference) { LoadWithReferences(reference, visited); });
    }

    void AssetManager::Load(std::span<const AssetID> ids)
    {
        SyncTypes();

        std::unordered_set<AssetID> visited;
        for (const AssetID id : ids)
            LoadWithReferences(id, visited);
    }

    void AssetManager::RemoveAssets(std::span<const AssetID> ids)
    {
        // Before the database forgets them, as that is where their type is
        for (const AssetID id : ids)
        {
            if (const AssetInfo* info = m_database.GetInfo(id))
            {
                const auto erase = [this](const TypeInfo* type, AssetID asset)
                {
                    if (AssetStore* store = type ? StoreFor(*type) : nullptr)
                        store->Erase(asset);

                    LogImport(asset, type, AssetChangeKind::Removed);
                };

                erase(info->Type, id);

                for (const ImportedOutput& output : info->Outputs)
                    erase(output.Type, AssetID::FromName(id, output.Name));
            }

            m_records.erase(id);
        }

        m_database.Remove(ids);
    }

    void AssetManager::LogImport(AssetID id, const TypeInfo* type, AssetChangeKind kind)
    {
        if (type)
            m_imports[type].Record(id, kind);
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
            if (info->ReadOnly || info->Importer || info->IsSubAsset())
                continue;

            // Only a type whose file is the asset names assets in it
            const TypeInfo* type = m_types.Listed(info->Type);
            if (!type || !AssetOf(*type) || !AssetOf(*type)->IsData())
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

    AssetID AssetManager::CreateAsset(std::string_view path, const TypeInfo& type, std::string_view text)
    {
        const AssetID id = m_database.CreateFile(path, type, text);
        if (id)
            ImportOne(id);

        return id;
    }

    AssetID AssetManager::CreateNew(const TypeInfo& type, std::string_view path)
    {
        SyncTypes();

        const AssetFacet* asset = m_types.Contains(type) ? AssetOf(type) : nullptr;
        std::optional<std::string> text;
        bool creatable = false;

        if (asset && asset->NewFile)
        {
            creatable = true;
            text = asset->NewFile(*this);
        }
        else
        {
            // An imported type is made by the new source its importer starts with
            for (const TypeInfo& importer : Importers(m_types))
            {
                if (ImporterOf(importer)->Main == &type && ImporterOf(importer)->NewFile)
                {
                    creatable = true;
                    text = ImporterOf(importer)->NewFile();
                    break;
                }
            }
        }

        if (!creatable)
        {
            LOG_ERROR("[Assets] A {} can't be made new", type.Name);
            return {};
        }

        return text ? CreateAsset(path, type, *text) : AssetID{};
    }

    std::vector<const TypeInfo*> AssetManager::CreatableTypes() const
    {
        std::vector<const TypeInfo*> types;

        for (const TypeInfo& type : AssetTypes(m_types))
        {
            bool creatable = static_cast<bool>(AssetOf(type)->NewFile);

            for (const TypeInfo& importer : Importers(m_types))
                creatable = creatable || (ImporterOf(importer)->Main == &type && ImporterOf(importer)->NewFile);

            if (creatable)
                types.push_back(&type);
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
            const TypeInfo* Type;
            std::string Name;
            std::string Path;
            const TypeInfo* Registration;
            const SubAssetKind* Kind;
            std::string Text;
        };

        struct Group
        {
            AssetID Source;
            std::string SourcePath;
            const TypeInfo* Importer;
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

            const TypeInfo* type = m_types.Listed(info->Type);
            const TypeInfo* importer = m_types.Listed(source->Importer);
            const SubAssetKind* kind = importer && ImporterOf(*importer) ? ImporterOf(*importer)->SubAssetOf(*info->Type) : nullptr;

            if (source->ReadOnly || !type || !IsDataAsset(*type) || !kind || !kind->Remap || !importer->Value)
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
            if (!IsKept(group.Source))
                ImportOne(group.Source);

            std::erase_if(group.Items, [&](Item& item)
            {
                const AssetStore* store = StoreFor(*item.Type);
                const ConstAnyPtr object = store ? store->Find(item.SubAsset) : ConstAnyPtr();

                if (!object)
                {
                    LOG_ERROR("[Assets] {}#{} doesn't import, so it can't be extracted", group.SourcePath, item.Name);
                    return true;
                }

                item.Text = documents::Dump(documents::WriteFields(item.Registration->Fields, object, Context()));
                return false;
            });

            // Every file before any row that points at one
            std::vector<const Item*> extracted;

            for (const Item& item : group.Items)
            {
                made[item.Index] = CreateAsset(item.Path, *item.Type, item.Text);
                if (made[item.Index])
                    extracted.push_back(&item);
            }

            if (extracted.empty())
                continue;

            // The files are what the source's import settings hand out for the outputs from now on. The sub-assets stay.
            AnyValue settings = m_database.GetInfo(group.Source)->Settings;
            if (!settings)
                continue;

            settings.Patch([&](MutAnyPtr target)
            {
                for (const Item* item : extracted)
                    item->Kind->Remap(target, item->Name, made[item->Index], m_database);
            });

            if (m_database.SetSettings(group.Source, std::move(settings)))
                ImportOne(group.Source);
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
        if (!Writable(id))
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
            if (info && record.Kept && !info->ReadOnly && IsChanged(record))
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

    ConstAnyPtr AssetManager::Find(AssetID id) const
    {
        const AssetInfo* info = m_database.GetInfo(id);
        const TypeInfo* type = info ? m_types.Listed(info->Type) : nullptr;
        const AssetStore* store = type ? StoreFor(*type) : nullptr;

        return store ? store->Find(id) : ConstAnyPtr();
    }

    ConstAnyPtr AssetManager::FindSettings(AssetID id) const
    {
        const AssetInfo* info = m_database.GetInfo(id);
        return info ? info->Settings.View() : ConstAnyPtr();
    }

    bool AssetManager::Writable(AssetID id) const
    {
        const AssetInfo* info = m_database.GetInfo(id);
        return info && !info->ReadOnly && !info->IsSubAsset();
    }

    bool AssetManager::CanPatch(AssetID id) const
    {
        const AssetInfo* info = m_database.GetInfo(id);
        const TypeInfo* type = info ? m_types.Listed(info->Type) : nullptr;

        // Only what is copied and compared whole is patched, as undo keeps the value from before
        return Writable(id) && !info->Importer && type && type->Value && Find(id);
    }

    bool AssetManager::CanSave(AssetID id) const
    {
        const AssetInfo* info = m_database.GetInfo(id);
        return Writable(id) && !info->Importer;
    }

    bool AssetManager::CanPatchSettings(AssetID id) const
    {
        const AssetInfo* info = m_database.GetInfo(id);
        const TypeInfo* importer = info ? m_types.Listed(info->Importer) : nullptr;

        return Writable(id) && importer && importer->Value && info->Settings;
    }

    bool AssetManager::Patch(AssetID id, const std::function<void(MutAnyPtr asset)>& change)
    {
        if (!CanPatch(id))
            return false;

        if (m_observer)
            m_observer->BeforePatch(id);

        const AssetInfo& info = *m_database.GetInfo(id);
        StoreFor(*m_types.Listed(info.Type))->Patch(id, change);
        m_records[id].Unsaved = true;
        return true;
    }

    bool AssetManager::PatchSettings(AssetID source, const std::function<void(MutAnyPtr settings)>& change)
    {
        if (!CanPatchSettings(source))
            return false;

        if (m_observer)
            m_observer->BeforePatchSettings(source);

        const AssetInfo& info = *m_database.GetInfo(source);
        const ValueHooks& value = *info.Importer->Value;

        AnyValue settings = info.Settings;
        settings.Patch(change);

        if (value.Equal(settings.View(), info.Settings.View()))
            return true;

        if (!m_database.SetSettings(source, std::move(settings)))
            return false;

        // What it imported as depends on its settings, and so can what it makes besides
        return ImportOne(source, IsKept(source));
    }

    bool AssetManager::WriteSaved(AssetID id, ConstAnyPtr asset)
    {
        if (!WriteStored(id, documents::WriteFields(asset.Type()->Fields, asset, Context())))
            return false;

        ForgetEdit(id);
        AcknowledgeFile(id);
        return true;
    }

    bool AssetManager::SaveOne(AssetID id)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        const ConstAnyPtr asset = Find(id);

        if (!CanSave(id) || !asset)
        {
            LOG_ERROR("[Assets] {} can't be saved", info ? info->Path : "This asset");
            return false;
        }

        return WriteSaved(id, asset);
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
        std::vector<AssetID> unsaved;

        for (const auto& [id, record] : m_records)
        {
            if (record.Unsaved)
                unsaved.push_back(id);
        }

        // The same order every time
        std::ranges::sort(unsaved, {}, [this](AssetID id) -> const std::string& { return m_database.GetInfo(id)->Path; });
        return unsaved;
    }
}
