#include "reference_files.hpp"

#include <optional>

#include "crimson/core/file_write.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    void UpdateReferencesInFile(const AssetFileEdits& edits, const AssetSource& source, const std::unordered_map<std::string, AssetID>& moved, const AssetManager& assets)
    {
        // Only a type that has references reads its file
        if (!edits.UpdateReferences)
            return;

        const std::optional<std::string> text = source.Read();
        const std::optional<std::string> updated = text ? edits.UpdateReferences(*text, moved, assets) : std::nullopt;
        if (!updated)
            return;

        if (!WriteFileSafely(source.File, *updated))
            LOG_ERROR("[Assets] Can't write {}", source.Info.Path);
        else
            LOG_INFO("[Assets] Updated the references in {}", source.Info.Path);
    }

    bool AddMissingIdsToFile(const AssetFileEdits& edits, const AssetSource& source, const AssetManager& assets)
    {
        // Only a type whose file has such ids reads it
        if (source.Info.ReadOnly || (!edits.AddMissingIds && !edits.AddMissingGuids))
            return true;

        const std::optional<std::string> text = source.Read();
        if (!text)
            return true;

        const std::optional<std::string> ids = edits.AddMissingIds ? edits.AddMissingIds(*text) : std::nullopt;
        const std::optional<std::string> guids = edits.AddMissingGuids ? edits.AddMissingGuids(ids.value_or(*text), assets, source.Info.Path) : std::nullopt;

        const std::optional<std::string>& filled = guids ? guids : ids;
        if (!filled)
            return true;

        if (!WriteFileSafely(source.File, *filled))
        {
            LOG_ERROR("[Assets] Can't write the missing ids into {}", source.Info.Path);
            return false;
        }

        LOG_INFO("[Assets] Wrote the missing ids into {}", source.Info.Path);
        return true;
    }
}
