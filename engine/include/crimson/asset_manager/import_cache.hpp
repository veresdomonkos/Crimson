#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/core/embedded_resource.hpp"

namespace crimson
{
    // The file layout's own version, not an importer's
    inline constexpr uint32_t kImportCacheFormat = 2;

    // How long a file that no stamp lists can go without a hit before a sweep deletes it
    inline constexpr std::chrono::days kImportCacheUnused{ 30 };

    // A file an import read. An entry's key holds its hash, so a result is only found while the file is as it was.
    struct ImportDependency
    {
        enum class Origin : uint8_t { File, Engine };

        Origin From = Origin::File;

        // File: relative to the asset's folder in a stamp, in generic form, or absolute when that has no relative path
        // (another drive). Engine: the embedded path, e.g. "shaders/crimson/math.hlsli"
        std::string Path;
        std::optional<uint64_t> Hash; // Fnv1a of its contents. None: the import looked for this file and it wasn't there

        // Where the file is for an asset in that folder
        [[nodiscard]] std::filesystem::path ResolvedIn(const std::filesystem::path& folder) const;

        // The hash of the file as it is now, or of the engine's embedded one in engineFiles. None if it isn't there.
        [[nodiscard]] std::optional<uint64_t> CurrentHash(const std::filesystem::path& folder, std::span<const EmbeddedFile> engineFiles) const;
    };

    // An entry an import found or stored, with the files it was made from besides the source
    struct ImportCacheEntry
    {
        std::string Kind;
        uint64_t Key = 0;
        std::vector<ImportDependency> Dependencies;
    };

    // What an asset's last import ran with and read, found by the asset's id. It says whether the import is stale, and
    // which entries it uses, so the files of those aren't swept.
    struct ImportStamp
    {
        uint64_t Inputs = 0; // the importer, its version and tools, and the settings it ran with
        std::optional<uint64_t> SourceHash; // of the asset's own file
        std::vector<ImportDependency> Dependencies; // every other file the import read
        std::vector<ImportCacheEntry> Entries;
    };

    struct ImportCacheStats
    {
        std::size_t Hits = 0;
        std::size_t Stores = 0;
    };

    // What imports made, kept in memory for as long as the cache is and in a folder for the next process, so that an
    // importer only has to give a key and its bytes. The folder can always be made again. Each cache has its own memory,
    // and all of it is safe to use from several threads.
    class ImportCache
    {
    public:
        // Entries go in folder (empty: memory only)
        explicit ImportCache(std::filesystem::path folder = {});
        ImportCache(const ImportCache&) = delete;
        ImportCache& operator=(const ImportCache&) = delete;

        void SetFolder(std::filesystem::path folder);
        [[nodiscard]] const std::filesystem::path& Folder() const { return m_folder; }

        // kind is the importer's subfolder ("shaders"). Memory first, then <folder>/<kind>/<key as 16 hex digits>.bin.
        // A missing, broken or old file is a miss. The key is made of everything that decides the bytes, so a hit is valid.
        // A hit from the folder is a use, which sets the file's date to now.
        [[nodiscard]] std::optional<std::string> Find(std::string_view kind, uint64_t key) const;

        // Memory, and the folder if there is one, written atomically. A failed write is only a warning.
        void Store(std::string_view kind, uint64_t key, std::string_view bytes);

        // The stamp of an asset, in <folder>/imports/<id>.bin. Not counted in Stats, as those are of what importers made.
        [[nodiscard]] std::optional<ImportStamp> FindStamp(AssetID id) const;
        void StoreStamp(AssetID id, const ImportStamp& stamp);

        // Deletes the files in the folder that the stamps of sources don't list, once they have gone kImportCacheUnused
        // without a hit. That includes stamps of assets that are gone. Nothing for a cache without a folder.
        void Sweep(std::span<const AssetID> sources);

        // Forgets what is in memory, as a new process would start
        void ForgetMemory();

        static ImportCache& Engine(); // the engine's own assets: memory only until SetFolder
        static ImportCacheStats Stats(); // for the whole process

    private:
        std::filesystem::path m_folder;

        mutable std::mutex m_mutex;
        mutable std::map<std::pair<std::string, uint64_t>, std::shared_ptr<const std::string>> m_entries;
        mutable std::unordered_map<AssetID, std::shared_ptr<const ImportStamp>> m_stamps;
    };
}
