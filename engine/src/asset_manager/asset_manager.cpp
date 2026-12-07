#include "crimson/asset_manager/asset_manager.hpp"
#include <algorithm>
#include <array>
#include <iterator>
#include <ranges>
#include <utility>
#include "crimson/core/log.hpp"

#include <crimson/core/file_write.hpp>

namespace fs = std::filesystem;

namespace crimson
{
    AssetManager::AssetManager(GpuResourceManager& gpuResources, fs::path root, fs::path cacheFolder)
        : m_gpuResources(gpuResources), m_database(std::move(root)), m_cache(std::move(cacheFolder), m_database.GetRoot())
    {
        RegisterNativeComponents(m_components);
        RegisterBuiltinAssetTypes(*this);

        m_database.AddEngineResources();
        m_database.Scan();

        // For the project's files to stop needing the old names
        UpdateReferencesTo(m_database.RenamedEnginePaths());
    }

    AssetManager::~AssetManager()
    {
        // Each type was registered after the ones it uses, so those go last
        for (const TypeRecord& record : std::views::reverse(m_types))
        {
            if (record.Store)
                record.Store->UnloadAll(m_gpuResources);
        }

        for (const TypeRecord& record : m_types)
        {
            if (record.Importer)
                record.Importer->ReleaseShared(m_gpuResources);
        }
    }

    bool AssetManager::AddType(AssetType type, std::span<const AssetType> uses, std::unique_ptr<AssetFormat> format, std::unique_ptr<AssetImporterBase> importer, std::unique_ptr<AssetStoreBase> store)
    {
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

        for (const AssetType used : uses)
        {
            if (!RecordOf(used))
            {
                LOG_ERROR("[Assets] Can't register {}: the {} it uses isn't registered yet", type.Name(), used.Name());
                return false;
            }
        }

        if (importer && importer->Type() != type)
        {
            LOG_ERROR("[Assets] Can't register {}: its importer is for {}", type.Name(), importer->Type().Name());
            return false;
        }

        if (!m_database.AddFileType(type, format->Extensions(), format->DefaultSettings()))
            return false;

        m_formats.Add(type, std::move(format));
        m_types.push_back({ .Type = type, .Importer = std::move(importer), .Store = std::move(store) });
        return true;
    }

    bool AssetManager::IsLoaded(AssetID id) const
    {
        const AssetInfo* info = m_database.GetInfo(id);
        const AssetStoreBase* store = info ? StoreOf(info->Type) : nullptr;
        return store && store->IsLoaded(id);
    }

    const AssetManager::TypeRecord* AssetManager::RecordOf(AssetType type) const
    {
        const auto it = std::ranges::find(m_types, type, &TypeRecord::Type);
        return it != m_types.end() ? &*it : nullptr;
    }

    AssetStoreBase* AssetManager::StoreOf(AssetType type) const
    {
        const TypeRecord* record = RecordOf(type);
        return record ? record->Store.get() : nullptr;
    }

    std::vector<AssetType> AssetManager::Types() const
    {
        std::vector<AssetType> types;
        types.reserve(m_types.size());

        for (const TypeRecord& record : m_types)
            types.push_back(record.Type);

        return types;
    }

    std::vector<AssetID> AssetManager::Refresh()
    {
        AssetScan scan = m_database.Scan();

        RemoveAssets(scan.Gone);
        UpdateReferencesTo(scan.Moved);
        return std::move(scan.Gone);
    }

    void AssetManager::UpdateReferencesTo(const std::unordered_map<std::string, AssetID>& moved)
    {
        if (moved.empty())
            return;

        for (const AssetInfo* info : m_database.ListAll())
        {
            if (info->ReadOnly)
                continue;

            // Only a type that has references reads its file
            const ReferenceWalk* walk = m_formats.Find(info->Type)->References();
            if (!walk)
                continue;

            const AssetSource source = *m_database.Source(info->Id);

            const std::optional<std::string> text = source.Read();
            const std::optional<std::string> updated = text ? asset_references::UpdateMoved(*walk, *text, moved, m_database) : std::nullopt;
            if (!updated)
                continue;

            if (!WriteFileSafely(source.File, *updated))
                LOG_ERROR("[Assets] Can't write {}", info->Path);
            else
                LOG_INFO("[Assets] Updated the references in {}", info->Path);
        }
    }

    void AssetManager::RemoveAssets(std::span<const AssetID> ids)
    {
        std::vector<std::pair<AssetID, AssetType>> removed;

        // What the users say names the removed ones as their files do, which is lost once those are gone
        for (const AssetID id : ids)
        {
            for (const TypeRecord& record : m_types)
            {
                if (!record.Store)
                    continue;

                for (const AssetID user : record.Store->UsersOf(id))
                {
                    if (const std::optional<AssetSource> source = m_database.Source(user))
                        record.Store->ReadData(user, *source, m_formats, m_database);
                }
            }
        }

        for (const AssetID id : ids)
        {
            if (const AssetInfo* info = m_database.GetInfo(id))
                removed.emplace_back(id, info->Type);
        }

        m_database.Remove(ids);

        // Before they are forgotten, as what uses them has to move off them first
        for (const auto& [id, type] : removed)
            UpdateUsersOf(id, true, nullptr);

        for (const TypeRecord& record : std::views::reverse(m_types))
        {
            if (!record.Store)
                continue;

            for (const auto& [id, removedType] : removed)
            {
                if (removedType == record.Type)
                    record.Store->Forget(id, m_gpuResources);
            }
        }
    }

    void AssetManager::UpdateUsersOf(AssetID used, bool removed, std::vector<AssetID>* replaced)
    {
        for (const TypeRecord& record : m_types)
        {
            if (!record.Store)
                continue;

            // Collected first, as updating one can load others
            for (const AssetID user : record.Store->UsersOf(used))
            {
                const AssetInfo* info = m_database.GetInfo(user);
                if (!info)
                    continue;

                ImportContext ctx{ m_gpuResources, *this, CacheFor(*info) };

                if (record.Store->UpdateUser(user, used, removed, *m_database.Source(user), ctx) && replaced)
                    replaced->push_back(user);
            }
        }
    }

    AssetID AssetManager::CreateFile(std::string_view path, AssetType type, std::optional<std::string> contents)
    {
        if (!m_database.CanCreate(path, type))
            return {};

        if (!contents)
            contents = NewFileContents(path, type);

        if (!contents)
        {
            LOG_ERROR("[Assets] A {} can't be made without contents", type.Name());
            return {};
        }

        return m_database.CreateFile(path, type, *contents);
    }

    std::optional<std::string> AssetManager::NewFileContents(std::string_view path, AssetType type) const
    {
        const AssetFormat* format = m_formats.Find(type);
        if (!format)
            return std::nullopt;

        const ReferenceWalk* walk = format->References();

        // The format knows no sources, so what a new file is made from is read here, with its references resolved for
        // the new file to keep them
        nlohmann::ordered_json templateFile;
        ResolvedRefs refs;
        if (const std::string_view templatePath = format->NewFileTemplate(); !templatePath.empty())
        {
            const std::optional<AssetSource> source = m_database.Source(m_database.FindId(templatePath));
            const std::optional<std::string> text = source ? source->Read() : std::nullopt;
            std::optional<nlohmann::ordered_json> file = text ? ReadJsonObject(*text, templatePath) : std::nullopt;
            if (!file)
            {
                LOG_ERROR("[Assets] Can't read {}, which a new {} is made from", templatePath, type.Name());
                return std::nullopt;
            }

            templateFile = std::move(*file);
            if (walk)
                refs = asset_references::Resolve(*walk, templateFile, m_database, templatePath);
        }

        std::optional<std::string> contents = format->NewFile(templateFile, refs);
        if (!walk || !contents)
            return contents;

        // A reference the format wrote bare gets its path, and one it wrote as only a path its guid
        if (std::optional<nlohmann::ordered_json> file = ReadJsonObject(*contents, path))
        {
            asset_references::Expand(*walk, *file, m_database);
            contents = walk->Dump(*file);
        }

        if (std::optional<std::string> filled = asset_references::FillMissing(*walk, *contents, m_database, path))
            contents = std::move(filled);

        return contents;
    }

    bool AssetManager::Rename(AssetID id, std::string_view newPath)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        const std::string oldPath = info ? info->Path : std::string();

        if (!m_database.Rename(id, newPath))
            return false;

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

    std::optional<std::string> AssetManager::ReadSource(AssetID id) const
    {
        const std::optional<AssetSource> source = m_database.Source(id);
        if (!source)
            return std::nullopt;

        if (!WriteMissingIds(*source))
            return std::nullopt;

        return source->Read();
    }

    bool AssetManager::WriteMissingIds(const AssetSource& source) const
    {
        if (source.Info.ReadOnly)
            return true;

        // Only a type that has references reads its file
        const ReferenceWalk* walk = m_formats.Find(source.Info.Type)->References();
        if (!walk)
            return true;

        const std::optional<std::string> text = source.Read();
        const std::optional<std::string> filled = text ? asset_references::FillMissing(*walk, *text, m_database, source.Info.Path) : std::nullopt;
        if (!filled)
            return true;

        if (!WriteFileSafely(source.File, *filled))
        {
            LOG_ERROR("[Assets] Can't write the missing ids into {}", source.Info.Path);
            return false;
        }

        LOG_INFO("[Assets] Wrote the missing ids into {}", source.Info.Path);
        return true;
    }

    bool AssetManager::Reimport(AssetID id, nlohmann::json settings)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        if (!info || info->ReadOnly)
        {
            LOG_ERROR("[Assets] This asset can't be reimported");
            return false;
        }

        if (!m_database.SetSettings(id, std::move(settings)))
            return false;

        AssetStoreBase* store = StoreOf(info->Type);
        if (!store)
            return true;

        // Not in use yet, so the next load picks the settings up
        if (!store->IsLoaded(id))
        {
            store->Retry(id);
            return true;
        }

        return !Reload(id).empty();
    }

    std::vector<AssetID> AssetManager::ReloadChanged()
    {
        std::vector<AssetID> changed;

        // One that was never loaded gets the new version when it is
        for (const AssetInfo* info : m_database.ListAll())
        {
            const TypeRecord* record = RecordOf(info->Type);

            if (!info->ReadOnly && record->Importer && record->Importer->ReloadsWhenChanged() && record->Store && record->Store->HasChangedOnDisk(info->Id))
                changed.push_back(info->Id);
        }

        std::vector<AssetID> reloaded;

        for (const AssetID id : changed)
            std::ranges::move(Reload(id), std::back_inserter(reloaded));

        return reloaded;
    }

    std::vector<AssetID> AssetManager::Reload(AssetID id)
    {
        const AssetInfo& info = *m_database.GetInfo(id);
        ImportContext ctx{ m_gpuResources, *this, CacheFor(info) };

        std::vector<AssetID> replaced = { id };

        if (!StoreOf(info.Type)->Reload(id, *m_database.Source(id), ctx, [&] { UpdateUsersOf(id, false, &replaced); }))
        {
            LOG_ERROR("[Assets] {} changed but doesn't load, so the last version that did stays", info.Path);
            return {};
        }

        ++m_reloads;
        LOG_INFO("[Assets] Reloaded {}", info.Path);
        return replaced;
    }
}
