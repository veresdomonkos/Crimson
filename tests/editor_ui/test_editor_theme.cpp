#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <imgui.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "support/imgui_context.hpp"
#include "theme_style.hpp"

using namespace crimson::editor::ui;

namespace
{
    // theme::Apply needs a context, but no window or GPU
    struct ImGuiContextGuard
    {
        ImGuiContextGuard() { ImGui::CreateContext(); }
        ~ImGuiContextGuard() { ImGui::DestroyContext(); }
        ImGuiContextGuard(const ImGuiContextGuard&) = delete;
        ImGuiContextGuard& operator=(const ImGuiContextGuard&) = delete;
    };

    bool IsGrey(const ImVec4& color)
    {
        const float lowest = std::min({ color.x, color.y, color.z });
        const float highest = std::max({ color.x, color.y, color.z });
        return highest - lowest <= 0.04f; // the greys are slightly cool
    }

    bool SameRgb(const ImVec4& a, const ImVec4& b)
    {
        return a.x == b.x && a.y == b.y && a.z == b.z;
    }

    // Relative luminance and contrast, as WCAG 2.2 defines them
    float Luminance(const Color& color)
    {
        const auto linear = [](float channel) { return channel <= 0.04045f ? channel / 12.92f : std::pow((channel + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * linear(color.R) + 0.7152f * linear(color.G) + 0.0722f * linear(color.B);
    }

    float Contrast(const Color& a, const Color& b)
    {
        // the list form returns values, the two-argument one references to the temporaries
        const auto [dark, light] = std::minmax({ Luminance(a), Luminance(b) });
        return (light + 0.05f) / (dark + 0.05f);
    }
}

TEST_CASE("The theme's hovers and presses are grey", "[editor][theme]")
{
    const ImGuiContextGuard context;
    theme::Apply();

    const ImVec4* colors = ImGui::GetStyle().Colors;

    for (const ImGuiCol slot : {
             ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_TabHovered,
             ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SeparatorHovered, ImGuiCol_SeparatorActive,
             ImGuiCol_ResizeGripHovered, ImGuiCol_ResizeGripActive })
    {
        INFO(ImGui::GetStyleColorName(slot));
        CHECK(IsGrey(colors[slot]));
    }
}

TEST_CASE("The accent appears only on selection, focus, ticks, the active tab line and drop targets", "[editor][theme]")
{
    const ImGuiContextGuard context;
    theme::Apply();

    const ImVec4* colors = ImGui::GetStyle().Colors;

    const std::vector<ImGuiCol> allowed = {
        ImGuiCol_Header, ImGuiCol_TabSelectedOverline, ImGuiCol_TabDimmedSelectedOverline, ImGuiCol_NavCursor, ImGuiCol_TextSelectedBg,
        ImGuiCol_DragDropTarget, ImGuiCol_DragDropTargetBg, ImGuiCol_DockingPreview, ImGuiCol_CheckMark
    };

    const ImVec4 accents[] = {
        ToImVec4(look::Accent), ToImVec4(look::Selection), ToImVec4(look::TextSelection), ToImVec4(look::Focus),
        ToImVec4(look::Tick), ToImVec4(look::MainButton), ToImVec4(look::MainButtonHover)
    };

    for (int slot = 0; slot < ImGuiCol_COUNT; ++slot)
    {
        if (std::find(allowed.begin(), allowed.end(), slot) != allowed.end())
            continue;

        INFO(ImGui::GetStyleColorName(slot));
        for (const ImVec4& accent : accents)
            CHECK_FALSE(SameRgb(colors[slot], accent));
    }
}

TEST_CASE("Body text is 13 to 14 px and follows the monitor's scale", "[editor][theme]")
{
    SECTION("At 100%")
    {
        const ImGuiContextGuard context;
        theme::Apply(1.0f);

        const ImGuiStyle& style = ImGui::GetStyle();
        CHECK(style.FontSizeBase >= 13.0f);
        CHECK(style.FontSizeBase <= 14.0f);
        CHECK(style.FontScaleDpi == 1.0f);

        REQUIRE(theme::FontOf(Font::Regular) != nullptr);
        REQUIRE(theme::FontOf(Font::Bold) != nullptr);
        CHECK(theme::FontOf(Font::Regular) != theme::FontOf(Font::Bold));
    }

    SECTION("At 200% the text is drawn larger rather than stretched")
    {
        const ImGuiContextGuard context;
        theme::Apply(2.0f);

        const ImGuiStyle& style = ImGui::GetStyle();
        CHECK(style.FontScaleDpi == 2.0f);
        CHECK(style.FontSizeBase == theme::FontBody);
        CHECK(theme::Scaled(theme::SpaceS) == theme::SpaceS * 2.0f);
    }
}

TEST_CASE("Body text is as large by its em as the font size says", "[editor][theme]")
{
    const crimson::tests::ImGuiContextGuard context;
    theme::Apply();

    ImFontBaked* body = theme::FontOf(Font::Regular)->GetFontBaked(theme::FontBody);

    // Plex's digits are all 0.6 em wide, and its capitals 0.7 em tall
    for (char digit = '0'; digit <= '9'; ++digit)
        CHECK(std::abs(body->FindGlyph(static_cast<ImWchar>(digit))->AdvanceX - 0.6f * theme::FontBody) < 0.01f);

    const ImFontGlyph* capital = body->FindGlyph('H');
    CHECK(std::abs((capital->Y1 - capital->Y0) - 0.7f * theme::FontBody) <= 1.0f);

    // The line stays as tall as the size, which the heights of rows and fields are made of
    ImGui::PushFont(theme::FontOf(Font::Regular), theme::FontBody);
    CHECK(ImGui::GetFontSize() == theme::FontBody);
    ImGui::PopFont();
}

TEST_CASE("Text reads on every surface", "[editor][theme]")
{
    constexpr float kReadable = 4.5f;

    // What text rests on. Muted text is also on these.
    const std::array surfaces = {
        theme::AppBackground, theme::PanelBackground, look::FrameBackground, theme::PopupBackground, look::Hover,
        look::Selection, look::TooltipBackground
    };

    for (const Color& surface : surfaces)
    {
        CHECK(Contrast(theme::Text, surface) >= kReadable);
        CHECK(Contrast(theme::TextMuted, surface) >= kReadable);
    }

    // What the pointer is on, for a moment
    for (const Color& surface : { look::FieldHover, look::Pressed, look::PartHover, look::FieldButtonHover })
    {
        CHECK(Contrast(theme::Text, surface) >= kReadable);
        CHECK(Contrast(look::MutedOnLit, surface) >= kReadable);
    }

    CHECK(Contrast(theme::TextOnAccent, look::MainButton) >= kReadable);
    CHECK(Contrast(theme::TextOnAccent, look::MainButtonHover) >= kReadable);
    CHECK(Contrast(theme::TextOnAccent, look::Selection) >= kReadable);
}

TEST_CASE("What can be clicked is at least 24 px", "[editor][theme]")
{
    for (const float size : { look::TreeRowHeight, look::FieldHeight, look::SearchHeight, look::ButtonHeight, look::AddButtonHeight,
             look::ToolWidth, look::ToolHeight, look::MenuLineHeight })
        CHECK(size >= look::MinClickSize);
}

TEST_CASE("Popups are rounder than the rest and every border is 1 px", "[editor][theme]")
{
    const auto roundings = [](const ImGuiStyle& style)
    {
        return std::vector<float>{ style.ChildRounding, style.FrameRounding, style.GrabRounding, style.ScrollbarRounding };
    };

    SECTION("At 100%")
    {
        const ImGuiContextGuard context;
        theme::Apply(1.0f);

        const ImGuiStyle& style = ImGui::GetStyle();
        for (const float rounding : roundings(style))
            CHECK(rounding == look::Radius);

        CHECK(style.PopupRounding == look::PopupRadius);
        CHECK(style.WindowRounding == look::DialogRadius);

        // A highlight takes the shape of what it is on, and the rounded targets draw their own
        CHECK(style.DragDropTargetRounding == 0.0f);
        CHECK(style.WindowBorderSize == theme::BorderSize);
        CHECK(style.ChildBorderSize == theme::BorderSize);
        CHECK(style.PopupBorderSize == theme::BorderSize);
        CHECK(style.DockingSeparatorSize == theme::BorderSize);
        CHECK(style.TabBarBorderSize == theme::BorderSize);
        CHECK(style.TabBarOverlineSize == 0.0f);
        CHECK(style.TabRounding == 0.0f);
    }

    SECTION("At 200% the corners grow with the screen")
    {
        const ImGuiContextGuard context;
        theme::Apply(2.0f);

        for (const float rounding : roundings(ImGui::GetStyle()))
            CHECK(rounding == look::Radius * 2.0f);
    }
}

TEST_CASE("Panels write out no colors, radii or font sizes", "[editor][theme]")
{
    const std::filesystem::path folder = std::filesystem::path(CRIMSON_SOURCE_DIR) / "editor" / "core" / "src" / "panels";
    REQUIRE(std::filesystem::is_directory(folder));

    const std::regex forbidden(
        R"(\bColor\s*[({]\s*-?[0-9.]|\bFromRgb\b|FontScope\s*\([^;]*,\s*-?[0-9.])");

    int checked = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder))
    {
        if (entry.path().extension() != ".cpp")
            continue;

        std::ifstream stream(entry.path(), std::ios::binary);
        REQUIRE(stream);
        std::stringstream text;
        text << stream.rdbuf();
        const std::string source = text.str();

        INFO(entry.path().filename().string());
        CHECK_FALSE(std::regex_search(source, forbidden));
        ++checked;
    }

    CHECK(checked > 10);
}
