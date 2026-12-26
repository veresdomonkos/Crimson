#pragma once
#include <cstdint>
#include <string_view>

namespace crimson::editor
{
    // The picture of a project's scene in its data folder, written when the project closes and shown by the project manager
    inline constexpr std::string_view kPreviewFile = "preview.png";
    inline constexpr uint32_t kPreviewWidth = 1280; // at most
}
