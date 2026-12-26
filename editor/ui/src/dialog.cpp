#include "crimson/editor/ui/dialog.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "controls.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "text_line.hpp"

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
        Space(look::DialogFieldAbove);
        DrawField("##Name", name, ImGui::GetContentRegionAvail().x);
        Status(problem);
    }

    bool Dialog::Field(std::string_view label, std::string& value)
    {
        Label(label);

        const IdScope scope(label);
        return DrawField("##Field", value, ImGui::GetContentRegionAvail().x);
    }

    bool Dialog::Folder(std::string_view label, std::string& folder, const std::function<std::optional<std::string>()>& browse)
    {
        Label(label);

        const IdScope scope(label);
        const float gap = ImGui::GetStyle().ItemSpacing.x;
        const float button = ImGui::CalcTextSize("Browse").x + theme::Scaled(look::ButtonPadding) * 2.0f;
        const float top = ImGui::GetCursorPosY();

        bool changed = DrawField("##Folder", folder, ImGui::GetContentRegionAvail().x - gap - button);
        const float below = ImGui::GetCursorPosY();

        // A button is higher than a field, so the two share their middle
        ImGui::SameLine(0.0f, gap);
        ImGui::SetCursorPosY(top + std::round(theme::Scaled(look::FieldHeight - look::ButtonHeight) * 0.5f));

        if (DialogButtonControl("Browse", false, std::nullopt))
        {
            if (std::optional<std::string> picked = browse())
            {
                folder = std::move(*picked);
                changed = true;
            }
        }

        ImGui::SetCursorPosY(below);
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        return changed;
    }

    void Dialog::Status(std::string_view problem, std::string_view note)
    {
        m_mainOff = !problem.empty();

        Space(look::DialogProblemAbove);

        const FontScope small(theme::FontSmall);
        const float line = theme::Scaled(look::DialogProblemLine);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const std::string_view text = problem.empty() ? note : problem;
        const Color color = problem.empty() ? theme::TextMuted : theme::Warning;

        float y = at.y + std::round((line - ImGui::GetFontSize()) * 0.5f);
        const int lines = ForWrappedLines(text, ImGui::GetContentRegionAvail().x, [&](const char* begin, const char* end)
        {
            ImGui::GetWindowDrawList()->AddText(ImVec2(at.x, std::round(y)), ToImU32(color), begin, end);
            y += line;
        });

        // Room for one line also while there is nothing to say, so what is below stays where it is
        ImGui::Dummy(ImVec2(0.0f, line * static_cast<float>(std::max(lines, 1))));
    }

    void Dialog::Label(std::string_view label)
    {
        Space(look::DialogFieldAbove);
        Text(label, TextStyle::Muted);
        Space(look::DialogProblemAbove);
    }

    bool Dialog::DrawField(const char* id, std::string& value, float width)
    {
        if (!std::exchange(m_hasField, true) && m_modal.IsAppearing())
            ImGui::SetKeyboardFocusHere();

        const ImVec2 min = ImGui::GetCursorScreenPos();
        const ImVec2 max(min.x + width, min.y + std::round(theme::Scaled(look::FieldHeight)));

        ImGui::GetWindowDrawList()->AddRectFilled(min, max, ToImU32(look::SearchBackground), theme::Scaled(look::Radius));

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(theme::Scaled(theme::SpaceS + 2.0f), (max.y - min.y - ImGui::GetFontSize()) * 0.5f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32_BLACK_TRANS);
        ImGui::SetNextItemWidth(width);
        const bool changed = StringField(id, "", value);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();

        // The focus frame is the field's that has the keyboard
        const Color border = ImGui::IsItemActive() ? look::Focus : theme::Border;
        ImGui::GetWindowDrawList()->AddRect(min, max, ToImU32(border), theme::Scaled(look::Radius), ImDrawFlags_None, theme::Scaled(theme::BorderSize));

        return changed;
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
