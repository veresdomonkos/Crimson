#pragma once
#include <cstdint>
#include <deque>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <entt/core/any.hpp>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/asset_types.hpp"
#include "crimson/asset_manager/import_cache.hpp"
#include "crimson/core/embedded_resource.hpp"

namespace crimson
{
    class AssetDatabase;
    class AssetManager;
    struct ImporterFacet;

    // What an import reads its inputs through. Every file read becomes a dependency of the asset, so a change to it imports
    // the asset again, and a file that wasn't there when it was read counts too, as creating it changes the result.
    class ImportSource
    {
    public:
        // The cache is where this import's results are kept, chosen by where the asset comes from. The file is empty for
        // an engine resource, which is read from the executable. The database is for finding other assets by path. The
        // importer's version, tools and settings that matter are what a cached result depends on, so without one it is
        // version 1 and every setting. The previous stamp is the asset's from the import before, or null: it says which
        // files an entry was made from.
        ImportSource(const AssetInfo& info, std::filesystem::path file, const EmbeddedFile* embedded, ImportCache& cache, const AssetDatabase& database, const ImporterFacet* importer = nullptr, const ImportStamp* previous = nullptr);

        [[nodiscard]] const AssetInfo& Info() const { return m_info; }
        [[nodiscard]] const std::filesystem::path& File() const { return m_file; }
        [[nodiscard]] const AssetDatabase& Database() const { return m_database; }

        // The asset's own file, or the engine resource. Logs when it fails.
        [[nodiscard]] std::optional<std::string> Read();

        // Another file, which is nothing if it isn't there, without a log as that can be as it should
        [[nodiscard]] std::optional<std::string> Read(const std::filesystem::path& file);

        // What an import stored before of those contents. The key is made of what the result is: the importer's version
        // and tools, the settings apart from the rows that replace sub-assets, the contents, and the files an entry of
        // this kind was made from, as they are now. It leaves out where the asset is, so a move that keeps the files it
        // reads as they are is a hit. A hit counts as having read those files.
        [[nodiscard]] std::optional<std::string> FindCached(std::string_view kind, std::string_view contents);

        // Keeps what the import made, with the files it read as dependencies. The asset's own file is in the contents.
        void StoreCached(std::string_view kind, std::string_view contents, std::span<const ImportDependency> dependencies, std::string_view bytes);

        // Every file the import read, as it was then, each once: its own first, then the others and what a cache hit read
        [[nodiscard]] const std::vector<ImportDependency>& Dependencies() const { return m_dependencies; }

        // The files it read besides its own, for the manager to watch
        [[nodiscard]] std::vector<std::filesystem::path> OtherFiles() const;

        // What the manager keeps to tell whether the import is stale, given the hash of what it ran with
        [[nodiscard]] ImportStamp Stamp(uint64_t inputs) const;
    private:
        void AddDependency(ImportDependency dependency, bool first = false);
        [[nodiscard]] uint64_t EntryKey(std::string_view contents, std::span<const ImportDependency> dependencies) const;

        // The file dependencies made relative to the asset's folder, for what a stamp or an entry holds
        [[nodiscard]] ImportDependency Relative(ImportDependency dependency) const;
        [[nodiscard]] bool IsOwnFile(const ImportDependency& dependency) const;

        const AssetInfo& m_info;
        std::filesystem::path m_file;
        const EmbeddedFile* m_embedded;
        ImportCache& m_cache;
        const AssetDatabase& m_database;
        const ImportStamp* m_previous;
        uint32_t m_importerVersion;
        std::string m_tools;
        std::string m_keySettings;
        std::optional<uint64_t> m_sourceHash;
        std::vector<ImportDependency> m_dependencies;
        std::vector<ImportCacheEntry> m_entries;
    };

    // One thing an import made, held until the import succeeds and the manager puts it in its type's store
    struct SubOutput
    {
        AssetType Type;
        std::string Name; // empty for the main asset
        entt::any Value;
    };

    // What an importer makes of its source: one main asset, and any number of sub-assets by name, of the types it declared
    class ImportOutputs
    {
    public:
        template <typename T>
        void Main(T asset)
        {
            m_main = SubOutput{ .Type = AssetType::Of<T>(), .Value = entt::any(std::in_place_type<T>, std::move(asset)) };
        }

        template <typename T>
        void Sub(std::string name, T asset)
        {
            m_subs.emplace_back(SubOutput{ .Type = AssetType::Of<T>(), .Name = std::move(name), .Value = entt::any(std::in_place_type<T>, std::move(asset)) });
        }

        [[nodiscard]] std::optional<SubOutput>& GetMain() { return m_main; }
        [[nodiscard]] std::deque<SubOutput>& Subs() { return m_subs; }
    private:
        std::optional<SubOutput> m_main;
        std::deque<SubOutput> m_subs;
    };
}
