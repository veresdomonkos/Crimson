#include "crimson/asset_manager/asset_loader.hpp"

#include <algorithm>
#include <iterator>
#include <ranges>
#include <utility>

#include "crimson/core/file_write.hpp"
#include "crimson/core/log.hpp"

namespace fs = std::filesystem;

namespace crimson
{
    AssetLoader::AssetLoader(GpuResourceManager& gpuResources, const AssetDatabase& database, const AssetFormats& formats, fs::path cacheFolder)
        : m_gpuResources(gpuResources), m_database(database), m_formats(formats), m_cache(std::move(cacheFolder), database.GetRoot())
    {
    }

    AssetLoader::~AssetLoader()
    {
        // Each type was registered after the ones it uses, so those go last
        for (const TypeRecord& record : std::views::reverse(m_types))
            record.Store->UnloadAll(m_gpuResources);

        for (const TypeRecord& record : m_types)
            record.Store->Importer().ReleaseShared(m_gpuResources);
    }

    bool AssetLoader::IsLoaded(AssetID id) const
    {
        const AssetInfo* info = m_database.GetInfo(id);
        const AssetStoreBase* store = info ? StoreOf(info->Type) : nullptr;
        return store && store->IsLoaded(id);
    }

    const AssetLoader::TypeRecord* AssetLoader::RecordOf(AssetType type) const
    {
        const auto it = std::ranges::find(m_types, type, &TypeRecord::Type);
        return it != m_types.end() ? &*it : nullptr;
    }

    AssetStoreBase* AssetLoader::StoreOf(AssetType type) const
    {
        const TypeRecord* record = RecordOf(type);
        return record ? record->Store.get() : nullptr;
    }

    ImportContext AssetLoader::Context(const AssetInfo& info)
    {
        return { m_gpuResources, CacheFor(info), m_database, *this };
    }

    void AssetLoader::LoadAll(std::span<const AssetID> ids)
    {
        for (const AssetID id : ids)
        {
            const AssetInfo* info = m_database.GetInfo(id);
            AssetStoreBase* store = info ? StoreOf(info->Type) : nullptr;

            if (store)
                store->Load(id, *this);
        }
    }

    void AssetLoader::Forget(std::span<const AssetID> ids)
    {
        // Before they are forgotten, as what uses them has to move off them first
        for (const AssetID id : ids)
            UpdateUsersOf(id, true, nullptr);

        for (const TypeRecord& record : std::views::reverse(m_types))
        {
            for (const AssetID id : ids)
                record.Store->Forget(id, m_gpuResources);
        }
    }

    void AssetLoader::UpdateUsersOf(AssetID used, bool removed, std::vector<AssetID>* replaced)
    {
        for (const TypeRecord& record : m_types)
        {
            // Collected first, as updating one can load others
            for (const AssetID user : record.Store->UsersOf(used))
            {
                if (record.Store->UpdateUser(user, used, removed, *this) && replaced)
                    replaced->push_back(user);
            }
        }
    }

    std::optional<std::string> AssetLoader::ReadSource(AssetID id) const
    {
        const std::optional<AssetSource> source = m_database.Source(id);
        if (!source)
            return std::nullopt;

        if (!WriteMissingIds(*source))
            return std::nullopt;

        return source->Read();
    }

    bool AssetLoader::WriteMissingIds(const AssetSource& source) const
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

    bool AssetLoader::Reimport(AssetID id)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        AssetStoreBase* store = info ? StoreOf(info->Type) : nullptr;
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

    std::vector<AssetID> AssetLoader::ReloadChanged()
    {
        std::vector<AssetID> changed;

        // One that was never loaded gets the new version when it is, so only the tried ones are looked at
        for (const TypeRecord& record : m_types)
        {
            if (!record.Store->Importer().ReloadsWhenChanged())
                continue;

            for (const AssetID id : record.Store->ChangedOnDisk())
            {
                const AssetInfo* info = m_database.GetInfo(id);
                if (info && !info->ReadOnly)
                    changed.push_back(id);
            }
        }

        // The same order every time, whatever order the stores keep them in
        std::ranges::sort(changed, {}, [&](AssetID id) -> const std::string& { return m_database.GetInfo(id)->Path; });

        std::vector<AssetID> reloaded;

        for (const AssetID id : changed)
            std::ranges::move(Reload(id), std::back_inserter(reloaded));

        return reloaded;
    }

    std::vector<AssetID> AssetLoader::Reload(AssetID id)
    {
        const AssetInfo& info = *m_database.GetInfo(id);

        std::vector<AssetID> replaced = { id };

        if (!StoreOf(info.Type)->Reload(id, *this, [&] { UpdateUsersOf(id, false, &replaced); }))
        {
            LOG_ERROR("[Assets] {} changed but doesn't load, so the last version that did stays", info.Path);
            return {};
        }

        LOG_INFO("[Assets] Reloaded {}", info.Path);
        return replaced;
    }
}
