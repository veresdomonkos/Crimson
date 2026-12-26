#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <vector>

#include <glm/vec2.hpp>
#include <imgui.h>

#include "crimson/editor/ui/drag_drop.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/widgets.hpp"

#include "theme_style.hpp"

#include "support/imgui_context.hpp"

using namespace crimson::editor::ui;

namespace
{
    // A parent that is open with a child under it, and another leaf, in a window that doesn't move
    struct TreeRig
    {
        crimson::tests::ImGuiContextGuard Context;
        std::vector<std::string> Clicked;
        std::vector<Rect> Rows; // of the last frame, as they are drawn
        bool ParentOpen = true;

        TreeRig()
        {
            ImGuiIO& io = ImGui::GetIO();
            io.DisplaySize = ImVec2(400.0f, 300.0f);
            io.DeltaTime = 1.0f / 60.0f;
            theme::Apply();
            Frame();
            Frame();
        }

        void Row(std::string_view name, bool leaf, bool& open)
        {
            const TreeRow row(name, TreeRowOptions{ .Label = name, .Leaf = leaf, .Open = open });

            if (row.Clicked())
                Clicked.emplace_back(name);

            Rows.push_back({ glm::vec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMin().y), glm::vec2(ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y) });
            drag_drop::Source("TEST", 1, name);
            if (row.Toggled())
                open = !open;

            if (row.IsOpen())
            {
                bool childOpen = false;
                Row("Child", true, childOpen);
            }
        }

        void Frame()
        {
            Rows.clear();

            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

            Row("Parent", false, ParentOpen);

            bool leafOpen = false;
            Row("Leaf", true, leafOpen);

            ImGui::End();
            ImGui::EndFrame();
        }

        // Where the names are, and where the arrow of a row is
        glm::vec2 Name(size_t row) const { return { Rows[row].Min.x + 80.0f, (Rows[row].Min.y + Rows[row].Max.y) * 0.5f }; }
        glm::vec2 Arrow(size_t row) const { return { Rows[row].Min.x + 16.0f, Name(row).y }; }

        void MoveTo(glm::vec2 position)
        {
            ImGui::GetIO().AddMousePosEvent(position.x, position.y);
            Frame();
            Frame();
        }

        void Press()
        {
            ImGui::GetIO().AddMouseButtonEvent(0, true);
            Frame();
        }

        void Release()
        {
            ImGui::GetIO().AddMouseButtonEvent(0, false);
            Frame();
            Frame();
        }
    };
}

TEST_CASE_METHOD(TreeRig, "A tree row is clicked when the mouse is let go on it, and not when it is pressed", "[tree row]")
{
    REQUIRE(Rows.size() == 3);

    SECTION("On a name")
    {
        MoveTo(Name(1));
        Press();
        Frame();
        CHECK(Clicked.empty());

        Release();
        CHECK(Clicked == std::vector<std::string>{ "Child" });
        CHECK(ParentOpen);
    }

    SECTION("On a row that can open")
    {
        MoveTo(Name(0));
        Press();
        Release();
        CHECK(Clicked == std::vector<std::string>{ "Parent" });
        CHECK(ParentOpen);
    }

    SECTION("Where a leaf would have its arrow")
    {
        MoveTo(Arrow(1));
        Press();
        CHECK(Clicked.empty());

        Release();
        CHECK(Clicked == std::vector<std::string>{ "Child" });
    }
}

TEST_CASE_METHOD(TreeRig, "A tree row that was dragged isn't clicked", "[tree row]")
{
    MoveTo(Name(0));
    Press();

    SECTION("Let go somewhere else")
    {
        MoveTo(glm::vec2(200.0f, 150.0f));
        Release();
        CHECK(Clicked.empty());
    }

    SECTION("Let go on another row")
    {
        MoveTo(Name(2));
        Release();
        CHECK(Clicked.empty());
    }

    SECTION("Brought back before it is let go")
    {
        MoveTo(glm::vec2(200.0f, 150.0f));
        MoveTo(Name(0));
        Release();
        CHECK(Clicked.empty());
    }
}

TEST_CASE_METHOD(TreeRig, "The arrow of a tree row opens and closes it without a click", "[tree row]")
{
    MoveTo(Arrow(0));

    Press();
    Release();
    CHECK_FALSE(ParentOpen);

    // Not a double click
    for (int frame = 0; frame < 60; ++frame)
        Frame();

    Press();
    Release();
    CHECK(ParentOpen);
    CHECK(Clicked.empty());
}
