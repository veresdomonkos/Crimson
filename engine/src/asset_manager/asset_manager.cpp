#include "crimson/asset_manager/asset_manager.hpp"
#include <algorithm>
#include <array>
#include <system_error>
#include <utility>
#include "crimson/core/log.hpp"

#include <crimson/core/file_write.hpp>

namespace fs = std::filesystem;

namespace crimson
{
    AssetManager::AssetManager(GpuResourceManager& gpuResources, fs::path root, fs::path cacheFolder)
        : m_database(std::move(root)), m_loader(gpuResources, m_database, m_formats, std::move(cacheFolder))
    {
        RegisterNativeComponents(m_components);
        RegisterBuiltinAssetTypes(*this);

        m_database.AddEngineResources();
        const AssetScan scan = m_database.Scan();

        // For the project's files to stop needing the old names
        UpdateReferencesTo(m_database.RenamedEnginePaths());

        MakeCompanions(scan.Added);
    }

    bool AssetManager::AddType(AssetType type, std::span<const AssetType> uses, std::unique_ptr<AssetFormat> format)
    {
        if (!type)
        {
            LOG_ERROR("[Assets] Can't register a type with no name");
            return false;
        }

        if (std::ranges::find(m_types, type) != m_types.end())
        {
            LOG_ERROR("[Assets] {} is registered already", type.Name());
            return false;
        }

        for (const AssetType used : uses)
        {
            if (std::ranges::find(m_types, used) == m_types.end())
            {
                LOG_ERROR("[Assets] Can't register {}: the {} it uses isn't registered yet", type.Name(), used.Name());
                return false;
            }
        }

        if (!m_database.AddFileType(type, format->Extensions(), format->DefaultSettings()))
            return false;

        m_formats.Add(type, std::move(format));
        m_types.push_back(type);
        return true;
    }

    std::vector<AssetID> AssetManager::Refresh()
    {
        AssetScan scan = m_database.Scan();

        RemoveAssets(scan.Gone);
        UpdateReferencesTo(scan.Moved);
        MakeCompanions(scan.Added);
        return std::move(scan.Gone);
    }

    void AssetManager::MakeCompanions(std::span<const AssetID> sources)
    {
        for (const AssetID id : sources)
        {
            const AssetInfo* info = m_database.GetInfo(id);
            if (!info || info->ReadOnly)
                continue;

            // A type that doesn't load has no importer to say
            AssetStoreBase* store = m_loader.StoreOf(info->Type);
            if (!store)
                continue;

            // Copied, as making files adds assets, which can move the info, and the source refers to it
            const std::string sourcePath = info->Path;
            std::vector<AssetCompanion> companions = info->Companions;
            const size_t recorded = companions.size();

            const std::vector<CompanionFile> files = store->Importer().Companions(*m_database.Source(id), m_loader);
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
                    ApplySettingsPatches(contents.UsedSettings);
                }

                companions.push_back({ file.Name, companion });
            }

            if (companions.size() == recorded)
                continue;

            LOG_INFO("[Assets] {}: made {} companions, and linked {} that were there", sourcePath, made, companions.size() - recorded - made);
            m_database.SetCompanions(id, std::move(companions));
        }
    }

    void AssetManager::ApplySettingsPatches(std::span<const SettingsPatch> patches)
    {
        for (const SettingsPatch& patch : patches)
        {
            const AssetInfo* info = m_database.GetInfo(patch.Asset);
            if (!info || info->ReadOnly)
                continue;

            nlohmann::json merged = info->Settings;
            merged.merge_patch(patch.Settings);

            if (merged != info->Settings)
                Reimport(patch.Asset, std::move(merged));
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
        // The loaded users keep the data they were made with, which names the removed ones as their files do, so the
        // references survive as missing ones
        m_database.Remove(ids);
        m_loader.Forget(ids);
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

    bool AssetManager::Reimport(AssetID id, nlohmann::json settings)
    {
        const AssetInfo* info = m_database.GetInfo(id);
        if (!info || info->ReadOnly)
        {
            LOG_ERROR("[Assets] This asset can't be reimported");
            return false;
        }

        if (m_formats.Find(info->Type)->HoldsData())
        {
            LOG_ERROR("[Assets] {} is its own source, so there is nothing to import again", info->Path);
            return false;
        }

        if (!m_database.SetSettings(id, std::move(settings)))
            return false;

        const bool loaded = m_loader.Reimport(id);

        // What the file gained since, such as a material in an .mtl
        const std::array sources = { id };
        MakeCompanions(sources);
        return loaded;
    }
}
