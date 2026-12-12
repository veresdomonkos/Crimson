#include "crimson_editor/panels/texture_sections.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>

#include <crimson/core/file_read.hpp>

#include "crimson_editor/editor_context.hpp"
#include "crimson_editor/ui/layout.hpp"
#include "crimson_editor/ui/property_fields.hpp"
#include "crimson_editor/ui/widgets.hpp"

namespace crimson::editor
{
    std::string FormatFileSize(std::uintmax_t bytes)
    {
        if (bytes < 1024)
            return std::to_string(bytes) + " B";

        if (bytes < 1024 * 1024)
            return std::to_string(bytes / 1024) + " KB";

        return std::to_string(bytes / (1024 * 1024)) + " MB";
    }

    void TexturePreviewSection::ReadSource(AssetDraw<Texture>& draw)
    {
        m_read = true;

        const std::filesystem::path path = draw.Context.Session.GetAssets().Database().GetFilePath(draw.Id);

        const std::optional<std::string> contents = ReadFile(path);
        if (!contents)
            return;

        m_fileSize = contents->size();
        m_size = textures::ReadImageSize(std::as_bytes(std::span(*contents)));
    }

    bool TexturePreviewSection::Draw(AssetDraw<Texture>& draw)
    {
        if (!m_read)
            ReadSource(draw);

        const float available = ui::Available().x;
        const float aspect = m_size && m_size->second > 0
            ? static_cast<float>(m_size->first) / static_cast<float>(m_size->second)
            : 1.0f;

        // Tall images fit a square box (capped) so they don't push the details far down; wide ones fill the width.
        constexpr float MaxTallHeight = 512.0f;
        glm::vec2 size(available, available / aspect);
        if (aspect < 1.0f)
        {
            size.y = std::min(available, MaxTallHeight);
            size.x = size.y * aspect;
        }

        if (const TextureHandle preview = draw.Context.Thumbnails.Get(draw.Id))
        {
            ui::SetCursor(ui::Cursor() + glm::vec2((available - size.x) * 0.5f, 0.0f));
            ui::Image(preview, size);
        }
        else
            ui::Text("This image can't be read, see the console", ui::TextStyle::Muted);

        ui::Spacing();

        if (ui::props::BeginTable("##TextureDetails"))
        {
            if (m_size)
                ui::props::Text("Size", std::to_string(m_size->first) + " x " + std::to_string(m_size->second));

            ui::props::Text("File", FormatFileSize(m_fileSize));
            ui::props::EndTable();
        }

        return false;
    }
}
