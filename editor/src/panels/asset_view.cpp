#include "crimson_editor/panels/asset_view.hpp"

#include "crimson_editor/panels/component_fields.hpp"
#include "crimson_editor/ui/property_fields.hpp"

namespace crimson::editor
{
    bool DrawDocumentFields(EditorContext& context, const char* tableId, std::span<const FieldInfo> fields, void* document)
    {
        if (!ui::props::BeginTable(tableId))
            return false;

        const FieldWidgets widgets = MakeFieldWidgets(context);
        bool changed = false;

        for (const FieldInfo& field : fields)
        {
            if (field.Visible && !field.Visible(document))
                continue;

            changed = DrawField(field, document, widgets) || changed;
        }

        ui::props::EndTable();
        return changed;
    }

    void DrawImportButtons(EditorContext& context, const AssetInfo& info)
    {
        ui::Spacing();
        ui::Separator();

        // The settings an asset has been given are what it is edited to, so it is unsaved until they are applied
        const ui::Disabled disabled(info.ReadOnly || !context.Session.GetAssets().IsUnsaved(info.Id));
        const ui::Row row;

        if (ui::PrimaryButton("Apply"))
            context.ApplyImportSettings(info.Id);

        if (info.ReadOnly)
            ui::Tooltip("Built into the editor");

        if (ui::Button("Revert"))
            context.Reimport(info.Id);

        if (info.ReadOnly)
            ui::Tooltip("Built into the editor");
    }
}
