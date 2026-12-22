#include "crimson/assets/asset_database.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>
#include "crimson/assets/asset_builder.hpp"
#include "crimson/assets/meta_file.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_registry.hpp"

#include "engine_renames.hpp"
#include <crimson/core/file_write.hpp>

namespace fs = std::filesystem;

namespace crimson
{
    constexpr std::string_view kEnginePathPrefix = "engine/";

    // An engine resource has no meta to store an id in, and scenes must find it again in any project.
    static AssetID EngineResourceId(std::string_view path)
    {
        return AssetID::FromName(kAssetPathNamespace, path);
    }

    static std::string NormalizeExt(const fs::path& p)
    {
        std::string e = p.extension().string();
        std::ranges::transform(e, e.begin(),[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return e;
    }

    static bool IsUsableAssetPath(std::string_view path)
    {
        const fs::path parsed(path);

        if (path.empty() || parsed.is_absolute() || !parsed.has_filename() || path.starts_with(kEnginePathPrefix))
            return false;

        return std::ranges::none_of(parsed, [](const fs::path& part) { return part == ".."; });
    }

    // Whether the asset is a part of an import, which says so in the log, as nothing can be done to one
    static bool RefuseSubAsset(const AssetInfo& info, std::string_view action)
    {
        if (!info.IsSubAsset())
            return false;

        LOG_ERROR("[Assets] {} can't be {}, as it is part of its source", info.Path, action);
        return true;
    }

    AssetDatabase::AssetDatabase(const TypeRegistry& types, fs::path root)
        : m_types(types), m_root(fs::absolute(std::move(root)).lexically_normal())
    {
    }

    const AssetDatabase::FileType* AssetDatabase::FileTypeOf(const std::string& extension) const
    {
        if (m_fileTypesVersion != m_types.Version())
        {
            m_fileTypes.clear();
            m_fileTypesVersion = m_types.Version();

            // The first to claim an extension has it, and a later one is refused
            const auto claim = [&](const TypeInfo& type, const std::vector<std::string>& extensions, const TypeInfo* main, const TypeInfo* importer)
            {
                for (const std::string& claimed : extensions)
                {
                    if (const auto taken = m_fileTypes.find(claimed); taken != m_fileTypes.end())
                    {
                        LOG_ERROR("[Assets] Can't register {}: {} files have a format already", type.Name, claimed);
                        continue;
                    }

                    m_fileTypes[claimed] = FileType{ .Type = main, .Importer = importer };
                }
            };

            for (const TypeInfo& type : AssetTypes(m_types))
            {
                if (IsDataAsset(type))
                    claim(type, { AssetOf(type)->Extension }, &type, nullptr);
            }

            for (const TypeInfo& type : Importers(m_types))
            {
                const ImporterInfo& importer = *ImporterOf(type);

                if (!m_types.Listed(importer.Main) || !type.Object.Clone)
                {
                    LOG_ERROR("[Assets] {} can't be used: it needs to produce a registered asset, and to be copyable", type.Name);
                    continue;
                }

                claim(type, importer.Extensions, importer.Main, &type);
            }
        }

        const auto found = m_fileTypes.find(extension);
        return found != m_fileTypes.end() ? &found->second : nullptr;
    }

    AssetDatabase::TypeSync AssetDatabase::SyncTypes()
    {
        TypeSync sync;

        if (m_syncedVersion == m_types.Version())
            return sync;

        m_syncedVersion = m_types.Version();

        // What was read by a type or importer that is gone isn't an asset until it is back, as its file can still be there
        std::vector<AssetID> dropped;

        for (const auto& [id, record] : m_assets)
        {
            if (record.Info.ReadOnly || record.Info.IsSubAsset())
                continue;

            const FileType* fileType = FileTypeOf(NormalizeExt(fs::path(record.Info.Path)));
            if (!fileType || fileType->Type != record.Info.Type || fileType->Importer != record.Info.Importer)
                dropped.push_back(id);
        }

        for (const AssetID id : dropped)
        {
            const AssetInfo info = m_assets.at(id).Info;
            sync.Dropped.push_back(info);

            // Its sub-assets are dropped by Remove, which also keeps the references to it for when it is back
            const std::array one = { id };
            Remove(one);

            m_unimported.insert((m_root / fs::path(info.Path)).string());
        }

        // The files that were waiting for an importer, which only the ones of the new types are made assets
        const std::vector<std::string> waiting(m_unimported.begin(), m_unimported.end());
        std::unordered_set<AssetID> seen;

        for (const std::string& file : waiting)
        {
            const fs::path path(file);
            if (!FileTypeOf(NormalizeExt(path)))
                continue;

            RegisterFile(path, seen);

            if (const AssetID id = FindId(fs::relative(path, m_root).generic_string()))
                sync.Added.push_back(id);
        }

        ReadSettings();

        if (!sync.Added.empty() || !sync.Dropped.empty())
            ++m_version;

        return sync;
    }

    void AssetDatabase::AddEngineResources(std::span<const EmbeddedFile> files)
    {
        m_engineResources = files;

        for (const EmbeddedFile& file : files)
        {
            // Shader includes have no file type, the shader compiler finds those itself
            const FileType* fileType = FileTypeOf(NormalizeExt(file.Path));
            if (!fileType)
                continue;

            AssetInfo info;
            info.Path = std::string(kEnginePathPrefix) + std::string(file.Path);
            info.Id = EngineResourceId(info.Path);
            info.Type = fileType->Type;
            info.Importer = fileType->Importer;
            info.Settings = DefaultSettings(*fileType);
            info.ReadOnly = true;

            const AssetID id = info.Id;
            m_idsByPath[info.Path] = id;
            m_assets.emplace(id, Record{ .Info = std::move(info), .Embedded = &file });
        }

        const auto exists = [this](std::string_view path) { return m_idsByPath.contains(std::string(path)); };

        for (const auto& [oldPath, newPath] : kRenamedEngineAssets)
        {
            const std::string_view now = FollowRenames(kRenamedEngineAssets, newPath, exists);
            if (now.empty())
            {
                LOG_ERROR("[Assets] {} was renamed to {}, which doesn't exist", oldPath, newPath);
                continue;
            }

            const AssetID id = m_idsByPath.at(std::string(now));

            m_renamedPaths.emplace(oldPath, id);
            m_renamedIds.emplace(EngineResourceId(oldPath), id);
        }
    }

    AssetScan AssetDatabase::Scan()
    {
        std::unordered_map<std::string, AssetID> before;

        for (const auto& [id, record] : m_assets)
            if (!record.Info.ReadOnly && !record.Info.IsSubAsset())
                before.emplace(record.Info.Path, id);

        AssetScan scan;

        std::unordered_set<AssetID> seen;
        ScanFolder(seen, scan.Added);
        scan.Again = std::exchange(m_scanAgain, false);
        ReadSettings();

        for (const auto& [id, record] : m_assets)
            if (!record.Info.ReadOnly && !record.Info.IsSubAsset() && !seen.contains(id))
                scan.Gone.push_back(id);

        // Only now, as a file moved with its folder doesn't know where it is until the scan has been past it
        for (const auto& [path, id] : before)
        {
            const AssetInfo* info = GetInfo(id);
            if (info && info->Path != path)
                scan.Moved.emplace(path, id);
        }

        ++m_version;
        return scan;
    }

    void AssetDatabase::ScanFolder(std::unordered_set<AssetID>& seen, std::vector<AssetID>& added)
    {
        LOG_INFO("[Assets] Scanning {}", m_root.string());

        // Every file is looked at again, so the ones that still have no importer are found again
        m_unimported.clear();

        // An unreadable folder must not take the editor down, so errors are checked instead of thrown
        std::error_code error;
        fs::recursive_directory_iterator it(m_root, fs::directory_options::skip_permission_denied, error);

        if (error)
        {
            LOG_WARN("[Assets] Can't read {}: {}", m_root.string(), error.message());
            return;
        }

        for (const fs::recursive_directory_iterator end; it != end; it.increment(error))
        {
            if (error)
            {
                LOG_WARN("[Assets] Stopped scanning {}: {}", m_root.string(), error.message());
                break;
            }

            if (!it->is_regular_file(error))
                continue;

            if (const AssetID id = RegisterFile(it->path(), seen))
                added.push_back(id);
        }

        LOG_INFO("[Assets] Scan done: {} assets", m_assets.size());
    }

    AssetID AssetDatabase::RegisterFile(const fs::path& file, std::unordered_set<AssetID>& seen)
    {
        const std::string extension = NormalizeExt(file);
        if (extension == ".meta" || extension == ".saving" || extension == ".hlsli")
            return {};

        std::string path = fs::relative(file, m_root).generic_string();

        if (path.starts_with(kEnginePathPrefix))
        {
            LOG_WARN("[Assets] Skipped {}: the engine/ folder is reserved for the engine's own assets", path);
            return {};
        }

        const FileType* fileType = FileTypeOf(extension);
        if (!fileType)
        {
            // Kept, for an importer that is registered later to find it
            if (m_unimported.insert(file.string()).second)
                LOG_WARN("[Assets] No importer for {} yet, so it isn't imported", path);

            return {};
        }

        const fs::path metaPath = meta::PathFor(file);
        std::optional<meta::MetaFile> existing = meta::Read(metaPath, *fileType->Type, m_types);

        // Already known from an earlier scan. If only its meta is gone, it keeps the id it has.
        if (const AssetID known = FindId(path); known && (!existing || existing->Info.Id == known))
        {
            if (!existing)
                WriteMeta(m_assets.at(known).Info);

            seen.insert(known);
            return {};
        }

        bool duplicate = false;

        if (existing)
        {
            if (const auto other = m_assets.find(existing->Info.Id); other != m_assets.end())
            {
                std::error_code error;
                const bool originalStillThere = !other->second.Info.ReadOnly && fs::exists(m_root / fs::path(other->second.Info.Path), error);

                // Moved along with its meta, so nothing using it notices
                if (!originalStillThere && !other->second.Info.ReadOnly)
                {
                    // With an extension that is read as something else it is another asset, which can only have the id once
                    // what it was is removed
                    if (other->second.Info.Type != fileType->Type || other->second.Info.Importer != fileType->Importer)
                    {
                        m_scanAgain = true;
                        return {};
                    }

                    m_idsByPath.erase(other->second.Info.Path);
                    other->second.Info.Path = path;
                    RebuildOutputs(other->second.Info, other->second.Info.Outputs);
                    m_idsByPath[path] = existing->Info.Id;
                    seen.insert(existing->Info.Id);
                    return {};
                }

                // A file copied along with its meta would otherwise replace the original's entry
                duplicate = true;
            }
        }

        AssetInfo info;

        if (duplicate)
            LOG_WARN("[Assets] {} has the same id as {}, giving it a new one", path, m_assets.at(existing->Info.Id).Info.Path);

        // The settings of a meta are read once the scan is done, and until then are what the meta says
        nlohmann::json settings = nlohmann::json::object();

        if (existing)
        {
            info = std::move(existing->Info);
            settings = std::move(existing->Settings);
        }
        else
        {
            info.Settings = DefaultSettings(*fileType);
        }

        info.Type = fileType->Type;
        info.Importer = fileType->Importer;
        info.Path = std::move(path);

        const bool isNew = !existing || duplicate;

        if (isNew)
        {
            info.Id = AssetID::Generate();
            // A copy imports outputs of its own, not the original's
            info.Outputs.clear();

            if (existing)
                WriteMeta(info, settings);
            else
                WriteMeta(info);
        }

        LOG_INFO("[Assets] {} [{}] id={}", info.Path, info.Type->Name, info.Id.ToString());

        m_idsByPath[info.Path] = info.Id;
        const AssetID id = info.Id;
        const bool read = static_cast<bool>(existing);
        const auto added = m_assets.emplace(id, Record{ .Info = std::move(info) });
        RebuildOutputs(added.first->second.Info, {});
        seen.insert(id);

        if (read && added.first->second.Info.Importer)
            m_unreadSettings.emplace_back(id, std::move(settings));

        return isNew ? id : AssetID{};
    }

    AnyValue AssetDatabase::DefaultSettings(const FileType& fileType) const
    {
        return fileType.Importer ? AnyValue::New(*fileType.Importer) : AnyValue();
    }

    void AssetDatabase::WriteMeta(const AssetInfo& info) const
    {
        // Settings that couldn't be read are what the meta still says, which writing the defaults over would lose
        if (info.Importer && !info.Settings)
            return;

        const nlohmann::json settings = info.Importer ? nlohmann::json(documents::Write(info.Settings.View(), *this)) : nlohmann::json::object();
        WriteMeta(info, settings);
    }

    void AssetDatabase::WriteMeta(const AssetInfo& info, const nlohmann::json& settings) const
    {
        if (!meta::Write(meta::PathFor(m_root / fs::path(info.Path)), info, settings))
            LOG_ERROR("[Assets] Failed to write the meta file of {}", info.Path);
    }

    void AssetDatabase::ReadSettings()
    {
        for (auto& [id, written] : std::exchange(m_unreadSettings, {}))
        {
            const auto found = m_assets.find(id);
            const TypeInfo* importer = found != m_assets.end() ? m_types.Listed(found->second.Info.Importer) : nullptr;
            if (!importer)
                continue;

            AssetInfo& info = found->second.Info;
            nlohmann::ordered_json file(written);
            const std::string name = meta::PathFor(info.Path).generic_string();

            // What it lacks to stay the same across imports is written into it
            if (asset_references::FillMissing(*importer, file, *this, name))
            {
                written = nlohmann::json(file);
                WriteMeta(info, written);
                LOG_INFO("[Assets] Wrote the missing ids into the meta of {}", info.Path);
            }

            AnyValue settings = AnyValue::New(*importer);
            bool read = false;
            settings.Patch([&](MutAnyPtr target) { read = documents::Read(file, target, *this, name); });

            // Left empty for an import to fail on, as it can't go on with settings it can't read
            if (read)
                info.Settings = std::move(settings);
        }
    }

    void AssetDatabase::Remove(std::span<const AssetID> ids)
    {
        bool removed = false;

        for (const AssetID id : ids)
        {
            const auto it = m_assets.find(id);
            if (it == m_assets.end())
                continue;

            RememberMissing(id, { .Path = it->second.Info.Path, .Type = it->second.Info.Type });

            // What the source made goes with it, and stays known as missing too
            for (const ImportedOutput& output : it->second.Info.Outputs)
            {
                const AssetID sub = AssetID::FromName(id, output.Name);
                if (GetInfo(sub))
                    RememberMissing(sub, { .Path = it->second.Info.Path + "#" + output.Name, .Type = output.Type });
            }

            EraseOutputs(id, it->second.Info.Outputs);

            m_idsByPath.erase(it->second.Info.Path);
            m_assets.erase(it);
            removed = true;
        }

        if (removed)
            ++m_version;
    }

    const AssetInfo* AssetDatabase::GetInfo(AssetID id) const
    {
        const auto it = m_assets.find(id);
        return it != m_assets.end() ? &it->second.Info : nullptr;
    }

    const MissingAsset* AssetDatabase::GetMissing(AssetID id) const
    {
        if (!IsMissing(id))
            return nullptr;

        const auto it = m_missing.find(id);
        return it != m_missing.end() ? &it->second : nullptr;
    }

    bool AssetDatabase::RememberMissing(AssetID id, MissingAsset ref) const
    {
        return id && m_missing.insert_or_assign(id, std::move(ref)).second;
    }

    const TypeInfo* AssetDatabase::GetType(AssetID id) const
    {
        if (const AssetInfo* info = GetInfo(id))
            return info->Type;

        const MissingAsset* missing = GetMissing(id);
        return missing ? missing->Type : nullptr;
    }

    void AssetDatabase::AbortNotOfType(AssetID id, const TypeInfo& expected) const
    {
        const AssetInfo* info = GetInfo(id);
        const TypeInfo* actual = GetType(id);

        LOG_ERROR("[Assets] {} is a {}, not a {}", info ? info->Path : id.ToString(), actual ? actual->Name : std::string("type that is gone"), expected.Name);
        std::abort();
    }

    AssetID AssetDatabase::FindId(std::string_view path) const
    {
        if (const auto it = m_idsByPath.find(std::string(path)); it != m_idsByPath.end())
            return it->second;

        const auto renamed = m_renamedPaths.find(std::string(path));
        return renamed != m_renamedPaths.end() ? renamed->second : AssetID{};
    }

    AssetID AssetDatabase::Redirect(AssetID id) const
    {
        if (GetInfo(id))
            return id;

        const auto renamed = m_renamedIds.find(id);
        if (renamed != m_renamedIds.end())
            return renamed->second;

        return id;
    }

    std::vector<const AssetInfo*> AssetDatabase::List(const TypeInfo& type) const
    {
        std::vector<const AssetInfo*> assets;

        for (const auto& [id, record] : m_assets)
            if (record.Info.Type == &type)
                assets.push_back(&record.Info);

        std::ranges::sort(assets, {}, &AssetInfo::Path);
        return assets;
    }

    std::vector<const AssetInfo*> AssetDatabase::ListAll() const
    {
        std::vector<const AssetInfo*> assets;
        assets.reserve(m_assets.size());

        for (const auto& [id, record] : m_assets)
            assets.push_back(&record.Info);

        std::ranges::sort(assets, {}, &AssetInfo::Path);
        return assets;
    }

    fs::path AssetDatabase::GetFilePath(AssetID id) const
    {
        const AssetInfo* info = GetInfo(id);
        return info && !info->ReadOnly && !info->IsSubAsset() ? m_root / fs::path(info->Path) : fs::path();
    }

    const EmbeddedFile* AssetDatabase::GetEmbedded(AssetID id) const
    {
        const auto it = m_assets.find(id);
        return it != m_assets.end() ? it->second.Embedded : nullptr;
    }

    bool AssetDatabase::CanCreate(std::string_view path, const TypeInfo& type) const
    {
        const FileType* fileType = FileTypeOf(NormalizeExt(fs::path(path)));

        if (!IsUsableAssetPath(path) || !fileType || fileType->Type != &type)
        {
            LOG_ERROR("[Assets] Can't create a {} file at '{}'", type.Name, path);
            return false;
        }

        std::error_code error;

        if (fs::exists(m_root / fs::path(path), error))
        {
            LOG_ERROR("[Assets] '{}' already exists", path);
            return false;
        }

        return true;
    }

    AssetID AssetDatabase::CreateFile(std::string_view path, const TypeInfo& type, std::string_view contents)
    {
        if (!CanCreate(path, type))
            return {};

        std::error_code error;
        const fs::path file = m_root / fs::path(path);

        fs::create_directories(file.parent_path(), error);

        if (!WriteFileSafely(file, contents))
        {
            LOG_ERROR("[Assets] Can't write '{}'", path);
            return {};
        }

        std::unordered_set<AssetID> seen;
        RegisterFile(file, seen);
        ReadSettings();
        ++m_version;
        return FindId(path);
    }

    bool AssetDatabase::Rename(AssetID id, std::string_view newPath)
    {
        const auto it = m_assets.find(id);

        if (it != m_assets.end() && RefuseSubAsset(it->second.Info, "renamed"))
            return false;

        if (it == m_assets.end() || it->second.Info.ReadOnly || !IsUsableAssetPath(newPath))
        {
            LOG_ERROR("[Assets] Can't rename an asset to '{}'", newPath);
            return false;
        }

        Record& record = it->second;

        // The extension decides what the file is, and an asset can't change what it is
        if (NormalizeExt(fs::path(newPath)) != NormalizeExt(fs::path(record.Info.Path)))
        {
            LOG_ERROR("[Assets] Renaming to '{}' would change the type of {}", newPath, record.Info.Path);
            return false;
        }

        std::error_code error;
        const fs::path from = m_root / fs::path(record.Info.Path);
        const fs::path to = m_root / fs::path(newPath);

        if (fs::exists(to, error))
        {
            LOG_ERROR("[Assets] '{}' already exists", newPath);
            return false;
        }

        fs::create_directories(to.parent_path(), error);
        fs::rename(from, to, error);

        if (error)
        {
            LOG_ERROR("[Assets] Can't rename {}: {}", record.Info.Path, error.message());
            return false;
        }

        fs::rename(meta::PathFor(from), meta::PathFor(to), error);
        if (error)
            LOG_WARN("[Assets] {} lost its meta file: {}", newPath, error.message());

        const std::string oldPath = std::exchange(record.Info.Path, std::string(newPath));

        m_idsByPath.erase(oldPath);
        m_idsByPath[record.Info.Path] = id;
        RebuildOutputs(record.Info, record.Info.Outputs);

        ++m_version;
        return true;
    }

    bool AssetDatabase::DeleteFile(AssetID id)
    {
        const auto it = m_assets.find(id);

        if (it != m_assets.end() && RefuseSubAsset(it->second.Info, "deleted"))
            return false;

        if (it == m_assets.end() || it->second.Info.ReadOnly)
        {
            LOG_ERROR("[Assets] This asset can't be deleted");
            return false;
        }

        std::error_code error;
        const fs::path file = m_root / fs::path(it->second.Info.Path);

        fs::remove(file, error);

        if (error)
        {
            LOG_ERROR("[Assets] Can't delete {}: {}", it->second.Info.Path, error.message());
            return false;
        }

        fs::remove(meta::PathFor(file), error);
        return true;
    }

    bool AssetDatabase::WriteFile(AssetID id, std::string_view contents)
    {
        const auto it = m_assets.find(id);

        if (it != m_assets.end() && RefuseSubAsset(it->second.Info, "written"))
            return false;

        if (it == m_assets.end() || it->second.Info.ReadOnly)
        {
            LOG_ERROR("[Assets] {} can't be saved", it != m_assets.end() ? it->second.Info.Path : "This asset");
            return false;
        }

        if (!WriteFileSafely(m_root / fs::path(it->second.Info.Path), contents))
        {
            LOG_ERROR("[Assets] Can't write {}", it->second.Info.Path);
            return false;
        }

        return true;
    }

    bool AssetDatabase::SetSettings(AssetID id, AnyValue settings)
    {
        const auto it = m_assets.find(id);
        if (it != m_assets.end() && RefuseSubAsset(it->second.Info, "given settings"))
            return false;

        if (it == m_assets.end() || it->second.Info.ReadOnly)
        {
            LOG_ERROR("[Assets] The settings of {} can't be changed", it != m_assets.end() ? it->second.Info.Path : "this asset");
            return false;
        }

        AssetInfo& info = it->second.Info;
        if (!info.Importer || settings.Type() != info.Importer)
        {
            LOG_ERROR("[Assets] The settings given for {} aren't its importer's", info.Path);
            return false;
        }

        info.Settings = std::move(settings);

        // What the outputs hand out is in the settings, so what Output answers can change
        if (!info.Outputs.empty())
            ++m_version;

        WriteMeta(info);
        return true;
    }

    void AssetDatabase::EraseOutputs(AssetID source, std::span<const ImportedOutput> outputs)
    {
        for (const ImportedOutput& output : outputs)
        {
            const AssetID id = AssetID::FromName(source, output.Name);
            const auto found = m_assets.find(id);
            if (found == m_assets.end() || found->second.Info.Source != source)
                continue;

            m_idsByPath.erase(found->second.Info.Path);
            m_assets.erase(found);
        }
    }

    void AssetDatabase::RebuildOutputs(const AssetInfo& source, std::span<const ImportedOutput> before)
    {
        // Copied, as the list can be the source's own, which erasing doesn't change but a caller's later edit could
        const std::vector<ImportedOutput> previous(before.begin(), before.end());
        EraseOutputs(source.Id, previous);

        if (source.Outputs.empty())
            return;

        for (const ImportedOutput& output : source.Outputs)
        {
            const AssetID id = AssetID::FromName(source.Id, output.Name);

            AssetInfo info;
            info.Id = id;
            info.Type = output.Type;
            info.Path = source.Path + "#" + output.Name;
            info.ReadOnly = source.ReadOnly;
            info.Source = source.Id;
            info.SubName = output.Name;

            m_idsByPath[info.Path] = id;
            m_assets.insert_or_assign(id, Record{ .Info = std::move(info) });
        }
    }

    bool AssetDatabase::SetOutputs(AssetID source, std::vector<ImportedOutput> outputs)
    {
        const auto it = m_assets.find(source);
        if (it == m_assets.end() || it->second.Info.IsSubAsset())
        {
            LOG_ERROR("[Assets] {} can't have outputs", it != m_assets.end() ? it->second.Info.Path : "This asset");
            return false;
        }

        AssetInfo& info = it->second.Info;
        if (info.Outputs == outputs)
            return true;

        // The ones that went are missing references, as what referred to them stays
        for (const ImportedOutput& output : info.Outputs)
        {
            if (std::ranges::none_of(outputs, [&](const ImportedOutput& kept) { return kept.Name == output.Name; }))
                RememberMissing(AssetID::FromName(source, output.Name), { .Path = info.Path + "#" + output.Name, .Type = output.Type });
        }

        const std::vector<ImportedOutput> before = std::exchange(info.Outputs, std::move(outputs));
        RebuildOutputs(info, before);
        ++m_version;

        if (!info.ReadOnly)
            WriteMeta(info);

        return true;
    }

    std::span<const ImportedOutput> AssetDatabase::OutputsOf(AssetID source) const
    {
        const AssetInfo* info = GetInfo(source);
        return info ? std::span<const ImportedOutput>(info->Outputs) : std::span<const ImportedOutput>();
    }

    std::optional<AssetID> AssetDatabase::Replacement(AssetID source, std::string_view name) const
    {
        const AssetInfo* info = GetInfo(source);
        const TypeInfo* importerType = info ? m_types.Listed(info->Importer) : nullptr;
        const ImporterInfo* importer = importerType ? ImporterOf(*importerType) : nullptr;
        if (!importer || !info->Settings)
            return std::nullopt;

        for (const SubAssetKind& kind : importer->SubAssets)
        {
            const ConstAnyPtr remap = importerType->FindField(kind.Field)->In(info->Settings.View());

            // A row with no asset is none, as no row at all is the sub-asset
            if (const ConstAnyPtr row = remap.Type()->Map.Find(remap, std::string(name)))
                return row.Type()->AssetId.Get(row);
        }

        return std::nullopt;
    }

    AssetID AssetDatabase::Output(AssetID source, std::string_view name) const
    {
        const std::span<const ImportedOutput> outputs = OutputsOf(source);
        if (std::ranges::none_of(outputs, [&](const ImportedOutput& output) { return output.Name == name; }))
            return {};

        if (const std::optional<AssetID> replacement = Replacement(source, name))
            return *replacement;

        return AssetID::FromName(source, name);
    }

    std::vector<const AssetInfo*> AssetDatabase::SubAssetsOf(AssetID source) const
    {
        std::vector<const AssetInfo*> subs;

        for (const ImportedOutput& output : OutputsOf(source))
        {
            const AssetInfo* sub = GetInfo(AssetID::FromName(source, output.Name));
            if (sub && sub->Source == source)
                subs.push_back(sub);
        }

        return subs;
    }
}
