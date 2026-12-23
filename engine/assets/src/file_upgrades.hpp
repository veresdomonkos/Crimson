#pragma once
#include "crimson/assets/value_json.hpp"

// The versions of an asset type's files. This is the only code that looks at one: everything after it gets the newest form.

namespace crimson
{
    // At the top of a file. One without it is of version 1.
    constexpr const char* kFileVersionKey = "version";

    // One more than the steps the type has, as each makes the next version
    [[nodiscard]] int NewestFileVersion(const TypeInfo& type);

    // Runs the steps that the file is missing on it, and writes the version it has then into it. Gives the version it had.
    // Throws if this can't read that version, like one of a newer editor, or if a step fails, which leaves the file half done.
    int UpgradeFile(const TypeInfo& type, Json& file);
}
