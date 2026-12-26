#pragma once
#include <optional>
#include <string>
#include <string_view>

namespace crimson::editor
{
    struct SourcePlace
    {
        std::string Path; // as the compiler names the file
        int Line = 1;
    };

    // Where the first error of a logged shader compile error is, or none for any other message
    [[nodiscard]] std::optional<SourcePlace> FindShaderError(std::string_view message);
}
