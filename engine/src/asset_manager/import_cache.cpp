#include "crimson/asset_manager/import_cache.hpp"

#include <atomic>
#include <format>
#include <iterator>
#include <random>
#include <set>
#include <system_error>
#include <utility>

#include "crimson/core/engine_resources.hpp"
#include "crimson/core/file_read.hpp"
#include "crimson/core/hash.hpp"
#include "crimson/core/log.hpp"

#include "asset_manager/binary_io.hpp"
#include <crimson/core/file_write.hpp>

namespace fs = std::filesystem;

namespace crimson
{
    namespace
    {
        constexpr uint32_t kMagic = 0x43495243; // "CRIC" read as bytes on a little-endian machine

        // magic, format, key, payload size and the payload's checksum
        constexpr std::size_t kHeaderSize = sizeof(uint32_t) * 2 + sizeof(uint64_t) * 3;

        // The subfolder of the stamps, which say which sources were imported, with what, and from which files
        constexpr std::string_view kImportStampKind = "imports";

        std::atomic<std::size_t> s_hits = 0;
        std::atomic<std::size_t> s_stores = 0;

        std::string Frame(uint64_t key, std::string_view payload)
        {
            std::string bytes;
            bytes.reserve(kHeaderSize + payload.size());
            Append<uint32_t>(bytes, kMagic);
            Append<uint32_t>(bytes, kImportCacheFormat);
            Append<uint64_t>(bytes, key);
            Append<uint64_t>(bytes, payload.size());
            Append<uint64_t>(bytes, Fnv1a(payload));
            bytes.append(payload);
            return bytes;
        }

        // The payload, or nothing if the bytes aren't what Frame made for the key
        std::optional<std::string_view> Unframe(uint64_t key, std::string_view bytes)
        {
            Reader header(bytes);
            uint32_t magic = 0;
            uint32_t format = 0;
            uint64_t storedKey = 0;
            uint64_t payloadSize = 0;
            uint64_t checksum = 0;

            if (!header.Read(magic) || !header.Read(format) || !header.Read(storedKey) || !header.Read(payloadSize) || !header.Read(checksum))
                return std::nullopt;

            if (magic != kMagic || format != kImportCacheFormat || storedKey != key || payloadSize != bytes.size() - kHeaderSize)
                return std::nullopt;

            const std::string_view payload = bytes.substr(kHeaderSize);
            if (Fnv1a(payload) != checksum)
                return std::nullopt;

            return payload;
        }

        void AppendDependencies(std::string& payload, const std::vector<ImportDependency>& dependencies)
        {
            Append<uint64_t>(payload, dependencies.size());

            for (const ImportDependency& dependency : dependencies)
            {
                Append<uint8_t>(payload, static_cast<uint8_t>(dependency.From));
                AppendString(payload, dependency.Path);
                Append<uint8_t>(payload, dependency.Hash ? 1 : 0);
                Append<uint64_t>(payload, dependency.Hash.value_or(0));
            }
        }

        bool ReadDependencies(Reader& reader, std::vector<ImportDependency>& dependencies)
        {
            uint64_t count = 0;
            if (!reader.Read(count))
                return false;

            // Each dependency takes more than a byte, so a count above the bytes left is corrupt
            if (count > reader.Remaining())
                return false;

            for (uint64_t i = 0; i < count; ++i)
            {
                ImportDependency dependency;
                uint8_t from = 0;
                uint8_t hasHash = 0;
                uint64_t hash = 0;

                if (!reader.Read(from) || !reader.ReadString(dependency.Path) || !reader.Read(hasHash) || !reader.Read(hash))
                    return false;

                if (from > static_cast<uint8_t>(ImportDependency::Origin::Engine))
                    return false;

                dependency.From = static_cast<ImportDependency::Origin>(from);
                if (hasHash != 0)
                    dependency.Hash = hash;

                dependencies.push_back(std::move(dependency));
            }

            return true;
        }

        std::string SerializeStamp(const ImportStamp& stamp)
        {
            std::string payload;
            Append<uint64_t>(payload, stamp.Inputs);
            Append<uint8_t>(payload, stamp.SourceHash ? 1 : 0);
            Append<uint64_t>(payload, stamp.SourceHash.value_or(0));
            AppendDependencies(payload, stamp.Dependencies);

            Append<uint64_t>(payload, stamp.Entries.size());

            for (const ImportCacheEntry& entry : stamp.Entries)
            {
                AppendString(payload, entry.Kind);
                Append<uint64_t>(payload, entry.Key);
                AppendDependencies(payload, entry.Dependencies);
            }

            return payload;
        }

        std::shared_ptr<const ImportStamp> DeserializeStamp(std::string_view payload)
        {
            Reader reader(payload);
            auto stamp = std::make_shared<ImportStamp>();
            uint8_t hasSource = 0;
            uint64_t sourceHash = 0;
            uint64_t count = 0;

            if (!reader.Read(stamp->Inputs) || !reader.Read(hasSource) || !reader.Read(sourceHash) || !ReadDependencies(reader, stamp->Dependencies) || !reader.Read(count))
                return nullptr;

            if (hasSource != 0)
                stamp->SourceHash = sourceHash;

            if (count > reader.Remaining())
                return nullptr;

            for (uint64_t i = 0; i < count; ++i)
            {
                ImportCacheEntry entry;
                if (!reader.ReadString(entry.Kind) || !reader.Read(entry.Key) || !ReadDependencies(reader, entry.Dependencies))
                    return nullptr;

                stamp->Entries.push_back(std::move(entry));
            }

            if (!reader.AtEnd())
                return nullptr;

            return stamp;
        }

        std::string EntryFileName(uint64_t key)
        {
            return std::format("{:016x}.bin", key);
        }

        std::string StampFileName(AssetID id)
        {
            return id.ToString() + ".bin";
        }

        // What a stamp's frame is keyed by, as it has no key of its own
        uint64_t StampKeyOf(AssetID id)
        {
            return Fnv1a(std::string_view(reinterpret_cast<const char*>(id.Bytes.data()), id.Bytes.size()));
        }

        // A use of the file, for the sweep to go by
        void Touch(const fs::path& file)
        {
            std::error_code error;
            fs::last_write_time(file, fs::file_time_type::clock::now(), error);
        }

        // A suffix of its own, as another process can be writing the same file
        void Write(const fs::path& folder, const std::string& name, const std::string& bytes)
        {
            std::error_code error;
            fs::create_directories(folder, error);

            const std::string suffix = std::format(".{:08x}.saving", std::random_device{}());
            if (error || !WriteFileSafely(folder / name, bytes, suffix))
                LOG_WARN("[ImportCache] Couldn't write to '{}'", folder.string());
        }
    }

    fs::path ImportDependency::ResolvedIn(const fs::path& folder) const
    {
        const fs::path path(Path);

        if (From == Origin::Engine || path.is_absolute())
            return path;

        return (folder / path).lexically_normal();
    }

    std::optional<uint64_t> ImportDependency::CurrentHash(const fs::path& folder) const
    {
        if (From == Origin::Engine)
        {
            const EmbeddedFile* file = FindEmbeddedFile(GetEngineResources(), Path);
            return file ? std::optional(Fnv1a(file->Text())) : std::nullopt;
        }

        const auto contents = ReadFile(ResolvedIn(folder));
        return contents ? std::optional(Fnv1a(*contents)) : std::nullopt;
    }

    ImportCache::ImportCache(fs::path folder)
        : m_folder(std::move(folder))
    {
    }

    void ImportCache::SetFolder(fs::path folder)
    {
        m_folder = std::move(folder);
    }

    std::optional<std::string> ImportCache::Find(std::string_view kind, uint64_t key) const
    {
        const std::pair<std::string, uint64_t> id(kind, key);

        {
            const std::scoped_lock lock(m_mutex);
            if (const auto it = m_entries.find(id); it != m_entries.end())
            {
                ++s_hits;
                return *it->second;
            }
        }

        if (m_folder.empty())
            return std::nullopt;

        const fs::path file = m_folder / kind / EntryFileName(key);
        const auto bytes = ReadFile(file);
        if (!bytes)
            return std::nullopt;

        const auto payload = Unframe(key, *bytes);
        if (!payload)
            return std::nullopt;

        Touch(file);

        auto entry = std::make_shared<const std::string>(*payload);
        {
            const std::scoped_lock lock(m_mutex);
            m_entries.insert_or_assign(id, entry);
        }

        ++s_hits;
        return *entry;
    }

    void ImportCache::Store(std::string_view kind, uint64_t key, std::string_view bytes)
    {
        ++s_stores;

        {
            const std::scoped_lock lock(m_mutex);
            m_entries.insert_or_assign(std::pair<std::string, uint64_t>(kind, key), std::make_shared<const std::string>(bytes));
        }

        if (!m_folder.empty())
            Write(m_folder / kind, EntryFileName(key), Frame(key, bytes));
    }

    std::optional<ImportStamp> ImportCache::FindStamp(AssetID id) const
    {
        {
            const std::scoped_lock lock(m_mutex);
            if (const auto it = m_stamps.find(id); it != m_stamps.end())
                return *it->second;
        }

        if (m_folder.empty())
            return std::nullopt;

        const fs::path file = m_folder / kImportStampKind / StampFileName(id);
        const auto bytes = ReadFile(file);
        if (!bytes)
            return std::nullopt;

        const auto payload = Unframe(StampKeyOf(id), *bytes);
        if (!payload)
            return std::nullopt;

        const std::shared_ptr<const ImportStamp> stamp = DeserializeStamp(*payload);
        if (!stamp)
            return std::nullopt;

        Touch(file);

        {
            const std::scoped_lock lock(m_mutex);
            m_stamps.insert_or_assign(id, stamp);
        }

        return *stamp;
    }

    void ImportCache::StoreStamp(AssetID id, const ImportStamp& stamp)
    {
        {
            const std::scoped_lock lock(m_mutex);
            m_stamps.insert_or_assign(id, std::make_shared<const ImportStamp>(stamp));
        }

        if (!m_folder.empty())
            Write(m_folder / kImportStampKind, StampFileName(id), Frame(StampKeyOf(id), SerializeStamp(stamp)));
    }

    void ImportCache::Sweep(std::span<const AssetID> sources)
    {
        if (m_folder.empty())
            return;

        // (subfolder, file name) of what the stamps of the sources use
        std::set<std::pair<std::string, std::string>> used;

        for (const AssetID id : sources)
        {
            used.emplace(kImportStampKind, StampFileName(id));

            if (const std::optional<ImportStamp> stamp = FindStamp(id))
            {
                for (const ImportCacheEntry& entry : stamp->Entries)
                    used.emplace(entry.Kind, EntryFileName(entry.Key));
            }
        }

        const fs::file_time_type limit = fs::file_time_type::clock::now() - kImportCacheUnused;
        std::error_code error;

        for (fs::directory_iterator folders(m_folder, error); !error && folders != fs::directory_iterator(); folders.increment(error))
        {
            std::error_code entryError;
            if (!folders->is_directory(entryError))
                continue;

            const std::string kind = folders->path().filename().string();

            for (fs::directory_iterator files(folders->path(), entryError); !entryError && files != fs::directory_iterator(); files.increment(entryError))
            {
                std::error_code fileError;
                const fs::path file = files->path();

                if (!files->is_regular_file(fileError) || used.contains({ kind, file.filename().string() }))
                    continue;

                const fs::file_time_type time = files->last_write_time(fileError);
                if (fileError || time >= limit)
                    continue;

                fs::remove(file, fileError);
                if (fileError)
                    LOG_WARN("[ImportCache] Couldn't delete '{}'", file.string());
            }
        }
    }

    void ImportCache::ForgetMemory()
    {
        const std::scoped_lock lock(m_mutex);
        m_entries.clear();
        m_stamps.clear();
    }

    ImportCache& ImportCache::Engine()
    {
        static ImportCache cache;
        return cache;
    }

    ImportCacheStats ImportCache::Stats()
    {
        return { s_hits.load(), s_stores.load() };
    }
}
