#pragma once
#include <optional>

#include "crimson/assets/value_json.hpp"

// The versions of an asset type's files. This is the only code that looks at one: everything after it gets the newest form.

namespace crimson::file_upgrades
{
    // At the top of a file. One without it is of version 1.
    constexpr const char* kVersionKey = "version";

    // One more than the steps the type has, as each makes the next version
    [[nodiscard]] int NewestVersion(const TypeInfo& type);

    // Runs the steps that the file is missing on it, and writes the version it has then into it. Gives the version it had, or
    // nothing, with the file as it was, if that isn't one this can read, like that of a newer editor.
    [[nodiscard]] std::optional<int> Upgrade(const TypeInfo& type, Json& file);
}
