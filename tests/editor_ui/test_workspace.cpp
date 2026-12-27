#include <optional>
#include <string>
#include <tuple>
#include <utility>

#include <catch2/catch_test_macros.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include "imgui_platform.hpp"
#include "theme_style.hpp"
#include "crimson/editor/ui/workspace.hpp"
#include "support/fake_window.hpp"
#include "support/imgui_context.hpp"

using namespace crimson;
using namespace crimson::editor::ui;
using namespace crimson::tests;

namespace
{
    // A panel that counts what the workspace does with it
    class CountingPanel : public Panel
    {
    public:
        explicit CountingPanel(PanelInfo info) : Panel(std::move(info)) {}

        void Add(Command command) { AddCommand(std::move(command)); }

        int Drawn = 0;
        int Opened = 0;
    protected:
        void Draw() override { ++Drawn; }
        void OnOpened() override { ++Opened; }
    };

    // A panel with a text field that has the keyboard from the start
    class TypingPanel : public CountingPanel
    {
    public:
        TypingPanel() : CountingPanel({ .Title = "Typing" }) {}
    protected:
        void Draw() override
        {
            CountingPanel::Draw();

            if (!m_focused)
            {
                ImGui::SetKeyboardFocusHere();
                m_focused = true;
            }

            ImGui::InputText("##Text", m_text, sizeof(m_text));
        }
    private:
        char m_text[32] = {};
        bool m_focused = false;
    };

    // A workspace in a context of its own, drawn without a GPU, and a keyboard
    struct Frames
    {
        void Run(int count = 1)
        {
            for (int i = 0; i < count; ++i)
            {
                Platform.NewFrame(1.0f / 60.0f);
                ImGui::NewFrame();
                Workspace.Draw();
                ImGui::EndFrame();
            }
        }

        // Each is in a frame of its own, as a route given to a shortcut starts the frame after. Where the key is doesn't matter
        // to a shortcut.
        void Press(Key key, KeyModifiers modifiers = KeyModifiers::None)
        {
            KeyPressEvent press(KeyPosition::A, key, modifiers, false);
            Platform.OnEvent(press);
            Run();

            KeyReleaseEvent release(KeyPosition::A, key, KeyModifiers::None);
            Platform.OnEvent(release);
            Run();
        }

        // A frame's text, a line for each row of what is drawn, which a menu that is open is part of
        std::string RunLogged()
        {
            Platform.NewFrame(1.0f / 60.0f);
            ImGui::NewFrame();
            ImGui::LogToBuffer();
            Workspace.Draw();
            std::string text = ImGui::GetCurrentContext()->LogBuffer.c_str();
            ImGui::LogFinish();
            ImGui::EndFrame();
            return text;
        }

        // Opens the first menu of the bar, which is where its items are drawn
        void OpenFirstMenu()
        {
            Run(2);
            ImGui::GetIO().AddMousePosEvent(60.0f, ImGui::GetFrameHeight() * 0.5f);
            Run();
            ImGui::GetIO().AddMouseButtonEvent(0, true);
            Run();
            ImGui::GetIO().AddMouseButtonEvent(0, false);
            Run(2);
        }

        ImGuiContextGuard Context;
        FakeWindow Screen;
        ImGuiPlatform Platform{ Screen };
        crimson::editor::ui::Workspace Workspace;
    };
}

TEST_CASE("A panel's shortcut fires only while it is focused", "[editor][workspace]")
{
    Frames frames;

    int ranInA = 0;
    int ranInB = 0;

    auto& a = frames.Workspace.AddPanel<CountingPanel>(PanelInfo{ .Title = "A", .Slot = DockSlot::Left });
    auto& b = frames.Workspace.AddPanel<CountingPanel>(PanelInfo{ .Title = "B", .Slot = DockSlot::Right });
    a.Add({ .Shortcuts = { { Key::F2 } }, .Run = [&] { ++ranInA; } });
    b.Add({ .Shortcuts = { { Key::F2 } }, .Run = [&] { ++ranInB; } });

    frames.Run(3);

    ImGui::SetWindowFocus("B");
    frames.Run(2);
    frames.Press(Key::F2);

    CHECK(ranInA == 0);
    CHECK(ranInB == 1);

    ImGui::SetWindowFocus("A");
    frames.Run(2);
    frames.Press(Key::F2);

    CHECK(ranInA == 1);
    CHECK(ranInB == 1);
}

TEST_CASE("A plain-key shortcut waits while text is typed, a Ctrl one doesn't unless the field uses it", "[editor][workspace]")
{
    Frames frames;

    int frame = 0;
    int save = 0;
    int undo = 0;

    frames.Workspace.AddPanel<TypingPanel>().Show(); // no panel takes the focus by appearing
    frames.Workspace.AddCommand({ .Shortcuts = { { Key::F } }, .Run = [&] { ++frame; } });
    frames.Workspace.AddCommand({ .Shortcuts = { { Key::S, KeyModifiers::Control } }, .Run = [&] { ++save; } });
    frames.Workspace.AddCommand({ .Shortcuts = { { Key::Z, KeyModifiers::Control } }, .Repeats = true, .Run = [&] { ++undo; } });

    frames.Run(4);
    REQUIRE(ImGui::GetIO().WantTextInput);

    frames.Press(Key::F);
    CHECK(frame == 0);

    // Saving has nothing to do with text
    frames.Press(Key::S, KeyModifiers::Control);
    CHECK(save == 1);

    // The field undoes its own typing
    frames.Press(Key::Z, KeyModifiers::Control);
    CHECK(undo == 0);
}

TEST_CASE("The workspace's shortcuts don't reach behind a popup", "[editor][workspace]")
{
    Frames frames;

    int plain = 0;
    int control = 0;

    // Draws the popup the test asks for
    class PopupPanel : public CountingPanel
    {
    public:
        PopupPanel() : CountingPanel({ .Title = "Popups" }) {}
        bool Dialog = false;
        bool Open = false;
    protected:
        void Draw() override
        {
            if (std::exchange(Open, false))
                ImGui::OpenPopup("Ask");

            if (Dialog ? ImGui::BeginPopupModal("Ask") : ImGui::BeginPopup("Ask"))
                ImGui::EndPopup();
        }
    };

    auto& panel = frames.Workspace.AddPanel<PopupPanel>();
    frames.Workspace.AddCommand({ .Shortcuts = { { Key::Delete } }, .Run = [&] { ++plain; } });
    frames.Workspace.AddCommand({ .Shortcuts = { { Key::S, KeyModifiers::Control } }, .Run = [&] { ++control; } });
    frames.Run(3);

    SECTION("A dialog takes every key")
    {
        panel.Dialog = true;
        panel.Open = true;
        frames.Run(3);

        frames.Press(Key::Delete);
        frames.Press(Key::S, KeyModifiers::Control);
        CHECK(plain == 0);
        CHECK(control == 0);
    }

    SECTION("A list takes the plain ones")
    {
        panel.Open = true;
        frames.Run(3);

        frames.Press(Key::Delete);
        frames.Press(Key::S, KeyModifiers::Control);
        CHECK(plain == 0);
        CHECK(control == 1);
    }
}

TEST_CASE("A closed panel isn't drawn, its commands neither show nor fire, and Show opens it again", "[editor][workspace]")
{
    Frames frames;

    int ran = 0;

    auto& panel = frames.Workspace.AddPanel<CountingPanel>(PanelInfo{ .Title = "Closed", .OpenAtStart = false });
    panel.Add({ .MenuPath = "Edit/Thing", .Shortcuts = { { Key::F2 } }, .Run = [&] { ++ran; } });

    frames.Run(3);
    frames.Press(Key::F2);

    CHECK_FALSE(panel.IsOpen());
    CHECK(panel.Drawn == 0);
    CHECK(ran == 0);

    panel.Show();
    frames.Run(3);

    CHECK(panel.IsOpen());
    CHECK(panel.Drawn > 0);
    CHECK(panel.Opened == 1);

    // Show focused it, so its shortcut works
    frames.Press(Key::F2);
    CHECK(ran == 1);

    // Showing what is open doesn't open it again
    panel.Show();
    CHECK(panel.Opened == 1);

    panel.Close();
    frames.Run(2);
    const int drawn = panel.Drawn;
    frames.Run(2);

    CHECK(panel.Drawn == drawn);
}

TEST_CASE("A command's text is what its menu item reads, under the id of its path", "[editor][workspace]")
{
    Frames frames;

    std::string text = "Undo";
    int ran = 0;

    frames.Workspace.AddCommand({ .MenuPath = "Edit/Undo", .Text = [&] { return text; }, .Run = [&] { ++ran; } });
    frames.Workspace.AddCommand({ .MenuPath = "Edit/Plain", .Priority = 1, .Run = [] {} });

    frames.OpenFirstMenu();
    std::string shown = frames.RunLogged();

    CHECK(shown.find("Undo") != std::string::npos);

    // The same item with other text, which is still clickable where it was
    text = "Undo Rename";
    shown = frames.RunLogged();

    CHECK(shown.find("Undo Rename") != std::string::npos);
    CHECK(shown.find("###") == std::string::npos);

    // Without text, the last part of the path
    CHECK(shown.find("Plain") != std::string::npos);

    // The item's row, whose middle is clicked
    frames.Run();

    const ImGuiContext& context = *ImGui::GetCurrentContext();
    REQUIRE_FALSE(context.OpenPopupStack.empty());

    const ImGuiWindow* popup = context.OpenPopupStack.back().Window;
    REQUIRE(popup);

    const ImVec2 inside(popup->Pos.x + 20.0f, popup->Pos.y + popup->WindowPadding.y + ImGui::GetFontSize() * 0.5f);
    ImGui::GetIO().AddMousePosEvent(inside.x, inside.y);
    frames.Run();
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    frames.Run();
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    frames.Run();

    CHECK(ran == 1);
}

TEST_CASE("The arrow keys and Enter work in a menu, and don't run a dimmed item", "[editor][workspace]")
{
    Frames frames;

    int dimmed = 0;
    int plain = 0;

    frames.Workspace.AddCommand({ .MenuPath = "Edit/Dimmed", .Enabled = [] { return false; }, .Run = [&] { ++dimmed; } });
    frames.Workspace.AddCommand({ .MenuPath = "Edit/Plain", .Priority = 1, .Run = [&] { ++plain; } });
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    frames.OpenFirstMenu();

    // Onto the first line, and down
    frames.Press(Key::Down);
    frames.Press(Key::Enter);
    CHECK(dimmed == 0);

    if (plain == 0)
    {
        frames.Press(Key::Down);
        frames.Press(Key::Enter);
    }

    CHECK(dimmed == 0);
    CHECK(plain == 1);
}

TEST_CASE("Menu lines are 28 pixels high in a menu at least 210 wide, with a line between groups", "[editor][workspace]")
{
    Frames frames;

    theme::Apply(); // the lines are around the editor's text size
    frames.Workspace.AddCommand({ .MenuPath = "Edit/One", .Run = [] {} });
    frames.Workspace.AddCommand({ .MenuPath = "Edit/Two", .Priority = 1, .Run = [] {} });
    frames.OpenFirstMenu();

    const ImGuiContext& context = *ImGui::GetCurrentContext();
    REQUIRE_FALSE(context.OpenPopupStack.empty());

    // The padding and the border around the lines are 6
    const ImGuiWindow& menu = *context.OpenPopupStack.back().Window;
    CHECK(menu.Size.x == 210.0f);
    CHECK(menu.Size.y == 2.0f * 28.0f + 12.0f);

    frames.Workspace.AddCommand({ .MenuPath = "Edit/Apart", .Priority = 20, .Run = [] {} });
    frames.Run(3);

    CHECK(menu.Size.y == 3.0f * 28.0f + 11.0f + 12.0f);
}

TEST_CASE("Pointing at a submenu's line opens it beside the menu", "[editor][workspace]")
{
    Frames frames;

    int ran = 0;

    frames.Workspace.AddCommand({ .MenuPath = "Edit/One", .Run = [] {} });
    frames.Workspace.AddCommand({ .MenuPath = "Edit/More/Item", .Priority = 1, .Run = [&] { ++ran; } });
    theme::Apply();
    frames.OpenFirstMenu();

    const ImGuiContext& context = *ImGui::GetCurrentContext();
    const ImGuiWindow& menu = *context.OpenPopupStack.back().Window;

    ImGui::GetIO().AddMousePosEvent(menu.Pos.x + 40.0f, menu.Pos.y + 6.0f + 28.0f * 1.5f);
    frames.Run(4);

    REQUIRE(context.OpenPopupStack.Size == 2);
    const ImGuiWindow& submenu = *context.OpenPopupStack.back().Window;

    // Over the menu's edge, with its first line level with the one that opened it
    CHECK(submenu.Pos.x == menu.Pos.x + menu.Size.x - 4.0f);
    CHECK(submenu.Pos.y == menu.Pos.y + 28.0f);

    ImGui::GetIO().AddMousePosEvent(submenu.Pos.x + 40.0f, submenu.Pos.y + 20.0f);
    frames.Run(2);
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    frames.Run();
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    frames.Run(2);

    CHECK(ran == 1);
}

TEST_CASE("View opens and closes panels, and keeps the last one of a tab head", "[editor][workspace]")
{
    Frames frames;

    auto& alone = frames.Workspace.AddPanel<CountingPanel>(PanelInfo{ .Title = "Alone", .Slot = DockSlot::Left });
    auto& one = frames.Workspace.AddPanel<CountingPanel>(PanelInfo{ .Title = "One", .Slot = DockSlot::Right });
    auto& two = frames.Workspace.AddPanel<CountingPanel>(PanelInfo{ .Title = "Two", .Slot = DockSlot::Right, .TabOrder = 1 });
    frames.Run(3);

    // View is the only menu, and lists the panels by name
    const auto pick = [&](int line)
    {
        frames.OpenFirstMenu();

        const ImGuiWindow& menu = *ImGui::GetCurrentContext()->OpenPopupStack.back().Window;
        ImGui::GetIO().AddMousePosEvent(menu.Pos.x + 20.0f, menu.Pos.y + 6.0f + 28.0f * static_cast<float>(line) + 14.0f);
        frames.Run();
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        frames.Run();
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        frames.Run(3);

        // A dimmed line leaves the menu open
        ImGui::GetIO().AddMousePosEvent(700.0f, 500.0f);
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        frames.Run();
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        frames.Run(2);
    };

    pick(0);
    CHECK(alone.IsOpen());

    pick(1);
    CHECK_FALSE(one.IsOpen());

    pick(2);
    CHECK(two.IsOpen());

    pick(1);
    CHECK(one.IsOpen());
}

TEST_CASE("A panel behind another tab isn't visible", "[editor][workspace]")
{
    Frames frames;

    auto& front = frames.Workspace.AddPanel<CountingPanel>(PanelInfo{ .Title = "Front" });
    auto& behind = frames.Workspace.AddPanel<CountingPanel>(PanelInfo{ .Title = "Behind", .TabOrder = 1 });

    frames.Run(3);
    front.Show();
    frames.Run(3);
    CHECK(front.IsVisible());
    CHECK_FALSE(behind.IsVisible());

    behind.Show();
    frames.Run(3);
    CHECK_FALSE(front.IsVisible());
    CHECK(behind.IsVisible());

    behind.Close();
    frames.Run(3);
    CHECK_FALSE(behind.IsVisible());
}

TEST_CASE("A panel that fills the window leaves the layout as it was", "[editor][workspace]")
{
    Frames frames;

    auto& left = frames.Workspace.AddPanel<CountingPanel>(PanelInfo{ .Title = "Left", .Slot = DockSlot::Left });
    auto& center = frames.Workspace.AddPanel<CountingPanel>(PanelInfo{ .Title = "Middle" });
    frames.Run(4);

    const auto shape = [](const char* title)
    {
        const ImGuiWindow& window = *ImGui::FindWindowByName(title);
        return std::tuple(window.DockId, window.Pos.x, window.Pos.y, window.Size.x, window.Size.y);
    };
    const auto leftBefore = shape("Left");
    const auto centerBefore = shape("Middle");

    frames.Workspace.ToggleFill(left);
    frames.Run(4);
    CHECK(frames.Workspace.Filled() == &left);
    CHECK(left.IsVisible());
    CHECK_FALSE(center.IsVisible());

    // Shift+Space brings the layout back
    frames.Press(Key::Space, KeyModifiers::Shift);
    frames.Run(4);
    CHECK(frames.Workspace.Filled() == nullptr);
    CHECK(shape("Left") == leftBefore);
    CHECK(shape("Middle") == centerBefore);

    // Another panel that is asked for is shown in the layout
    frames.Workspace.ToggleFill(left);
    frames.Run(4);
    center.Show();
    frames.Run(4);
    CHECK(frames.Workspace.Filled() == nullptr);
    CHECK(center.IsVisible());
}

TEST_CASE("A panel that was closed comes back where it was, also one that floats", "[editor][workspace]")
{
    Frames frames;

    auto& first = frames.Workspace.AddPanel<CountingPanel>(PanelInfo{ .Title = "First", .Slot = DockSlot::Left });
    auto& second = frames.Workspace.AddPanel<CountingPanel>(PanelInfo{ .Title = "Second", .Slot = DockSlot::Left, .TabOrder = 1 });
    frames.Run(4);

    const ImGuiID dock = ImGui::FindWindowByName("Second")->DockId;
    second.Close();
    frames.Run(4);
    second.Show();
    frames.Run(4);
    CHECK(ImGui::FindWindowByName("Second")->DockId == dock);

    ImGui::DockContextQueueUndockWindow(ImGui::GetCurrentContext(), ImGui::FindWindowByName("Second"));
    frames.Run(2);
    ImGui::SetWindowPos("Second", ImVec2(200.0f, 150.0f));
    ImGui::SetWindowSize("Second", ImVec2(300.0f, 250.0f));
    frames.Run(4);

    const ImGuiDockNode* floating = ImGui::FindWindowByName("Second")->DockNode;
    REQUIRE(floating != nullptr); // with a tab head, as a docked panel has
    const ImVec2 position = floating->Pos;
    const ImVec2 size = floating->Size;

    second.Close();
    frames.Run(4);
    second.Show();
    frames.Run(4);

    const ImGuiDockNode* back = ImGui::FindWindowByName("Second")->DockNode;
    REQUIRE(back != nullptr);
    CHECK(back->Pos.x == position.x);
    CHECK(back->Pos.y == position.y);
    CHECK(back->Size.x == size.x);
    CHECK(back->Size.y == size.y);
    CHECK(first.IsOpen());
}

TEST_CASE("A window of settings can't be made smaller than its pages need", "[editor][workspace]")
{
    Frames frames;
    frames.Screen.SetSize(1600, 900);

    frames.Workspace.AddPanel<CountingPanel>(PanelInfo{ .Title = "Settings", .Slot = DockSlot::Floating, .MinSize = { 30.0f, 20.0f } });
    frames.Run(3);

    ImGui::SetWindowSize("Settings", ImVec2(10.0f, 10.0f));
    frames.Run(2);

    const ImGuiWindow* window = ImGui::FindWindowByName("Settings");
    CHECK(window->Size.x == 30.0f * ImGui::GetFontSize());
    CHECK(window->Size.y == 20.0f * ImGui::GetFontSize());
}

namespace
{
    // Records the room its tab line gives it
    class HeadPanel : public CountingPanel
    {
    public:
        HeadPanel() : CountingPanel({ .Title = "Head", .HeadControls = true }) {}

        std::optional<Rect> Room;
    protected:
        void DrawHeadControls(const Rect& room) override { Room = room; }
    };
}

TEST_CASE("A panel draws in its tab head, right of the tabs, while it is the one in front", "[editor][workspace]")
{
    Frames frames;
    frames.Screen.SetSize(1600, 900);

    auto& head = frames.Workspace.AddPanel<HeadPanel>();
    frames.Run(3);

    REQUIRE(head.Room);
    const ImGuiWindow* window = ImGui::FindWindowByName("Head");
    CHECK(head.Room->Min.x > window->DC.DockTabItemRect.Max.x);
    CHECK(head.Room->Max.x <= window->DockNode->Pos.x + window->DockNode->Size.x);
    CHECK(head.Room->Min.y == window->DockNode->Pos.y);
}
