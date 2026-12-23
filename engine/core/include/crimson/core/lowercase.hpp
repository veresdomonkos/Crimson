#pragma once
#include <algorithm>
#include <cctype>
#include <string>

namespace crimson
{
    // The text with its ASCII letters in lower case, to compare or search it without regard to case. Others stay as they are.
    [[nodiscard]] inline std::string Lowercase(std::string text)
    {
        std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    }
}
