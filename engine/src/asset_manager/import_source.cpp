#include "crimson/asset_manager/asset_traits.hpp"

#include <algorithm>

#include "crimson/core/file_read.hpp"
#include "crimson/core/log.hpp"

namespace fs = std::filesystem;

namespace crimson
{
    ImportSource::ImportSource(const AssetInfo& info, fs::path file, const EmbeddedFile* embedded, ImportCache& cache)
        : m_info(info), m_file(std::move(file)), m_embedded(embedded), m_cache(cache)
    {
    }

    std::optional<std::string> ImportSource::Read() const
    {
        if (m_embedded)
            return std::string(m_embedded->Text());

        std::optional<std::string> text = ReadFile(m_file);
        if (!text)
            LOG_ERROR("[Assets] Cannot open '{}'", m_file.string());

        return text;
    }

    std::optional<std::string> ImportSource::Read(const fs::path& file)
    {
        // Before the read, for a file that is made later to be noticed
        AddFile(file);

        return ReadFile(file);
    }

    std::optional<ImportCacheHit> ImportSource::FindCached(std::string_view kind, uint64_t key)
    {
        std::optional<ImportCacheHit> hit = m_cache.Find(kind, key);

        if (hit)
        {
            for (const fs::path& file : hit->Files)
                AddFile(file);
        }

        return hit;
    }

    void ImportSource::StoreCached(std::string_view kind, uint64_t key, std::span<const ImportDependency> dependencies, std::string_view bytes)
    {
        m_cache.Store(kind, key, dependencies, bytes);
    }

    void ImportSource::AddFile(const fs::path& file)
    {
        if (file != m_file && std::ranges::find(m_files, file) == m_files.end())
            m_files.push_back(file);
    }
}
