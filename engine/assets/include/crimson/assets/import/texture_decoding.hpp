#pragma once
#include <optional>
#include <string_view>

#include "crimson/assets/import_source.hpp"
#include "crimson/assets/texture.hpp"

namespace crimson
{
    // The image in the bytes of a file, decoded, or what an import of the same bytes kept of it. Nothing, with the failure
    // logged, if it can't be decoded. What the settings make of it besides, like whether it is sRGB, is for the caller to set.
    [[nodiscard]] std::optional<Texture> DecodeCached(ImportSource& source, std::string_view bytes, bool flipY);
}
