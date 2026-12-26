#include "crimson/editor/shader_error.hpp"

#include <charconv>

namespace crimson::editor
{
    std::optional<SourcePlace> FindShaderError(std::string_view message)
    {
        constexpr std::string_view kShader = "[Shader] ";
        constexpr std::string_view kError = "ERROR: ";

        if (!message.starts_with(kShader))
            return std::nullopt;

        const size_t error = message.find(kError);
        if (error == std::string_view::npos)
            return std::nullopt;

        const std::string_view line = message.substr(error + kError.size(), message.find('\n', error) - error - kError.size());

        // The path ends at the first colon with a number and another colon after it
        for (size_t colon = line.find(':'); colon != std::string_view::npos; colon = line.find(':', colon + 1))
        {
            const char* first = line.data() + colon + 1;
            const char* last = line.data() + line.size();

            int number = 0;
            const auto [end, result] = std::from_chars(first, last, number);

            if (result == std::errc{} && end != last && *end == ':' && colon > 0)
                return SourcePlace{ std::string(line.substr(0, colon)), number };
        }

        return std::nullopt;
    }
}
