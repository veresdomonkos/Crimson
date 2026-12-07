#pragma once
#include <string>
#include <unordered_map>

#include "crimson/asset_manager/asset_importer.hpp"

namespace crimson
{
    // Points the file's references to assets that moved (old path to id) at where they are now, and writes it. Logs what it did.
    void UpdateReferencesInFile(const AssetFileEdits& edits, const AssetSource& source, const std::unordered_map<std::string, AssetID>& moved, const AssetManager& assets);

    // Writes in what the file lacks: its own ids first, then the guids of references found by path. False only when it
    // lacked some and the write failed. An engine file is never written.
    bool AddMissingIdsToFile(const AssetFileEdits& edits, const AssetSource& source, const AssetManager& assets);
}
