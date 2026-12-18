#include "crimson/asset_manager/asset_database.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>
#include "crimson/asset_manager/meta_file.hpp"
#include "crimson/core/engine_resources.hpp"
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

            const DocumentContext context{ *this, m_types };

            // The first to claim an extension has it, and a later one is refused
            const auto claim = [&](const TypeRegistration& type, const std::vector<std::string>& extensions, AssetType main, AssetType importer, const nlohmann::json& defaults)
            {
                for (const std::string& claimed : extensions)
                {
                    if (const auto taken = m_fileTypes.find(claimed); taken != m_fileTypes.end())
                    {
                        LOG_ERROR("[Assets] Can't register {}: {} files have a format already", type.Name, claimed);
                        continue;
                    }

                    m_fileTypes[claimed] = FileType{ .Type = main, .Importer = importer, .DefaultSettings = defaults };
                }
            };

            // What a new file has in its meta is its importer's defaults, and nothing for a file that is the asset
            for (const TypeRegistration& type : m_types.AssetTypes())
            {
                if (type.Asset->IsData())
                    claim(type, type.Asset->Extensions, type.Key, {}, nlohmann::json::object());
            }

            for (const TypeRegistration& type : m_types.Importers())
            {
                if (!type.Importer->Main || !m_types.Find(type.Importer->Main) || !type.Value)
                {
                    LOG_ERROR("[Assets] {} can't be used: it needs to produce a registered asset, and to be copyable and comparable", type.Name);
                    continue;
                }

                entt::any settings = type.Value->Construct();
                claim(type, type.Importer->Extensions, type.Importer->Main, type.Key, documents::WriteFields(type.Fields, settings.data(), context));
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

        if (!sync.Added.empty() || !sync.Dropped.empty())
            ++m_version;

        return sync;
    }

    void AssetDatabase::AddEngineResources()
    {
        for (const EmbeddedFile& file : GetEngineResources())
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
            info.Settings = fileType->DefaultSettings;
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
        std::optional<AssetInfo> existing = meta::Read(metaPath, fileType->Type, m_types);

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
                    RebuildOutputs(other->second.Info, other->second.Info.Outputs);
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
            info.Settings = fileType->DefaultSettings;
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

            WriteMeta(info);
        }

        LOG_INFO("[Assets] {} [{}] id={}", info.Path, m_types.NameOf(info.Type), info.Id.ToString());

        m_idsByPath[info.Path] = info.Id;
        const AssetID id = info.Id;
        const auto added = m_assets.emplace(id, Record{ .Info = std::move(info) });
        RebuildOutputs(added.first->second.Info, {});
        seen.insert(id);
        return isNew ? id : AssetID{};
    }

    void AssetDatabase::WriteMeta(const AssetInfo& info) const
    {
        if (!meta::Write(meta::PathFor(m_root / fs::path(info.Path)), info, m_types))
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
        if (renamed != m_renamedIds.end())
            return renamed->second;

        const auto redirect = m_redirects.find(id);
        return redirect != m_redirects.end() ? redirect->second : id;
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
        return info && !info->ReadOnly && !info->IsSubAsset() ? m_root / fs::path(info->Path) : fs::path();
    }

    const EmbeddedFile* AssetDatabase::GetEmbedded(AssetID id) const
    {
        const auto it = m_assets.find(id);
        return it != m_assets.end() ? it->second.Embedded : nullptr;
    }

    bool AssetDatabase::CanCreate(std::string_view path, AssetType type) const
    {
        const FileType* fileType = FileTypeOf(NormalizeExt(fs::path(path)));

        if (!IsUsableAssetPath(path) || !fileType || fileType->Type != type)
        {
            LOG_ERROR("[Assets] Can't create a {} file at '{}'", m_types.NameOf(type), path);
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

    bool AssetDatabase::SetSettings(AssetID id, nlohmann::json settings)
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
        info.Settings = std::move(settings);

        // What replaces the outputs is in the settings
        if (!info.Outputs.empty())
        {
            std::vector<ReplacedOutput> replaced;
            for (const ImportedOutput& output : info.Outputs)
                replaced.push_back({ .Id = AssetID::FromName(id, output.Name), .Path = info.Path + "#" + output.Name, .By = Redirect(AssetID::FromName(id, output.Name)) });

            RebuildOutputs(info, info.Outputs);
            ++m_version;

            // The ones that are replaced by something other than before, which is what holds a reference to the old one to follow
            for (ReplacedOutput& output : replaced)
            {
                const AssetID now = Redirect(output.Id);
                if (now != output.Id && now != output.By)
                {
                    output.By = now;
                    m_replaced.push_back(std::move(output));
                }
            }
        }

        WriteMeta(info);
        return true;
    }

    void AssetDatabase::EraseOutputs(AssetID source, std::span<const ImportedOutput> outputs)
    {
        for (const ImportedOutput& output : outputs)
        {
            const AssetID id = AssetID::FromName(source, output.Name);
            m_redirects.erase(id);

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

        // What the settings replace, which is looked up by the importer the source has now
        std::vector<std::pair<std::string, AssetID>> remapped;

        if (const TypeRegistration* importer = m_types.Find(source.Importer); importer && importer->Importer)
        {
            for (const SubAssetKind& kind : importer->Importer->SubAssets)
            {
                if (kind.Remapped)
                    std::ranges::move(kind.Remapped(source.Settings), std::back_inserter(remapped));
            }
        }

        for (const ImportedOutput& output : source.Outputs)
        {
            const AssetID id = AssetID::FromName(source.Id, output.Name);
            const auto replaced = std::ranges::find(remapped, output.Name, &std::pair<std::string, AssetID>::first);

            if (replaced != remapped.end() && replaced->second != id)
            {
                m_redirects[id] = replaced->second;
                continue;
            }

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

    AssetID AssetDatabase::Output(AssetID source, std::string_view name) const
    {
        const std::span<const ImportedOutput> outputs = OutputsOf(source);
        if (std::ranges::none_of(outputs, [&](const ImportedOutput& output) { return output.Name == name; }))
            return {};

        return Redirect(AssetID::FromName(source, name));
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
