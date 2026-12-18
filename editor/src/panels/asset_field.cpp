#include "crimson_editor/panels/asset_field.hpp"

#include <algorithm>
#include <cmath>

#include "crimson_editor/panels/asset_drag.hpp"
#include "crimson_editor/panels/asset_look.hpp"
#include "crimson_editor/inspector/type_plugin.hpp"
#include "crimson_editor/panels/asset_tiles.hpp"
#include "crimson_editor/ui/editor_theme.hpp"
#include "crimson_editor/ui/icons.hpp"
#include "crimson_editor/ui/input.hpp"
#include "crimson_editor/ui/layout.hpp"
#include "crimson_editor/ui/painter.hpp"
#include "crimson_editor/ui/widgets.hpp"

namespace crimson::editor
{
    std::string AssetFieldText(const AssetDatabase& assets, AssetID id, AssetType type, AssetID within)
    {
        if (const AssetInfo* info = assets.GetInfo(id))
        {
            // Among its source's own fields the sub-asset that is the source's own import is said to be so
            if (within && info->Source == within)
                return info->SubName + " (imported)";

            return AssetDisplayName(*info);
        }

        if (const MissingAssetRef* missing = assets.GetMissing(id))
        {
            if (missing->Path.empty())
                return "Missing: " + id.ToString();

            // A sub-asset's path is its source's, then '#' and its name. Only the path is kept, so a name with a '#'
            // reads right and a source file with one doesn't.
            const size_t hash = missing->Path.find('#');
            if (hash == std::string::npos)
                return "Missing: " + missing->Path;

            return "Missing: " + missing->Path.substr(hash + 1) + " (" + missing->Path.substr(0, hash) + ")";
        }

        return id ? "Missing" : "None (" + std::string(assets.Types().NameOf(type)) + ")";
    }

    bool AssetField(const char* id, EditorContext& context, AssetType type, AssetID& current, AssetID whenEmpty, AssetFieldOptions options)
    {
        const AssetDatabase& assets = context.Session.GetAssets().Database();

        const ui::WidgetId owner = ui::IdOf(id);
        const float height = ui::FrameHeight();
        const float rounding = ui::FrameRounding();

        // One frame holds the icon, the name and the picker button, which is drawn over its right end. The frame is the
        // drop target, so its highlight covers all of it.
        const bool frameClicked = ui::HitArea(id, glm::vec2(std::max(ui::ItemWidth(), height * 2.0f), height), true);
        const bool frameHovered = ui::item::Hovered();
        const ui::Rect frame = ui::item::Bounds();

        const AssetID dropped = options.ReadOnly ? AssetID{} : asset_drag::AcceptOnLastItem(assets, type, ui::drag_drop::DropLook::None);

        // A field that can't be changed has no button to open the picker
        const float nameRight = options.ReadOnly ? frame.Max.x : frame.Max.x - height;
        const bool overName = ui::input::MousePosition().x < nameRight;
        const bool hovered = frameHovered && overName;

        // What it shows, which is what an empty one uses if it says so. Choices are compared with what is stored.
        const bool showsFallback = !current && whenEmpty;
        const AssetID shown = showsFallback ? whenEmpty : current;

        const AssetInfo* info = assets.GetInfo(shown);
        const bool missing = assets.IsMissing(shown);

        if (frameClicked && overName && shown)
            context.ShowAsset(shown);

        if (hovered)
        {
            if (missing)
                ui::Tooltip("The file isn't there. The reference is kept, and works again once it is back.", ui::TooltipDelay::None);
            else if (showsFallback)
                ui::Tooltip("Empty, so it uses " + (info ? AssetTooltip(*info) : std::string("nothing")), ui::TooltipDelay::None);
            else if (info)
                ui::Tooltip(AssetTooltip(*info), ui::TooltipDelay::None);
        }

        ui::Painter painter;
        painter.FillRect(frame, hovered ? ui::theme::Hover : ui::theme::FrameBackground, rounding);

        if (context.Picker.IsOpenFor(owner))
            painter.StrokeRect(frame, ui::theme::Accent, rounding, ui::theme::Scaled(ui::theme::BorderSize));

        // Icons are as big as the text, in a box of that size at the middle of their square
        const float iconSize = ui::FontSize();
        const auto drawIcon = [&](float left, const char* icon, ui::Color color)
        {
            const glm::vec2 center(left + height * 0.5f, frame.Min.y + height * 0.5f);
            painter.Icon(ui::Rect{ center - glm::vec2(iconSize * 0.5f), center + glm::vec2(iconSize * 0.5f) }, icon, color);
        };

        if (!options.ReadOnly)
        {
            // The picker button, a square at the right end whose icon is centered by what it draws
            const ui::Rect button{ glm::vec2(nameRight, frame.Min.y), frame.Max };

            ui::SetCursor(button.Min);
            const bool pickerClicked = [&]
            {
                const ui::IdScope scope(id);
                return ui::HitArea("##Pick", glm::vec2(height, height));
            }();

            if (pickerClicked)
                context.Picker.Open(owner, type, shown, glm::vec2(frame.Min.x, frame.Max.y));

            if (ui::item::Hovered())
                painter.FillRect(button, ui::item::Active() ? ui::theme::Pressed : ui::theme::Hover, rounding, ui::Corners::Right);

            drawIcon(nameRight, ui::icons::kPicker, ui::theme::Text);
        }

        // Not for a missing one, as the empty thumbnail would be kept after the file is back
        const TextureHandle picture = info ? context.Plugins.Thumbnail(*info, context) : TextureHandle{};

        if (picture)
        {
            const float inset = std::round(ui::FramePadding().y * 0.5f);
            const float side = height - inset * 2.0f;
            painter.Image(picture, ui::Rect{ frame.Min + glm::vec2(inset), frame.Min + glm::vec2(inset + side) });
        }
        else
        {
            drawIcon(frame.Min.x, AssetIcon(assets.Types(), type), AssetColor(assets.Types(), type));
        }

        // Grey is for what can't be changed, so an empty field or an engine asset is plain text
        const ui::Color textColor = missing ? ui::theme::Warning : options.ReadOnly ? ui::theme::TextMuted : ui::theme::Text;
        const std::string text = AssetFieldText(assets, shown, type, options.Within);

        {
            const ui::ClipScope clip(ui::Rect{ frame.Min, glm::vec2(nameRight, frame.Max.y) });
            const glm::vec2 textPosition(frame.Min.x + height, frame.Min.y + ui::FramePadding().y);
            painter.Text(textPosition, textColor, text);

            // Where a sub-asset is from, unless the field is among its source's own
            if (info && info->IsSubAsset() && !(options.Within && info->Source == options.Within))
                painter.Text(textPosition + glm::vec2(ui::TextSize(text).x + ui::InnerSpacing().x, 0.0f), ui::theme::TextMuted, AssetSourceName(*info));
        }

        if (!options.ReadOnly)
            asset_drag::DrawDropHighlight(assets, type, frame, rounding);

        bool changed = false;

        if (dropped && dropped != current)
        {
            current = dropped;
            changed = true;
        }

        if (const std::optional<AssetID> picked = context.Picker.TakeChoice(owner); picked && *picked != current)
        {
            current = *picked;
            changed = true;
        }

        return changed;
    }
}
