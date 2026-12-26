#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>

#include <crimson/assets/texture.hpp>
#include <crimson/core/file_read.hpp>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "plugins.hpp"

namespace crimson::editor
{
    namespace
    {
        std::string FormatFileSize(std::uintmax_t bytes)
        {
            if (bytes < 1024)
                return std::to_string(bytes) + " B";

            if (bytes < 1024 * 1024)
                return std::to_string(bytes / 1024) + " KB";

            return std::to_string(bytes / (1024 * 1024)) + " MB";
        }

        constexpr float kMostPreviewHeight = 240.0f; // at 100%

        class TextureAddon final : public InspectorAddon
        {
        public:
            void Sections(SectionList& sections, InspectorDraw& draw) override
            {
                if (!m_read)
                    Read(draw);

                sections.Add("", false, [this, &draw] { DrawPreview(draw); });
                sections.Add("Details", false, [this] { DrawDetails(); });
            }
        private:
            // The size and the file size, which are looked at once as they need the file
            void Read(InspectorDraw& draw)
            {
                m_read = true;

                const AssetManager& assets = draw.Editor.Session.GetAssets();
                const std::filesystem::path path = assets.Database().GetFilePath(draw.Asset->Id);

                // What an import made has no file, and is as large as the image it was imported as
                if (path.empty())
                {
                    if (const Texture* texture = assets.Find(assets.Database().As<Texture>(draw.Asset->Id)))
                        m_size = std::pair{ static_cast<int>(texture->Width), static_cast<int>(texture->Height) };

                    return;
                }

                m_hasFile = true;

                const std::optional<std::string> contents = ReadFile(path);
                if (!contents)
                    return;

                m_fileSize = contents->size();
                m_size = textures::ReadImageSize(std::as_bytes(std::span(*contents)));
            }

            // As large as the width allows, but no taller than leaves room for what is under it, and in the middle
            void DrawPreview(InspectorDraw& draw)
            {
                const TextureID id = draw.Editor.Session.GetAssets().Database().As<Texture>(draw.Asset->Id);
                const TextureHandle preview = draw.Editor.Thumbnails.Get(id);

                if (!preview)
                {
                    // Not made until the Sync after it was asked for
                    if (draw.Editor.Thumbnails.Failed(id))
                        ui::props::Note("This image can't be read, see the console");

                    return;
                }

                const float available = ui::Available().x;
                const float aspect = m_size && m_size->second > 0 ? static_cast<float>(m_size->first) / static_cast<float>(m_size->second) : 1.0f;

                const float height = std::min(available / aspect, ui::theme::Scaled(kMostPreviewHeight));
                const float width = height * aspect;

                const glm::vec2 cursor = ui::Cursor();
                ui::SetCursor({ cursor.x + (available - width) * 0.5f, cursor.y });
                ui::Image(preview, glm::vec2(width, height));
                ui::Spacing();
            }

            void DrawDetails()
            {
                if (!ui::props::BeginRows("##TextureDetails"))
                    return;

                if (m_size)
                    ui::props::Text("Size", (std::to_string(m_size->first) + " x " + std::to_string(m_size->second)).c_str());

                if (m_hasFile)
                    ui::props::Text("File", FormatFileSize(m_fileSize).c_str());
                ui::props::EndRows();
            }

            bool m_read = false;
            bool m_hasFile = false;
            std::optional<std::pair<int, int>> m_size;
            std::uintmax_t m_fileSize = 0;
        };

        class TexturePlugin final : public TypePlugin
        {
        public:
            bool Handles(const TypeInfo& type) const override { return &type == &TypeOf<Texture>(); }
            std::unique_ptr<InspectorAddon> MakeAddon() const override { return std::make_unique<TextureAddon>(); }

            bool HasOpen() const override { return true; }
            bool ShowsPictureLarge() const override { return true; }

            // An engine texture has no file to open
            bool CanOpen(const AssetInfo& asset, EditorContext& editor) const override
            {
                return !editor.Session.GetAssets().Database().GetFilePath(asset.Id).empty();
            }

            void Open(const AssetInfo& asset, EditorContext& editor) const override { OpenOutside(asset, editor); }

            TextureHandle Thumbnail(const AssetInfo& asset, EditorContext& editor) const override
            {
                return editor.Thumbnails.Get(editor.Session.GetAssets().Database().As<Texture>(asset.Id));
            }
        };
    }

    std::unique_ptr<TypePlugin> MakeTexturePlugin()
    {
        return std::make_unique<TexturePlugin>();
    }
}
