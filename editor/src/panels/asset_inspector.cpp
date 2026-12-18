#include "crimson_editor/panels/asset_inspector.hpp"

#include <string>

#include "crimson_editor/panels/asset_look.hpp"
#include "crimson_editor/panels/asset_tiles.hpp"
#include "crimson_editor/ui/editor_theme.hpp"
#include "crimson_editor/ui/layout.hpp"
#include "crimson_editor/ui/widgets.hpp"

namespace crimson::editor
{
    void AssetInspector::Draw(AssetID id)
    {
        const AssetInfo* info = m_context.Session.GetAssets().Database().GetInfo(id);
        if (!info)
        {
            ui::Text("Nothing selected", ui::TextStyle::Muted);
            return;
        }

        if (!m_view || !m_view->IsFor(id))
        {
            if (m_view)
                m_view->Leave();

            m_view.emplace(m_context, id);
        }

        DrawHeader(*info);
        m_view->Draw();
    }

    void AssetInspector::Leave()
    {
        if (m_view)
            m_view->Leave();

        m_view.reset();
    }

    void AssetInspector::DrawHeader(const AssetInfo& info)
    {
        const AssetManager& assets = m_context.Session.GetAssets();
        const TypeRegistry& types = assets.Types();

        // A sub-asset is called after its source, then what the source calls it
        const std::string name = AssetDisplayName(info);

        // The asset's icon in its type's color, as the Assets panel shows it, then its name
        {
            ui::Row row;
            ui::Text(AssetIcon(types, info.Type), AssetColor(types, info.Type));

            row.Gap(ui::InnerSpacing().x * 2.0f);
            const ui::BoldScope bold;
            ui::Text(assets.IsUnsaved(info.Id) ? name + " *" : name);
        }

        // What it is and where, in a smaller muted line
        {
            const ui::FontScope small(ui::theme::FontSmall);
            const std::string where = info.IsSubAsset() ? "made by its source" : info.ReadOnly ? "engine, read-only" : info.Path;

            ui::WrappedText(std::string(types.NameOf(info.Type)) + "  \xC2\xB7  " + where, ui::theme::TextMuted);
        }

        ui::Spacing();
    }
}
