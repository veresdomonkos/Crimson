#include "crimson/asset_manager/asset_database.hpp"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>
#include "crimson/asset_manager/meta_file.hpp"
#include "crimson/core/engine_resources.hpp"
#include "crimson/core/log.hpp"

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

    std::optional<std::string> AssetSource::Read() const
    {
        if (Embedded)
            return std::string(Embedded->Text());

        std::ifstream file(File, std::ios::binary);
        if (!file)
        {
            LOG_ERROR("[Assets] Cannot open '{}'", File.string());
            return std::nullopt;
        }

        return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }

    AssetDatabase::AssetDatabase(fs::path root)
        : m_root(fs::absolute(std::move(root)).lexically_normal())
    {
    }

    bool AssetDatabase::AddFileType(AssetType type, std::span<const std::string_view> extensions, nlohmann::json defaultSettings)
    {
        for (const std::string_view extension : extensions)
        {
            if (m_fileTypes.contains(std::string(extension)))
            {
                LOG_ERROR("[Assets] Can't register {}: {} files have a format already", type.Name(), extension);
                return false;
            }
        }

        for (const std::string_view extension : extensions)
            m_fileTypes[std::string(extension)] = FileType{ .Type = type, .DefaultSettings = defaultSettings };

        return true;
    }

    void AssetDatabase::AddEngineResources()
    {
        for (const EmbeddedFile& file : GetEngineResources())
        {
            // Shader includes have no file type, the shader compiler finds those itself
            const auto fileType = m_fileTypes.find(NormalizeExt(file.Path));
            if (fileType == m_fileTypes.end())
                continue;

            AssetInfo info;
            info.Path = std::string(kEnginePathPrefix) + std::string(file.Path);
            info.Id = EngineResourceId(info.Path);
            info.Type = fileType->second.Type;
            info.Settings = fileType->second.DefaultSettings;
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
            if (!record.Info.ReadOnly)
                before.emplace(record.Info.Path, id);

        AssetScan scan;

        std::unordered_set<AssetID> seen;
        ScanFolder(seen, scan.Added);

        for (const auto& [id, record] : m_assets)
            if (!record.Info.ReadOnly && !seen.contains(id))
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

        const auto fileType = m_fileTypes.find(extension);
        if (fileType == m_fileTypes.end())
        {
            LOG_WARN("[Assets] Skipped (no importer): {}", path);
            return {};
        }

        const fs::path metaPath = meta::PathFor(file);
        std::optional<AssetInfo> existing = meta::Read(metaPath, fileType->second.Type);

        // Already known from an earlier scan. If only its meta is gone, it keeps the id it has.
        if (const AssetID known = FindId(path); known && (!existing || existing->Id == known))
        {
            if (!existing)
                WriteMeta(m_assets.at(known).Info);

            seen.insert(known);
            return {};
        }

        bool duplicate = false;

        if (existing)
        {
            if (const auto other = m_assets.find(existing->Id); other != m_assets.end())
            {
                std::error_code error;
                const bool originalStillThere = !other->second.Info.ReadOnly && fs::exists(m_root / fs::path(other->second.Info.Path), error);

                // Moved along with its meta, so nothing using it notices
                if (!originalStillThere && !other->second.Info.ReadOnly)
                {
                    m_idsByPath.erase(other->second.Info.Path);
                    other->second.Info.Path = path;
                    m_idsByPath[path] = existing->Id;
                    seen.insert(existing->Id);
                    return {};
                }

                // A file copied along with its meta would otherwise replace the original's entry
                duplicate = true;
            }
        }

        AssetInfo info;

        if (duplicate)
            LOG_WARN("[Assets] {} has the same id as {}, giving it a new one", path, m_assets.at(existing->Id).Info.Path);

        if (existing)
        {
            info = std::move(*existing);
        }
        else
        {
            info.Settings = fileType->second.DefaultSettings;
        }

        info.Type = fileType->second.Type;
        info.Path = std::move(path);

        const bool isNew = !existing || duplicate;

        if (isNew)
        {
            info.Id = AssetID::Generate();
            info.Companions.clear(); // a copy gets companions of its own, not the original's

            WriteMeta(info);
        }

        LOG_INFO("[Assets] {} [{}] id={}", info.Path, info.Type.Name(), info.Id.ToString());

        m_idsByPath[info.Path] = info.Id;
        const AssetID id = info.Id;
        m_assets.emplace(id, Record{ .Info = std::move(info) });
        seen.insert(id);
        return isNew ? id : AssetID{};
    }

    void AssetDatabase::WriteMeta(const AssetInfo& info) const
    {
        if (!meta::Write(meta::PathFor(m_root / fs::path(info.Path)), info))
            LOG_ERROR("[Assets] Failed to write the meta file of {}", info.Path);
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

    const MissingAssetRef* AssetDatabase::GetMissing(AssetID id) const
    {
        if (!IsMissing(id))
            return nullptr;

        const auto it = m_missing.find(id);
        return it != m_missing.end() ? &it->second : nullptr;
    }

    bool AssetDatabase::RememberMissing(AssetID id, MissingAssetRef ref) const
    {
        return id && m_missing.insert_or_assign(id, std::move(ref)).second;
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
        return renamed != m_renamedIds.end() ? renamed->second : id;
    }

    std::vector<const AssetInfo*> AssetDatabase::List(AssetType type) const
    {
        std::vector<const AssetInfo*> assets;

        for (const auto& [id, record] : m_assets)
            if (record.Info.Type == type)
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
        return info && !info->ReadOnly ? m_root / fs::path(info->Path) : fs::path();
    }

    std::optional<AssetSource> AssetDatabase::Source(AssetID id) const
    {
        const auto it = m_assets.find(id);
        if (it == m_assets.end())
            return std::nullopt;

        const Record& record = it->second;
        return AssetSource{ record.Info, record.Embedded ? fs::path() : m_root / fs::path(record.Info.Path), record.Embedded };
    }

    bool AssetDatabase::CanCreate(std::string_view path, AssetType type) const
    {
        const auto fileType = m_fileTypes.find(NormalizeExt(fs::path(path)));

        if (!IsUsableAssetPath(path) || fileType == m_fileTypes.end() || fileType->second.Type != type)
        {
            LOG_ERROR("[Assets] Can't create a {} file at '{}'", type.Name(), path);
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

    AssetID AssetDatabase::CreateFile(std::string_view path, AssetType type, std::string_view contents)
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
        ++m_version;
        return FindId(path);
    }

    bool AssetDatabase::Rename(AssetID id, std::string_view newPath)
    {
        const auto it = m_assets.find(id);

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

        ++m_version;
        return true;
    }

    bool AssetDatabase::DeleteFile(AssetID id)
    {
        const auto it = m_assets.find(id);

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

    bool AssetDatabase::SetSettings(AssetID id, nlohmann::json settings)
    {
        const auto it = m_assets.find(id);
        if (it == m_assets.end() || it->second.Info.ReadOnly)
        {
            LOG_ERROR("[Assets] The settings of {} can't be changed", it != m_assets.end() ? it->second.Info.Path : "this asset");
            return false;
        }

        AssetInfo& info = it->second.Info;
        info.Settings = std::move(settings);

        WriteMeta(info);
        return true;
    }

    bool AssetDatabase::SetCompanions(AssetID id, std::vector<AssetCompanion> companions)
    {
        const auto it = m_assets.find(id);
        if (it == m_assets.end() || it->second.Info.ReadOnly)
        {
            LOG_ERROR("[Assets] The companions of {} can't be changed", it != m_assets.end() ? it->second.Info.Path : "this asset");
            return false;
        }

        AssetInfo& info = it->second.Info;
        info.Companions = std::move(companions);

        WriteMeta(info);
        return true;
    }
}
