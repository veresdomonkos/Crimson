#include "crimson/assets/import_source.hpp"

#include <algorithm>
#include <tuple>

#include "crimson/core/file_read.hpp"
#include "crimson/core/hash.hpp"
#include "crimson/core/log.hpp"
#include "crimson/assets/asset_builder.hpp"
#include "crimson/types/type_registry.hpp"

namespace fs = std::filesystem;

namespace crimson
{
    ImportSource::ImportSource(const AssetInfo& info, fs::path file, const EmbeddedFile* embedded, ImportCache& cache, const AssetDatabase& database, const ImporterFacet* importer, const ImportStamp* previous)
        : m_info(info), m_file(std::move(file)), m_embedded(embedded), m_cache(cache), m_database(database), m_previous(previous),
          m_importerVersion(importer ? importer->Version : 1),
          m_tools(importer && importer->Tools ? std::string(importer->Tools()) : std::string()),
          m_keySettings(importer && info.Settings ? importer->CachedSettings(info.Settings.View(), DocumentContext{ database, database.Types() }).dump() : std::string())
    {
    }

    std::optional<std::string> ImportSource::Read()
    {
        if (m_embedded)
        {
            std::string text(m_embedded->Text());
            m_sourceHash = Fnv1a(text);
            return text;
        }

        std::optional<std::string> text = ReadFile(m_file);
        if (!text)
        {
            LOG_ERROR("[Assets] Cannot open '{}'", m_file.string());
            return text;
        }

        m_sourceHash = Fnv1a(*text);
        AddDependency({ ImportDependency::Origin::File, m_file.generic_string(), m_sourceHash }, true);
        return text;
    }

    std::optional<std::string> ImportSource::Read(const fs::path& file)
    {
        std::optional<std::string> text = ReadFile(file);

        // Not being there is a dependency too, for a file that is made later to be noticed
        AddDependency({ ImportDependency::Origin::File, file.generic_string(), text ? std::optional(Fnv1a(*text)) : std::nullopt });
        return text;
    }

    uint64_t ImportSource::EntryKey(std::string_view contents, std::span<const ImportDependency> dependencies) const
    {
        // Each part's size goes in with it, so that text moving from one to the next is a different key
        const auto add = [](uint64_t hash, std::string_view part)
        {
            const uint64_t size = part.size();
            hash = Fnv1a(std::string_view(reinterpret_cast<const char*>(&size), sizeof(size)), hash);
            return Fnv1a(part, hash);
        };

        uint64_t hash = Fnv1a(std::string_view(reinterpret_cast<const char*>(&m_importerVersion), sizeof(m_importerVersion)));

        for (const std::string_view part : { std::string_view(m_tools), std::string_view(m_keySettings), contents })
            hash = add(hash, part);

        for (const ImportDependency& dependency : dependencies)
        {
            const uint8_t from = static_cast<uint8_t>(dependency.From);
            const uint8_t hasHash = dependency.Hash ? 1 : 0;
            const uint64_t value = dependency.Hash.value_or(0);

            hash = Fnv1a(std::string_view(reinterpret_cast<const char*>(&from), sizeof(from)), hash);
            hash = add(hash, dependency.Path);
            hash = Fnv1a(std::string_view(reinterpret_cast<const char*>(&hasHash), sizeof(hasHash)), hash);
            hash = Fnv1a(std::string_view(reinterpret_cast<const char*>(&value), sizeof(value)), hash);
        }

        return hash;
    }

    std::optional<std::string> ImportSource::FindCached(std::string_view kind, std::string_view contents)
    {
        // What an entry of this kind was made from last time. Without one nothing else was read: a texture, or an import
        // that hasn't run yet, which then misses.
        std::vector<ImportDependency> dependencies;

        if (m_previous)
        {
            const auto previous = std::ranges::find(m_previous->Entries, kind, &ImportCacheEntry::Kind);
            if (previous != m_previous->Entries.end())
                dependencies = previous->Dependencies;
        }

        const fs::path folder = m_file.parent_path();

        for (ImportDependency& dependency : dependencies)
            dependency.Hash = dependency.CurrentHash(folder, m_database.EngineResources());

        const uint64_t key = EntryKey(contents, dependencies);
        std::optional<std::string> hit = m_cache.Find(kind, key);
        if (!hit)
            return std::nullopt;

        for (const ImportDependency& dependency : dependencies)
        {
            ImportDependency read = dependency;
            read.Path = dependency.ResolvedIn(folder).generic_string();
            AddDependency(std::move(read));
        }

        m_entries.push_back({ std::string(kind), key, std::move(dependencies) });
        return hit;
    }

    void ImportSource::StoreCached(std::string_view kind, std::string_view contents, std::span<const ImportDependency> dependencies, std::string_view bytes)
    {
        // Copied, as adding them below can change the list they may be a view of
        const std::vector<ImportDependency> read(dependencies.begin(), dependencies.end());

        // In an order that doesn't depend on the order the files were read in, for the key not to
        std::vector<ImportDependency> kept;

        for (const ImportDependency& dependency : read)
        {
            if (!IsOwnFile(dependency))
                kept.push_back(Relative(dependency));
        }

        std::ranges::sort(kept, [](const ImportDependency& a, const ImportDependency& b) { return std::tie(a.From, a.Path) < std::tie(b.From, b.Path); });

        const uint64_t key = EntryKey(contents, kept);
        m_cache.Store(kind, key, bytes);

        for (const ImportDependency& dependency : read)
            AddDependency(dependency);

        m_entries.push_back({ std::string(kind), key, std::move(kept) });
    }

    ImportStamp ImportSource::Stamp(uint64_t inputs) const
    {
        ImportStamp stamp{ .Inputs = inputs, .SourceHash = m_sourceHash, .Entries = m_entries };

        for (const ImportDependency& dependency : m_dependencies)
        {
            if (!IsOwnFile(dependency))
                stamp.Dependencies.push_back(Relative(dependency));
        }

        return stamp;
    }

    bool ImportSource::IsOwnFile(const ImportDependency& dependency) const
    {
        return dependency.From == ImportDependency::Origin::File && dependency.Path == m_file.generic_string();
    }

    ImportDependency ImportSource::Relative(ImportDependency dependency) const
    {
        const fs::path folder = m_file.parent_path();

        if (dependency.From == ImportDependency::Origin::File && !folder.empty())
        {
            const fs::path relative = fs::path(dependency.Path).lexically_normal().lexically_relative(folder.lexically_normal());

            // Another drive has no way from the folder to it, so it stays absolute
            if (!relative.empty())
                dependency.Path = relative.generic_string();
        }

        return dependency;
    }

    std::vector<fs::path> ImportSource::OtherFiles() const
    {
        std::vector<fs::path> files;
        const std::string own = m_file.generic_string();

        for (const ImportDependency& dependency : m_dependencies)
        {
            if (dependency.From == ImportDependency::Origin::File && dependency.Path != own)
                files.emplace_back(dependency.Path);
        }

        return files;
    }

    void ImportSource::AddDependency(ImportDependency dependency, bool first)
    {
        const auto same = [&](const ImportDependency& known) { return known.From == dependency.From && known.Path == dependency.Path; };
        if (std::ranges::any_of(m_dependencies, same))
            return;

        if (first)
            m_dependencies.insert(m_dependencies.begin(), std::move(dependency));
        else
            m_dependencies.push_back(std::move(dependency));
    }
}
