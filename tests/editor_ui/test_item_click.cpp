#include <catch2/catch_test_macros.hpp>

#include <utility>

#include <imgui.h>

#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/pages.hpp"
#include "crimson/editor/ui/widgets.hpp"

#include "support/imgui_context.hpp"

namespace ui = crimson::editor::ui;

namespace
{
    constexpr ImVec2 kOnIt(60.0f, 25.0f);
    constexpr ImVec2 kBesideIt(60.0f, 90.0f);

    // What is open over the item before the mouse is pressed
    enum class Popup { None, Beside, OnIt };

    // How many times an item was clicked, also while it is disabled, after the mouse was pressed at one place and let go at another
    int ClicksFor(bool disabled, const ImVec2& press, const ImVec2& release, Popup popup = Popup::None)
    {
        const crimson::tests::ImGuiContextGuard context;
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(400.0f, 300.0f);
        io.DeltaTime = 1.0f / 60.0f;

        int clicks = 0;
        bool opened = false;
        const auto frame = [&]
        {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
            {
                const ui::Disabled scope(disabled);
                const bool clicked = ui::ListRow("Item", { .Text = "Item", .Height = 40.0f }).Clicked;
                clicks += clicked || ui::item::ClickedWhileDisabled() ? 1 : 0;
            }

            if (popup != Popup::None && !std::exchange(opened, true))
                ImGui::OpenPopup("Popup");

            ImGui::SetNextWindowPos(popup == Popup::OnIt ? ImVec2(10.0f, 10.0f) : ImVec2(200.0f, 100.0f));
            ImGui::SetNextWindowSize(ImVec2(80.0f, 60.0f));
            if (ImGui::BeginPopup("Popup"))
            {
                // As a double click on an entry of the picker does
                if (popup == Popup::OnIt && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                    ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            ImGui::End();
            ImGui::EndFrame();
        };

        io.AddMousePosEvent(press.x, press.y);
        frame();
        frame();
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMousePosEvent(release.x, release.y);
        frame();
        io.AddMouseButtonEvent(0, false);
        frame();
        frame();
        return clicks;
    }
}

TEST_CASE("An item is clicked once also while it is disabled, and never by a press that wasn't on it", "[item click]")
{
    for (const bool disabled : { false, true })
    {
        INFO(disabled);
        CHECK(ClicksFor(disabled, kOnIt, kOnIt) == 1);
        CHECK(ClicksFor(disabled, kBesideIt, kOnIt) == 0);

        // The press is the popup's, which it closes
        CHECK(ClicksFor(disabled, kOnIt, kOnIt, Popup::Beside) == 0);
        CHECK(ClicksFor(disabled, kOnIt, kOnIt, Popup::OnIt) == 0);
    }
}

TEST_CASE("A list row is as wide as its window", "[item click]")
{
    const crimson::tests::ImGuiContextGuard context;
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(400.0f, 300.0f);
    io.DeltaTime = 1.0f / 60.0f;

    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
    ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ui::ListRow("First", { .Text = "First" });
    CHECK(ImGui::GetItemRectMin().x == 0.0f);
    CHECK(ImGui::GetItemRectMax().x == 300.0f);
    const float bottom = ImGui::GetItemRectMax().y;

    // Rows follow each other with nothing between them
    ui::ListRow("Second", { .Text = "Second" });
    CHECK(ImGui::GetItemRectMin().y == bottom);
    ImGui::End();
    ImGui::EndFrame();
}

TEST_CASE("A key that only shows leaves the click on it to its line", "[item click]")
{
    for (const bool inert : { true, false })
    {
        INFO(inert);
        const crimson::tests::ImGuiContextGuard context;
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(400.0f, 300.0f);
        io.DeltaTime = 1.0f / 60.0f;

        int lineClicks = 0;
        int keyClicks = 0;
        ImVec2 key;
        const auto frame = [&]
        {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
            {
                const ui::page::Line line("##Line", { .Height = 45.0f, .Lights = true });
                line.At(40.0f, 20.0f);
                keyClicks += ui::page::KeyCap("##Cap", "W", { .Inert = inert }).Clicked ? 1 : 0;
                key = ImGui::GetItemRectMin();
                lineClicks += line.Clicked() ? 1 : 0;
            }
            ImGui::End();
            ImGui::EndFrame();
        };

        frame();
        io.AddMousePosEvent(key.x + 5.0f, key.y + 5.0f);
        frame();
        frame();
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMouseButtonEvent(0, false);
        frame();
        frame();

        CHECK(lineClicks == (inert ? 1 : 0));
        CHECK(keyClicks == (inert ? 0 : 1));
    }
}
