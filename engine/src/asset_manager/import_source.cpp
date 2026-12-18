#include "crimson/asset_manager/import_source.hpp"

#include <algorithm>

#include "crimson/core/file_read.hpp"
#include "crimson/core/hash.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_registry.hpp"

namespace fs = std::filesystem;

namespace crimson
{
    ImportSource::ImportSource(const AssetInfo& info, fs::path file, const EmbeddedFile* embedded, ImportCache& cache, const AssetDatabase& database, const ImporterFacet* importer)
        : m_info(info), m_file(std::move(file)), m_embedded(embedded), m_cache(cache), m_database(database),
          m_importerVersion(importer ? importer->Version : 1),
          m_keySettings((importer ? importer->CachedSettings(info.Settings) : info.Settings).dump())
    {
    }

    std::optional<std::string> ImportSource::Read()
    {
        if (m_embedded)
            return std::string(m_embedded->Text());

        std::optional<std::string> text = ReadFile(m_file);
        if (!text)
        {
            LOG_ERROR("[Assets] Cannot open '{}'", m_file.string());
            return text;
        }

        AddDependency({ ImportDependency::Origin::File, m_file.generic_string(), Fnv1a(*text) }, true);
        return text;
    }

    std::optional<std::string> ImportSource::Read(const fs::path& file)
    {
        std::optional<std::string> text = ReadFile(file);

        // Not being there is a dependency too, for a file that is made later to be noticed
        AddDependency({ ImportDependency::Origin::File, file.generic_string(), text ? std::optional(Fnv1a(*text)) : std::nullopt });
        return text;
    }

    uint64_t ImportSource::CacheKey(std::string_view contents) const
    {
        // Each part's size goes in with it, so that text moving from one to the next is a different key
        uint64_t hash = Fnv1a(std::string_view(reinterpret_cast<const char*>(&m_importerVersion), sizeof(m_importerVersion)));

        for (const std::string_view part : { std::string_view(m_info.Path), std::string_view(m_keySettings), contents })
        {
            const uint64_t size = part.size();
            hash = Fnv1a(std::string_view(reinterpret_cast<const char*>(&size), sizeof(size)), hash);
            hash = Fnv1a(part, hash);
        }

        return hash;
    }

    std::optional<ImportCacheHit> ImportSource::FindCached(std::string_view kind, uint64_t key)
    {
        std::optional<ImportCacheHit> hit = m_cache.Find(kind, key);

        if (hit)
        {
            for (const ImportDependency& dependency : hit->Dependencies)
                AddDependency(dependency);
        }

        return hit;
    }

    void ImportSource::StoreCached(std::string_view kind, uint64_t key, std::span<const ImportDependency> dependencies, std::string_view bytes)
    {
        m_cache.Store(kind, key, dependencies, bytes);

        for (const ImportDependency& dependency : dependencies)
            AddDependency(dependency);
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
