#include <crimson/core/file_read.hpp>

#include <fstream>
#include <iterator>

namespace crimson
{
    std::optional<std::string> ReadFile(const std::filesystem::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        if (!stream)
            return std::nullopt;

        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }
}
