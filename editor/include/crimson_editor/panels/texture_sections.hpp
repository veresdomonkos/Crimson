#pragma once
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

#include <crimson/asset_manager/assets/texture.hpp>

#include "crimson_editor/panels/asset_type_registry.hpp"

namespace crimson::editor
{
    // How big a file is, as it is written in the Inspector
    [[nodiscard]] std::string FormatFileSize(std::uintmax_t bytes);

    // The image as it is stored, and its size and the size of its file. They are read from the file once, the first time it
    // is drawn: the section is made for one texture.
    class TexturePreviewSection final : public AssetSection<Texture>
    {
    public:
        [[nodiscard]] std::string_view Title() const override { return "Preview"; }
        bool Draw(AssetDraw<Texture>& draw) override;
    private:
        void ReadSource(AssetDraw<Texture>& draw);

        bool m_read = false;
        std::optional<std::pair<int, int>> m_size;
        std::uintmax_t m_fileSize = 0;
    };
}
