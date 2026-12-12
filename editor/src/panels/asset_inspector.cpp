#include "crimson_editor/panels/asset_inspector.hpp"

#include <filesystem>
#include <string>

#include "crimson_editor/ui/editor_theme.hpp"
#include "crimson_editor/ui/layout.hpp"
#include "crimson_editor/ui/widgets.hpp"

namespace crimson::editor
{
    void AssetInspector::Draw(AssetID id)
    {
        const AssetDatabase& database = m_context.Session.GetAssets().Database();

        const AssetInfo* info = database.GetInfo(id);
        if (!info)
        {
            Leave();
            ui::Text("Nothing selected", ui::TextStyle::Muted);
            return;
        }

        // The view is of one asset, so another one's is made when the selection moves
        if (!m_view || m_view->Asset() != id)
        {
            Leave();
            m_view = m_context.AssetTypes.MakeView(database, id);
        }

        DrawHeader(*info);

        if (m_view)
            m_view->Draw(m_context);
    }

    void AssetInspector::Leave()
    {
        if (!m_view)
            return;

        m_view->Leave(m_context);
        m_view.reset();
    }

    void AssetInspector::DrawHeader(const AssetInfo& info)
    {
        const std::string name = std::filesystem::path(info.Path).filename().string();

        // The asset's icon in its type's color, as the Assets panel shows it, then its name
        {
            ui::Row row;
            ui::Text(m_context.AssetTypes.IconOf(info.Type), m_context.AssetTypes.ColorOf(info.Type));

            row.Gap(ui::InnerSpacing().x * 2.0f);
            const ui::BoldScope bold;
            ui::Text(m_context.Session.GetAssets().IsUnsaved(info.Id) ? name + " *" : name);
        }

        // What it is and where, in a smaller muted line
        {
            const ui::FontScope small(ui::theme::FontSmall);
            const std::string where = info.ReadOnly ? "engine, read-only" : info.Path;

            ui::WrappedText(std::string(info.Type.Name()) + "  \xC2\xB7  " + where, ui::theme::TextMuted);
        }

        ui::Spacing();
    }
}
