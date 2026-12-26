#include "crimson/editor/ui/dialog.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "controls.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"

namespace crimson::editor::ui
{
    static void Space(float height)
    {
        ImGui::Dummy(ImVec2(0.0f, theme::Scaled(height)));
    }

    Dialog::Dialog(std::string_view title, std::string_view id, std::function<bool()> shown)
        : m_modal(title, id, std::move(shown), ModalOptions{ .FramedWidth = look::DialogWidth }), m_title(title)
    {
        if (!m_modal)
            return;

        // The gaps between its parts are each their own
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(theme::Scaled(theme::SpaceS), 0.0f));
        Space(look::DialogPaddingTop - look::DialogPaddingBottom + 3.0f);

        {
            const FontScope heading(Font::Bold, theme::FontHeading);
            Text(m_title);
        }

        Space(look::DialogTitleBelow + 2.0f);
    }

    Dialog::~Dialog()
    {
        if (m_modal)
            ImGui::PopStyleVar();
    }

    void Dialog::Paragraph(std::string_view text)
    {
        if (m_paragraphs > 0)
            Space(look::DialogParagraphGap);

        ui::Paragraph(text, m_paragraphs++ > 0 ? theme::TextMuted : theme::Text);
    }

    void Dialog::Name(std::string& name, std::string_view problem)
    {
        m_mainOff = !problem.empty();

        Space(look::DialogFieldAbove);

        if (m_modal.IsAppearing())
            ImGui::SetKeyboardFocusHere();

        const ImVec2 min = ImGui::GetCursorScreenPos();
        const ImVec2 max(min.x + ImGui::GetContentRegionAvail().x, min.y + std::round(theme::Scaled(look::FieldHeight)));

        ImGui::GetWindowDrawList()->AddRectFilled(min, max, ToImU32(look::SearchBackground), theme::Scaled(look::Radius));

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(theme::Scaled(theme::SpaceS + 2.0f), (max.y - min.y - ImGui::GetFontSize()) * 0.5f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32_BLACK_TRANS);
        ImGui::SetNextItemWidth(max.x - min.x);
        StringField("##Name", "", name);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();

        ImGui::GetWindowDrawList()->AddRect(min, max, ToImU32(look::Focus), theme::Scaled(look::Radius), ImDrawFlags_None, theme::Scaled(theme::BorderSize));

        Space(look::DialogProblemAbove);

        const FontScope small(theme::FontSmall);
        const float line = theme::Scaled(look::DialogProblemLine);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddText(ImVec2(at.x, std::round(at.y + (line - ImGui::GetFontSize()) * 0.5f)), ToImU32(theme::Warning),
            problem.data(), problem.data() + problem.size());
        ImGui::Dummy(ImVec2(0.0f, line));
    }

    std::optional<DialogRole> Dialog::Buttons(std::initializer_list<DialogButton> buttons)
    {
        const auto place = [](DialogRole role) { return role == DialogRole::Main ? 0 : role == DialogRole::Cancel ? 2 : 1; };

        std::vector<DialogButton> ordered(buttons);
        std::ranges::stable_sort(ordered, {}, [&](const DialogButton& button) { return place(button.Role); });

        Space(look::DialogButtonsAbove);

        std::optional<DialogRole> pressed;

        {
            const Row row;

            float width = ImGui::GetStyle().ItemSpacing.x * static_cast<float>(ordered.size() - 1);
            for (const DialogButton& button : ordered)
                width += ImGui::CalcTextSize(button.Label.data(), button.Label.data() + button.Label.size()).x + theme::Scaled(look::ButtonPadding) * 2.0f;

            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - width));

            for (const DialogButton& button : ordered)
            {
                const Disabled disabled(button.Role == DialogRole::Main && m_mainOff);

                if (DialogButtonControl(button.Label, button.Role == DialogRole::Main,
                                        button.Role == DialogRole::Delete ? std::optional(look::DialogDelete) : std::nullopt))
                    pressed = button.Role;
            }
        }

        // Not on the frame it opens in, as the key that opened it is still down
        if (!m_modal.IsAppearing() && ImGui::IsWindowFocused())
        {
            const auto has = [&](DialogRole role) { return std::ranges::contains(ordered, role, &DialogButton::Role); };

            if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
            {
                if (has(DialogRole::Main) && !m_mainOff)
                    pressed = DialogRole::Main;
            }
            else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && has(DialogRole::Cancel))
            {
                pressed = DialogRole::Cancel;
            }
        }

        return pressed;
    }
}
