#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include "imgui_platform.hpp"
#include "look.hpp"
#include "dock_targets.hpp"
#include "imgui_convert.hpp"
#include "rescale.hpp"
#include "theme_style.hpp"
#include "window_resize.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/workspace.hpp"
#include "support/fake_window.hpp"
#include "support/imgui_context.hpp"

using namespace crimson;
using namespace crimson::editor::ui;
using namespace crimson::tests;

namespace
{
    class EmptyPanel : public Panel
    {
    public:
        explicit EmptyPanel(PanelInfo info) : Panel(std::move(info)) {}
    protected:
        void Draw() override {}
    };

    // The editor's docked panels in a window of a size, drawn without a GPU the way the UI host draws them
    struct Editor
    {
        explicit Editor(uint32_t width = 1600, uint32_t height = 900, const std::string& savedLayout = {})
        {
            theme::Apply();
            Screen.SetSize(width, height);

            if (!savedLayout.empty())
                ImGui::LoadIniSettingsFromMemory(savedLayout.c_str(), savedLayout.size());

            Add("Scene", DockSlot::Center, 0);
            Add("Game", DockSlot::Center, 1);
            Add("Hierarchy", DockSlot::Left, 0);
            Add("Assets", DockSlot::Bottom, 0);
            Add("Console", DockSlot::Bottom, 1);
            Add("Inspector", DockSlot::Right, 0);
            Add("Scene Settings", DockSlot::Right, 1);

            Workspace.SetStatus([] { return StatusLine{ .Message = "Saved", .Errors = 1, .Info = "Vulkan" }; });
            Run(3);
        }

        void Add(const char* title, DockSlot slot, int order)
        {
            Panels.push_back(&Workspace.AddPanel<EmptyPanel>(PanelInfo{ .Title = title, .Slot = slot, .TabOrder = order }));
        }

        void Run(int count = 1)
        {
            for (int i = 0; i < count; ++i)
            {
                Platform.NewFrame(1.0f / 60.0f);
                ImGui::NewFrame();
                FollowWindowSize(DisplaySize);
                Workspace.Draw();
                ImGui::EndFrame();
            }
        }

        void Resize(uint32_t width, uint32_t height, int frames = 1)
        {
            Screen.SetSize(width, height);
            Run(frames);
        }

        static ImGuiDockNode& Node(const char* panel)
        {
            const ImGuiWindow* window = ImGui::FindWindowByName(panel);
            REQUIRE(window);
            REQUIRE(window->DockNode);
            return *window->DockNode;
        }

        // Left, right and bottom widths and heights, and the Scene's size
        static std::array<float, 5> Sizes()
        {
            return { Node("Hierarchy").Size.x, Node("Inspector").Size.x, Node("Assets").Size.y, Node("Scene").Size.x, Node("Scene").Size.y };
        }

        static void Point(ImVec2 at)
        {
            ImGui::GetIO().AddMousePosEvent(at.x, at.y);
        }

        // Takes hold of the splitter at a panel's side and leaves the button down
        void Grab(ImVec2 splitter)
        {
            Point(splitter);
            Run(2);
            ImGui::GetIO().AddMouseButtonEvent(0, true);
            Run();
        }

        void Release()
        {
            ImGui::GetIO().AddMouseButtonEvent(0, false);
            Run(2);
        }

        void Drag(ImVec2 from, ImVec2 to)
        {
            Grab(from);
            Point(to);
            Run(2);
            Release();
        }

        static ImVec2 LeftSplitter() { const ImGuiDockNode& node = Node("Hierarchy"); return { node.Pos.x + node.Size.x, node.Pos.y + node.Size.y * 0.5f }; }
        static ImVec2 RightSplitter() { const ImGuiDockNode& node = Node("Inspector"); return { node.Pos.x - 1.0f, node.Pos.y + node.Size.y * 0.5f }; }
        static ImVec2 BottomSplitter() { const ImGuiDockNode& node = Node("Assets"); return { node.Pos.x + node.Size.x * 0.5f, node.Pos.y - 1.0f }; }

        ImGuiContextGuard Context;
        FakeWindow Screen;
        ImGuiPlatform Platform{ Screen };
        crimson::editor::ui::Workspace Workspace;
        std::vector<Panel*> Panels;
        ImVec2 DisplaySize{ 0.0f, 0.0f };
    };

    void CheckLeastSizes()
    {
        CHECK(Editor::Node("Hierarchy").Size.x >= look::MinPanelWidth);
        CHECK(Editor::Node("Inspector").Size.x >= look::MinRightWidth);
        CHECK(Editor::Node("Assets").Size.y >= look::MinPanelHeight);
        CHECK(Editor::Node("Scene").Size.x >= look::MinCenterWidth);
        CHECK(Editor::Node("Scene").Size.y >= look::MinCenterHeight);
    }

    // The nodes cover the window between the two lines, with nothing stretched or left over
    void CheckFills(float width, float height)
    {
        const ImGuiDockNode& left = Editor::Node("Hierarchy");
        const ImGuiDockNode& right = Editor::Node("Inspector");
        const ImGuiDockNode& center = Editor::Node("Scene");
        const ImGuiDockNode& bottom = Editor::Node("Assets");
        const float high = height - look::TopLineHeight - look::StatusLineHeight - 2.0f;

        CHECK(left.Size.x + 1.0f + center.Size.x + 1.0f + right.Size.x == width);
        CHECK(bottom.Size.x + 1.0f + right.Size.x == width);
        CHECK(center.Size.y + 1.0f + bottom.Size.y == high);
        CHECK(left.Size.y == center.Size.y);
        CHECK(right.Size.y == high);
    }
}

TEST_CASE("The default layout has the mockup's sizes", "[editor][docking]")
{
    Editor editor;

    CHECK(Editor::Sizes() == std::array{ 270.0f, 370.0f, 289.0f, 958.0f, 542.0f });
    CHECK(Editor::Node("Hierarchy").Pos.y == look::TopLineHeight + 1.0f);
    CheckFills(1600.0f, 900.0f);
}

TEST_CASE("No splitter drags a panel under its least size, and nothing moves while it is held there", "[editor][docking]")
{
    Editor editor;

    struct Edge
    {
        const char* Name;
        ImVec2 (*Splitter)();
        ImVec2 Way; // toward where the pointer is pulled
    };

    const Edge edge = GENERATE(
        Edge{ "left edge to the left", &Editor::LeftSplitter, { -1.0f, 0.0f } },
        Edge{ "left edge to the right", &Editor::LeftSplitter, { 1.0f, 0.0f } },
        Edge{ "right edge to the left", &Editor::RightSplitter, { -1.0f, 0.0f } },
        Edge{ "right edge to the right", &Editor::RightSplitter, { 1.0f, 0.0f } },
        Edge{ "bottom edge up", &Editor::BottomSplitter, { 0.0f, -1.0f } },
        Edge{ "bottom edge down", &Editor::BottomSplitter, { 0.0f, 1.0f } });

    CAPTURE(edge.Name);

    const ImVec2 start = edge.Splitter();
    editor.Grab(start);

    // Out past the window, a bit further each frame, with a shake once it is at its limit
    std::array<float, 5> before = Editor::Sizes();
    std::array<float, 5> atLimit{};

    for (int step = 1; step <= 60; ++step)
    {
        const float far = static_cast<float>(step * 40) + (step % 2) * 7.0f;
        Editor::Point(ImVec2(start.x + edge.Way.x * far, start.y + edge.Way.y * far));
        editor.Run();

        CheckLeastSizes();
        CheckFills(1600.0f, 900.0f);

        const std::array<float, 5> sizes = Editor::Sizes();

        if (step == 45)
            atLimit = sizes;
        else if (step > 45)
            CHECK(sizes == atLimit);

        before = sizes;
    }

    editor.Release();
    CHECK(Editor::Sizes() == before);
    CheckLeastSizes();

    // And back from the limit, to where it was taken
    editor.Drag(edge.Splitter(), start);
    CheckLeastSizes();
    CheckFills(1600.0f, 900.0f);
}

TEST_CASE("The sides keep their pixels when the window is resized, and going back restores the layout", "[editor][docking]")
{
    Editor editor(1920, 1080);

    const bool wide = GENERATE(false, true);
    CAPTURE(wide);

    if (wide)
    {
        editor.Drag(Editor::LeftSplitter(), ImVec2(520.0f, 500.0f));
        editor.Drag(Editor::RightSplitter(), ImVec2(1300.0f, 500.0f));
    }

    const std::array<float, 5> large = Editor::Sizes();

    for (int round = 0; round < 10; ++round)
    {
        // The first frame after the change is already right
        editor.Resize(1280, 720);
        CheckFills(1280.0f, 720.0f);
        CheckLeastSizes();

        const std::array<float, 5> small = Editor::Sizes();
        editor.Run(3);
        CHECK(Editor::Sizes() == small);

        if (!wide)
        {
            CHECK(small[0] == large[0]);
            CHECK(small[1] == large[1]);
            CHECK(small[2] == large[2]);
        }

        editor.Resize(1920, 1080);
        CheckFills(1920.0f, 1080.0f);
        CHECK(Editor::Sizes() == large);
        editor.Run(3);
        CHECK(Editor::Sizes() == large);
    }
}

TEST_CASE("In a tight window the sides give way to their least before the Scene does", "[editor][docking]")
{
    Editor editor;
    const std::array<float, 5> large = Editor::Sizes();

    // Not enough for both sides as they are: the right one first, and the Scene at its least
    editor.Resize(1000, 700);
    CHECK(Editor::Node("Scene").Size.x == look::MinCenterWidth);
    CHECK(Editor::Node("Hierarchy").Size.x == 270.0f);
    CHECK(Editor::Node("Inspector").Size.x == 310.0f);
    CheckFills(1000.0f, 700.0f);

    editor.Resize(900, 600);
    CheckLeastSizes();
    CheckFills(900.0f, 600.0f);

    // Smaller than the editor's own smallest window, which some window managers allow: the sides are at their least and the
    // Scene has what is left
    editor.Resize(800, 500);
    CHECK(Editor::Node("Hierarchy").Size.x == look::MinPanelWidth);
    CHECK(Editor::Node("Inspector").Size.x == look::MinRightWidth);
    CHECK(Editor::Node("Scene").Size.x == 800.0f - look::MinPanelWidth - look::MinRightWidth - 2.0f);
    CheckFills(800.0f, 500.0f);
    editor.Run(3);
    CheckFills(800.0f, 500.0f);

    editor.Resize(1600, 900);
    CHECK(Editor::Sizes() == large);
}

TEST_CASE("The tabs in front and the sizes are the same after a restart", "[editor][docking]")
{
    std::string layout;
    std::array<float, 5> sizes{};

    {
        Editor editor;
        editor.Panels[1]->Show(); // Game, in front of Scene
        editor.Run(3);
        editor.Panels[4]->Show(); // Console, in front of Assets
        editor.Run(3);
        editor.Drag(Editor::LeftSplitter(), ImVec2(330.0f, 400.0f));

        sizes = { Editor::Node("Hierarchy").Size.x, Editor::Node("Inspector").Size.x, Editor::Node("Console").Size.y,
                  Editor::Node("Game").Size.x, Editor::Node("Game").Size.y };
        layout = ImGui::SaveIniSettingsToMemory();
    }

    Editor editor(1600, 900, layout);
    editor.Run(3);

    CHECK_FALSE(editor.Panels[0]->IsVisible()); // Scene
    CHECK(editor.Panels[1]->IsVisible());       // Game
    CHECK_FALSE(editor.Panels[3]->IsVisible()); // Assets
    CHECK(editor.Panels[4]->IsVisible());       // Console
    CHECK(editor.Panels[5]->IsVisible());       // Inspector
    CHECK(Editor::Sizes() == sizes);
}

TEST_CASE("Resizing the window closes popups, and keeps dialogs open and centered", "[editor][docking]")
{
    Editor editor;

    bool popup = false;
    const auto frame = [&](bool open)
    {
        editor.Platform.NewFrame(1.0f / 60.0f);
        ImGui::NewFrame();
        FollowWindowSize(editor.DisplaySize);

        ImGui::Begin("Opener");
        if (open)
            ImGui::OpenPopup("Dialog");

        if (ImGui::BeginPopupModal("Dialog", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::Dummy(ImVec2(200.0f, 100.0f));

            if (open)
                ImGui::OpenPopup("Choices");

            popup = ImGui::BeginPopup("Choices");
            if (popup)
            {
                ImGui::Dummy(ImVec2(50.0f, 50.0f));
                ImGui::EndPopup();
            }

            ImGui::EndPopup();
        }

        ImGui::End();
        ImGui::EndFrame();
    };

    frame(true);
    frame(false);
    frame(false);
    REQUIRE(popup);

    editor.Screen.SetSize(1000, 700);
    frame(false);
    frame(false);

    CHECK_FALSE(popup);

    const ImGuiContext& context = *ImGui::GetCurrentContext();
    REQUIRE(context.OpenPopupStack.Size == 1);

    const ImGuiWindow& dialog = *context.OpenPopupStack[0].Window;
    CHECK(dialog.Pos.x == std::floor((1000.0f - dialog.Size.x) * 0.5f));
    CHECK(dialog.Pos.y == std::floor((700.0f - dialog.Size.y) * 0.5f));
}

TEST_CASE("The splitter under the pointer lights up wider than its line", "[editor][docking]")
{
    Editor editor;
    // What is drawn over all windows, which ImGui makes at its first use
    const auto* viewport = static_cast<ImGuiViewportP*>(ImGui::GetMainViewport());
    editor.Run();
    CHECK(viewport->BgFgDrawLists[1] == nullptr);

    const float line = Editor::Node("Hierarchy").Size.x;
    Editor::Point(Editor::LeftSplitter());
    editor.Run(2);

    REQUIRE(viewport->BgFgDrawLists[1]);
    const ImDrawList& over = *viewport->BgFgDrawLists[1];
    REQUIRE(over.VtxBuffer.Size > 0);

    float first = FLT_MAX;
    float last = 0.0f;
    for (const ImDrawVert& vertex : over.VtxBuffer)
    {
        first = std::min(first, vertex.pos.x);
        last = std::max(last, vertex.pos.x);
    }

    CHECK(first == line - 2.0f);
    CHECK(last == line + 3.0f);
}

TEST_CASE("The default layout takes Assets and Console to the left edge, under the Hierarchy", "[editor][docking]")
{
    const Editor editor;

    const ImGuiDockNode& hierarchy = Editor::Node("Hierarchy");
    const ImGuiDockNode& assets = Editor::Node("Assets");

    CHECK(assets.Pos.x == 0.0f);
    CHECK(Editor::Node("Console").Pos.x == 0.0f);
    CHECK(assets.Pos.y >= hierarchy.Pos.y + hierarchy.Size.y);
    CHECK(assets.Size.x > hierarchy.Size.x + Editor::Node("Scene").Size.x);
}

TEST_CASE("The sizes of the docked panels follow the UI's scale", "[editor][docking]")
{
    Editor editor;
    const auto before = Editor::Sizes();

    theme::SetScale(1.25f);
    RescaleLayout(1.25f);
    editor.Resize(2000, 1125, 3);

    const auto after = Editor::Sizes();
    CHECK(std::abs(after[0] - before[0] * 1.25f) <= 2.0f);
    CHECK(std::abs(after[1] - before[1] * 1.25f) <= 2.0f);
    CHECK(std::abs(after[2] - before[2] * 1.25f) <= 2.0f);
}

// The Console's tab is taken and held at a place, with the button down
static void DragConsole(Editor& editor, ImVec2 to)
{
    const ImRect tab = ImGui::FindWindowByName("Console")->DC.DockTabItemRect;
    editor.Grab(tab.GetCenter());

    const ImVec2 from = tab.GetCenter();
    for (int step = 1; step <= 8; ++step)
    {
        const float t = static_cast<float>(step) / 8.0f;
        Editor::Point(ImVec2(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t));
        editor.Run();
    }

    editor.Run(2);
}

TEST_CASE("A panel that is let go on a docking target's place docks on that side", "[editor][docking]")
{
    Editor editor;
    const ImGuiDockNode& scene = Editor::Node("Scene");
    const ImVec2 middle(scene.Pos.x + scene.Size.x * 0.5f, scene.Pos.y + scene.Size.y * 0.5f);

    // Where the button to the right of the middle is drawn
    const ImVec2 button(middle.x + 50.0f, middle.y);
    DragConsole(editor, button);
    CHECK(IsDraggingWindow());

    // The preview is the only thing drawn in the accent's color with its alpha, and the button is where it was let go
    Color fill = look::Accent;
    fill.A = look::DockPreviewAlpha;
    ImRect preview(ImVec2(FLT_MAX, FLT_MAX), ImVec2(-FLT_MAX, -FLT_MAX));
    bool drawnThere = false;

    for (const ImDrawVert& vertex : ImGui::GetForegroundDrawList(ImGui::GetMainViewport())->VtxBuffer)
    {
        if (vertex.col == ToImU32(fill))
            preview.Add(vertex.pos);
        if (vertex.col == ToImU32(look::Selection))
            drawnThere = drawnThere || std::abs(vertex.pos.x - button.x) <= 18.0f;
    }

    CHECK(drawnThere);
    editor.Release();
    editor.Run(2);

    CHECK(Editor::Node("Console").Pos.x > Editor::Node("Scene").Pos.x);
    CHECK(Editor::Node("Console").Pos.y == Editor::Node("Scene").Pos.y);

    // Within the splitter's width of what the preview showed
    const ImGuiDockNode& docked = Editor::Node("Console");
    CHECK(std::abs(preview.Min.x - docked.Pos.x) <= 12.0f);
    CHECK(std::abs(preview.Max.x - (docked.Pos.x + docked.Size.x)) <= 12.0f);
    CHECK(std::abs(preview.Max.y - (docked.Pos.y + docked.Size.y)) <= 12.0f);
}

TEST_CASE("ImGui's own docking targets are never seen", "[editor][docking]")
{
    Editor editor;

    CHECK(ImGui::GetStyle().Colors[ImGuiCol_DockingPreview].w == 0.0f);
}

TEST_CASE("Reset Layout brings every dockable panel back to where and how it starts", "[editor][docking]")
{
    Editor editor;
    Panel& shadows = editor.Workspace.AddPanel<EmptyPanel>(PanelInfo{ .Title = "Shadow Map", .Slot = DockSlot::Right, .TabOrder = 2, .OpenAtStart = false });
    Panel& settings = editor.Workspace.AddPanel<EmptyPanel>(PanelInfo{ .Title = "Preferences", .Slot = DockSlot::Floating, .OpenAtStart = false });
    const auto before = Editor::Sizes();

    // One closed, one opened that starts closed, one taken out of the dock, and a window of settings left open
    editor.Panels[2]->Close(); // Hierarchy
    shadows.Show();
    settings.Show();
    editor.Run(3);
    ImGui::DockContextQueueUndockWindow(ImGui::GetCurrentContext(), ImGui::FindWindowByName("Console"));
    editor.Run(3);
    REQUIRE(ImGui::DockNodeGetRootNode(&Editor::Node("Console"))->IsFloatingNode());
    editor.Workspace.ToggleFill(*editor.Panels[5]); // Inspector

    editor.Workspace.ResetLayout();
    editor.Run(3);

    CHECK(editor.Workspace.Filled() == nullptr);
    CHECK(editor.Panels[2]->IsOpen());
    CHECK_FALSE(shadows.IsOpen());
    CHECK(settings.IsOpen());
    CHECK_FALSE(ImGui::DockNodeGetRootNode(&Editor::Node("Console"))->IsFloatingNode());
    CHECK(Editor::Node("Console").ID == Editor::Node("Assets").ID);
    CHECK(Editor::Sizes() == before);
}
