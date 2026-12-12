#pragma once
#include <filesystem>
#include <optional>
#include <string>

namespace crimson
{
    // What a file holds, byte for byte, or nothing if it can't be opened. Logs nothing, for the caller to say which file
    // it was, or to go on without it when that is as it should be.
    [[nodiscard]] std::optional<std::string> ReadFile(const std::filesystem::path& file);
}
