#include "crimson/editor/ui/workspace.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/pages.hpp"
#include "crimson/editor/ui/icons.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <span>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "command_menu.hpp"
#include "dock_limits.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "motion.hpp"
#include "menu_lines.hpp"
#include "surface.hpp"
#include "top_line.hpp"

namespace crimson::editor::ui
{
    static ImGuiKeyChord ToChord(const Shortcut& shortcut)
    {
        ImGuiKeyChord chord = ToImGuiKey(shortcut.Key);

        if (HasModifier(shortcut.Modifiers, KeyModifiers::Control))
            chord |= ImGuiMod_Ctrl;
        if (HasModifier(shortcut.Modifiers, KeyModifiers::Shift))
            chord |= ImGuiMod_Shift;
        if (HasModifier(shortcut.Modifiers, KeyModifiers::Alt))
            chord |= ImGuiMod_Alt;
        if (HasModifier(shortcut.Modifiers, KeyModifiers::Super))
            chord |= ImGuiMod_Super;

        return chord;
    }

    // Runs the command if its shortcut was pressed. A scoped one is called inside its panel's window, where the route
    // goes to the window while it is focused. A global one is routed to whoever claims the keys first, so a text field
    // that is active keeps the ones it uses, such as Ctrl+Z.
    static void RunIfPressed(const Command& command, bool scoped)
    {
        if (command.Enabled && !command.Enabled())
            return;

        const ImGuiIO& io = ImGui::GetIO();

        // Nothing reaches behind a dialog, and a key without Ctrl or Alt is the popup's while one is open
        const bool dialog = !scoped && ImGui::GetTopMostPopupModal() != nullptr;
        const bool popup = !scoped && ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);

        for (const Shortcut& shortcut : command.Shortcuts)
        {
            if (dialog || (popup && !HasModifier(shortcut.Modifiers, KeyModifiers::Control | KeyModifiers::Alt)))
                continue;

            // A key without Ctrl or Alt is a letter in a text field
            if (io.WantTextInput && !HasModifier(shortcut.Modifiers, KeyModifiers::Control | KeyModifiers::Alt))
                continue;

            ImGuiInputFlags flags = scoped ? ImGuiInputFlags_RouteFocused : ImGuiInputFlags_RouteGlobal;
            if (command.Repeats)
                flags |= ImGuiInputFlags_Repeat;

            if (ImGui::Shortcut(ToChord(shortcut), flags))
            {
                command.Run();
                return;
            }
        }
    }

    static void DrawMenuNode(const MenuNode& node, bool inBar)
    {
        if (node.SeparatorBefore && !inBar)
            MenuSeparator();

        if (node.Item)
        {
            const Command& command = *node.Item;
            const std::string shortcut = command.Shortcuts.empty() ? std::string() : ToText(command.Shortcuts.front());
            const bool enabled = !command.Enabled || command.Enabled();

            // Text that changes keeps the item's id, which is what follows the ###
            const std::string label = command.Text ? command.Text() + "###" + node.Name : node.Name;

            if (DrawMenuLine({ .Label = label, .Shortcut = shortcut, .Icon = command.Icon, .Enabled = enabled }))
                command.Run();

            return;
        }

        bool open = false;
        if (inBar)
        {
            PushMenuWindowStyle();
            open = BeginBarMenu(node.Name.c_str());
            PopMenuWindowStyle();
        }
        else
        {
            open = BeginSubmenuLine(node.Name, node.Icon);
        }

        if (!open)
            return;

        for (const MenuNode& child : node.Children)
            DrawMenuNode(child, false);

        ImGui::EndMenu();
    }

    // Names of the bar stand apart, which ImGui's own spacing can't say
    static void SpaceBarMenu()
    {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + theme::Scaled(look::MenuBarGap));
    }

    // Where a panel is in a layout that nobody has changed. Panels are docked in the order they are drawn in.
    static void BuildDefaultLayout(ImGuiID dockSpace, const ImVec2& size, std::span<Panel* const> panels)
    {
        ImGui::DockBuilderRemoveNode(dockSpace);
        ImGui::DockBuilderAddNode(dockSpace, static_cast<int>(ImGuiDockNodeFlags_DockSpace) | static_cast<int>(ImGuiDockNodeFlags_PassthruCentralNode));
        ImGui::DockBuilderSetNodeSize(dockSpace, size);

        const float leftWidth = std::round(theme::Scaled(look::LeftWidth));
        const float rightWidth = std::round(theme::Scaled(look::RightWidth));
        const float bottomHeight = std::round(theme::Scaled(look::BottomHeight));

        // The sides keep their sizes and the middle takes the rest, also when the window is resized
        ImGuiID center = dockSpace;
        const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.2f, nullptr, &center);
        const ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.3f, nullptr, &center);
        const ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.3f, nullptr, &center);

        ImGui::DockBuilderSetNodeSize(left, ImVec2(leftWidth, size.y));
        ImGui::DockBuilderSetNodeSize(right, ImVec2(rightWidth, size.y));
        ImGui::DockBuilderSetNodeSize(bottom, ImVec2(size.x, bottomHeight));

        for (const Panel* panel : panels)
        {
            ImGuiID node = 0;

            switch (panel->Info().Slot)
            {
                case DockSlot::Left: node = left; break;
                case DockSlot::Center: node = center; break;
                case DockSlot::Bottom: node = bottom; break;
                case DockSlot::Right: node = right; break;
                case DockSlot::Floating: break;
            }

            if (node != 0)
                ImGui::DockBuilderDockWindow(panel->Info().Title.c_str(), node);
        }

        ImGui::DockBuilderFinish(dockSpace);
    }

    // The tab heads are taller than ImGui's frames. Both the dock space, which draws them, and each panel's window, which
    // leaves room for them, need this.
    static void PushTabStyle()
    {
        const float height = theme::Scaled(look::TabHeadHeight);
        const ImGuiStyle& style = ImGui::GetStyle();

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(theme::Scaled(look::TabPadding), std::round((height - ImGui::GetFontSize()) * 0.5f)));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(theme::Scaled(look::TabSpacing), style.ItemInnerSpacing.y));
    }

    static void PopTabStyle()
    {
        ImGui::PopStyleVar(2);
    }

    static void DrawTabLine(ImDrawList& drawList, float start, float end, float bottom)
    {
        drawList.AddRectFilled(ImVec2(start, bottom - theme::Scaled(look::AccentLineSize)), ImVec2(end, bottom), ToImU32(look::Accent));
    }

    // A panel's tab: its name is grey until it is in front or pointed at, and the one in front has a line under it
    static void StyleTab(ImGuiWindow& window)
    {
        const ImGuiDockNode* node = window.DockNode;
        if (!node || !node->HostWindow || !node->TabBar)
            return;

        const bool front = window.DockTabIsVisible;
        const bool lit = front || ImGui::GetCurrentContext()->HoveredId == window.TabId;

        // Read by the tab bar of the next frame
        window.DockStyle.Colors[ImGuiWindowDockStyleCol_Text] = ImGui::ColorConvertFloat4ToU32(ToImVec4(lit ? theme::Text : theme::TextMuted));

        if (!front || node->IsHiddenTabBar() || node->IsNoTabBar())
            return;

        const ImRect tab = window.DC.DockTabItemRect;
        const float start = tab.Min.x + theme::Scaled(look::TabPadding);
        const float width = ImGui::CalcTextSize(window.Name, nullptr, true).x;
        const float end = std::min(start + width, tab.Max.x - theme::Scaled(look::TabPadding));
        const float bottom = node->Pos.y + theme::Scaled(look::TabHeadHeight);

        // It slides to the tab that comes to the front, by its place in the head, so that moving the head doesn't count
        ImGuiStorage& storage = node->HostWindow->StateStorage;
        const float left = node->Pos.x + motion::Slide(storage, ImHashStr("TabLineStart", 0, node->ID), start - node->Pos.x, look::TabSlide);
        const float right = node->Pos.x + motion::Slide(storage, ImHashStr("TabLineEnd", 0, node->ID), end - node->Pos.x, look::TabSlide);

        ImDrawList* drawList = node->HostWindow->DrawList;
        drawList->PushClipRect(node->TabBar->BarRect.Min, node->TabBar->BarRect.Max, false);
        DrawTabLine(*drawList, left, right, bottom);
        drawList->PopClipRect();
    }

    // Whether the window is in a tab head that floats over the editor rather than in the dock space
    static bool IsFloating(const ImGuiWindow& window)
    {
        return window.DockNode && ImGui::DockNodeGetRootNode(window.DockNode)->IsFloatingNode();
    }

    void NewFrame()
    {
        // Only floating tab heads are made while the frame starts, so nothing else sees these
        ImGuiStyle& style = ImGui::GetStyle();
        const ImGuiStyle before = style;

        const float height = theme::Scaled(look::TabHeadHeight);
        style.FramePadding = ImVec2(theme::Scaled(look::TabPadding), std::round((height - style.FontSizeBase * style.FontScaleDpi) * 0.5f));
        style.ItemInnerSpacing.x = theme::Scaled(look::TabSpacing);
        style.WindowPadding = ImVec2(0.0f, 0.0f);
        style.WindowRounding = 0.0f;
        style.Colors[ImGuiCol_Border] = ToImVec4(look::FloatingBorder);
        style.Colors[ImGuiCol_TabSelected] = ToImVec4(theme::Border);
        style.Colors[ImGuiCol_TabDimmedSelected] = ToImVec4(theme::Border);

        ImGui::NewFrame();
        motion::NewFrame();

        style.FramePadding = before.FramePadding;
        style.ItemInnerSpacing = before.ItemInnerSpacing;
        style.WindowPadding = before.WindowPadding;
        style.WindowRounding = before.WindowRounding;
        style.Colors[ImGuiCol_Border] = before.Colors[ImGuiCol_Border];
        style.Colors[ImGuiCol_TabSelected] = before.Colors[ImGuiCol_TabSelected];
        style.Colors[ImGuiCol_TabDimmedSelected] = before.Colors[ImGuiCol_TabDimmedSelected];
    }

    // The buttons at the right of the head of a panel that floats or fills the window, as far from its top as from its right
    struct HeadButtons
    {
        bool Fill = false;
        bool Close = false;
    };

    static HeadButtons DrawHeadButtons(const ImVec2& headTopRight, bool filled, bool closable)
    {
        const float side = std::round(theme::Scaled(look::MinClickSize));
        const float margin = std::round((theme::Scaled(look::TabHeadHeight) - side) * 0.5f);
        float right = headTopRight.x - margin;
        const float top = headTopRight.y + margin;
        HeadButtons pressed;

        const auto button = [&](const char* id, const char* icon, const char* tooltip)
        {
            right -= side;
            ImGui::SetCursorScreenPos(ImVec2(right, top));
            const bool clicked = ImGui::InvisibleButton(id, ImVec2(side, side));

            const ItemState state = LastItemState();
            DrawSurface({ FromImVec2(ImGui::GetItemRectMin()), FromImVec2(ImGui::GetItemRectMax()) }, Surface::RowButton, state);

            const ImVec2 size = ImGui::CalcTextSize(icon);
            ImGui::GetWindowDrawList()->AddText(ImVec2(std::round(right + (side - size.x) * 0.5f), std::round(top + (side - size.y) * 0.5f)),
                ToImU32(state.Hovered ? theme::Text : theme::TextMuted), icon);
            Tooltip(tooltip);

            right -= std::round(theme::Scaled(look::HeadButtonGap));
            return clicked;
        };

        if (closable)
            pressed.Close = button("##Close", icons::kRemove, "Close");

        pressed.Fill = button("##Fill", filled ? icons::kRestore : icons::kFill, filled ? "Restore the layout" : "Fill the window");
        return pressed;
    }

    void DrawWindowFrame(Color color)
    {
        const float thickness = theme::Scaled(look::AccentLineSize);
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float inset = thickness * 0.5f;

        ImGui::GetForegroundDrawList()->AddRect(ImVec2(viewport->Pos.x + inset, viewport->Pos.y + inset),
            ImVec2(viewport->Pos.x + viewport->Size.x - inset, viewport->Pos.y + viewport->Size.y - inset), ToImU32(color), 0.0f, ImDrawFlags_None, thickness);
    }

    Workspace::Workspace() = default;
    Workspace::~Workspace() = default;

    void Workspace::Add(std::unique_ptr<Panel> panel)
    {
        m_drawOrder.push_back(panel.get());
        SortForDrawing(m_drawOrder);

        m_panels.push_back(std::move(panel));
    }

    void Workspace::AddCommand(Command command)
    {
        m_commands.push_back(std::move(command));
    }

    void Workspace::Draw()
    {
        for (const Command& command : m_commands)
            RunIfPressed(command, false);

        // Another panel that is asked for has to be seen
        const bool asked = std::ranges::any_of(m_drawOrder, [this](const Panel* panel)
        {
            return panel != m_filled && panel->m_focusRequested && panel->Info().Slot != DockSlot::Floating;
        });
        if (m_filled && (asked || m_resetLayout || !m_filled->IsOpen()))
            m_filled = nullptr;

        // Of the panel that has the focus, or that is pointed at
        RunIfPressed({ .Shortcuts = { { Key::Space, KeyModifiers::Shift } }, .Run = [this]
        {
            Panel* panel = m_filled;

            for (auto is : { &Panel::m_focused, &Panel::m_hovered })
            {
                const auto found = std::ranges::find_if(m_drawOrder,
                    [is](const Panel* other) { return other->*is && other->Info().Slot != DockSlot::Floating; });
                if (!panel && found != m_drawOrder.end())
                    panel = *found;
            }

            if (panel)
                ToggleFill(*panel);
        } }, false);

        DrawMainMenu();
        DrawStatusLine();
        DrawDockSpace();

        for (Panel* panel : m_drawOrder)
            DrawPanel(*panel);

        DrawTabMenu();
    }

    void Workspace::ToggleFill(Panel& panel)
    {
        m_filled = m_filled == &panel ? nullptr : &panel;
        panel.m_focusRequested = true;
    }

    std::map<std::string, bool> Workspace::OpenPanels() const
    {
        std::map<std::string, bool> open;

        for (const auto& panel : m_panels)
        {
            if (panel->Info().Closable && panel->Info().Slot != DockSlot::Floating)
                open[panel->Info().Title] = panel->IsOpen();
        }

        return open;
    }

    void Workspace::SetOpenPanels(const std::map<std::string, bool>& open)
    {
        for (const auto& panel : m_panels)
        {
            if (const auto found = open.find(panel->Info().Title); found != open.end() && panel->Info().Closable && panel->Info().Slot != DockSlot::Floating)
                panel->m_open = found->second;
        }
    }

    void Workspace::HandleTab(Panel& panel, bool hovered)
    {
        if (!hovered)
            return;

        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            ToggleFill(panel);
        else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        {
            m_menuPanel = &panel;
            m_openMenu = true;
        }
    }

    void Workspace::DrawTabMenu()
    {
        constexpr const char* kMenu = "##TabMenu";

        if (std::exchange(m_openMenu, false))
            ImGui::OpenPopup(kMenu);

        PushMenuWindowStyle();
        const bool open = ImGui::BeginPopup(kMenu);
        PopMenuWindowStyle();

        if (!open)
            return;

        Panel& panel = *m_menuPanel;

        if (DrawMenuLine({ .Label = "Close", .Enabled = panel.Info().Closable && !IsAloneInItsDock(panel) }))
            panel.Close();
        if (DrawMenuLine({ .Label = m_filled == &panel ? "Restore Layout" : "Fill Window", .Shortcut = "Shift+Space" }))
            ToggleFill(panel);

        ImGui::EndPopup();
    }

    void Workspace::DrawMainMenu()
    {
        // ImGui makes the main menu bar as tall as a frame, and would draw a frame around it
        const float height = theme::Scaled(look::TopLineHeight);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, std::round((height - ImGui::GetFontSize()) * 0.5f)));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        const bool open = ImGui::BeginMainMenuBar();
        ImGui::PopStyleVar(2);

        if (!open)
            return;

        DrawLogo(glm::vec2(theme::Scaled(look::TopLinePadding), (height - theme::Scaled(look::LogoSize)) * 0.5f), look::LogoSize);
        // ImGui starts a name of the bar half its spacing after the cursor
        ImGui::SetCursorPosX(theme::Scaled(look::MenuBarStart + look::MenuBarPadding * 0.5f));

        std::vector<const Command*> commands;
        for (const Command& command : m_commands)
            commands.push_back(&command);

        for (const Panel* panel : m_drawOrder)
        {
            if (!panel->IsOpen())
                continue;

            for (const Command& command : panel->Commands())
                commands.push_back(&command);
        }

        for (const MenuNode& menu : BuildMenu(commands).Children)
        {
            DrawMenuNode(menu, true);
            SpaceBarMenu();
        }

        DrawViewMenu();

        if (m_toolbar)
        {
            const float padding = theme::Scaled(look::ToolGroupPadding);
            const float toolHeight = theme::Scaled(look::ToolHeight);

            // Never over the menus
            const float x = std::max(ImGui::GetCursorPosX() + padding, std::round((ImGui::GetWindowWidth() - m_toolbarWidth) * 0.5f));
            ImGui::SetCursorPos(ImVec2(x, std::round((height - toolHeight) * 0.5f)));

            // The bar's line goes on otherwise, and the tools after the first would be at its top
            ImGuiWindow& bar = *ImGui::GetCurrentWindow();
            bar.DC.IsSameLine = false;
            bar.DC.CurrLineTextBaseOffset = 0.0f;

            ImDrawList* drawList = ImGui::GetWindowDrawList();
            drawList->ChannelsSplit(2);
            drawList->ChannelsSetCurrent(1);

            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(theme::Scaled(look::ToolGap), 0.0f));
            ImGui::BeginGroup();
            m_toolbar();
            ImGui::EndGroup();
            ImGui::PopStyleVar();

            const ImVec2 min(ImGui::GetItemRectMin().x - padding, ImGui::GetItemRectMin().y - padding);
            const ImVec2 max(ImGui::GetItemRectMax().x + padding, ImGui::GetItemRectMax().y + padding);
            m_toolbarWidth = ImGui::GetItemRectSize().x;

            drawList->ChannelsSetCurrent(0);
            drawList->AddRectFilled(min, max, ToImU32(theme::PanelBackground), theme::Scaled(look::Radius));
            drawList->ChannelsMerge();

            if (m_afterToolbar)
            {
                ImGui::SameLine(0.0f, theme::Scaled(theme::SpaceM));
                // SameLine brings back the text offset of the buttons' line, which would put the text below their middle
                bar.DC.CurrLineTextBaseOffset = 0.0f;
                // As a group, which may draw nothing
                ImGui::SetCursorPosY(std::round((height - ImGui::GetFontSize()) * 0.5f));
                ImGui::BeginGroup();
                m_afterToolbar();
                ImGui::EndGroup();
            }
        }

        ImGui::EndMainMenuBar();
    }

    void Workspace::DrawStatusLine()
    {
        if (!m_status)
            return;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ToImVec4(theme::AppBackground));

        const float height = std::round(theme::Scaled(look::StatusLineHeight));
        const bool open = ImGui::BeginViewportSideBar("##StatusLine", ImGui::GetMainViewport(), ImGuiDir_Down, height,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing);

        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);

        if (open)
            DrawStatus(m_status(), height);

        ImGui::End();
    }

    void Workspace::DrawViewMenu()
    {
        PushMenuWindowStyle();
        const bool open = BeginBarMenu("View");
        PopMenuWindowStyle();

        if (!open)
            return;

        // By name, as that is how one is looked for. A floating window is opened by what it is for.
        std::vector<Panel*> panels;
        std::ranges::copy_if(m_drawOrder, std::back_inserter(panels),
            [](const Panel* panel) { return panel->Info().Closable && panel->Info().Slot != DockSlot::Floating; });
        std::ranges::sort(panels, {}, [](const Panel* panel) -> const std::string& { return panel->Info().Title; });

        for (Panel* panel : panels)
        {
            // A tab head keeps its last panel, as nothing else would be left where it was
            const bool shown = panel->IsOpen();
            const bool alone = shown && IsAloneInItsDock(*panel);

            if (DrawMenuLine({ .Label = panel->Info().Title, .Enabled = !alone, .Ticked = shown }))
            {
                if (shown)
                    panel->Close();
                else
                    panel->Show();
            }
        }

        MenuSeparator();

        if (DrawMenuLine({ .Label = "Reset Layout", .Ticked = false }))
            m_resetLayout = true;

        ImGui::EndMenu();
    }

    bool Workspace::IsAloneInItsDock(const Panel& panel) const
    {
        const ImGuiWindow* window = ImGui::FindWindowByName(panel.Info().Title.c_str());
        // A panel that floats leaves nothing behind that View couldn't bring it back to
        if (!window || !window->DockNode || IsFloating(*window))
            return false;

        return std::ranges::none_of(m_drawOrder, [&](const Panel* other)
        {
            const ImGuiWindow* sibling = other != &panel && other->IsOpen() ? ImGui::FindWindowByName(other->Info().Title.c_str()) : nullptr;
            return sibling && sibling->DockNode == window->DockNode;
        });
    }

    void Workspace::DrawDockSpace()
    {
        ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        ImGui::SetNextWindowViewport(viewport->ID);

        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
            ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar;

        // Named for the layout of its time: one saved under an older name is left behind
        const ImGuiID dockSpace = ImGui::GetID("EditorDockSpace");

        // A line above the dock space and one below it
        const float line = theme::Scaled(theme::BorderSize);
        const ImVec2 size(viewport->WorkSize.x, viewport->WorkSize.y - line * 2.0f);

        // A layout saved in imgui.ini already created the node, so this only runs on a first start
        if (m_resetLayout || !ImGui::DockBuilderGetNode(dockSpace))
        {
            BuildDefaultLayout(dockSpace, size, m_drawOrder);
            m_resetLayout = false;
        }

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, line));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::Begin("DockSpaceHost", nullptr, flags);
        ImGui::PopStyleVar(2);

        const ImVec2 min = viewport->WorkPos;
        const ImVec2 max(min.x + viewport->WorkSize.x, min.y + viewport->WorkSize.y);
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(min, ImVec2(max.x, min.y + line), ToImU32(theme::Border));
        drawList->AddRectFilled(ImVec2(min.x, max.y - line), max, ToImU32(theme::Border));

        if (m_filled)
        {
            // Everything stays docked where it is, and nothing of it is seen
            ImGui::DockSpace(dockSpace, size, ImGuiDockNodeFlags_KeepAliveOnly);
        }
        else
        {
            // The line under the tabs is in the color of a selected one while the dock space draws them
            ImGui::PushStyleColor(ImGuiCol_TabSelected, ToImVec4(theme::Border));
            ImGui::PushStyleColor(ImGuiCol_TabDimmedSelected, ToImVec4(theme::Border));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
            PushTabStyle();

            DockSpaceWithLimits(dockSpace, size, ImGuiDockNodeFlags_PassthruCentralNode, m_drawOrder);

            PopTabStyle();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(2);

            DrawSplitterHighlight(dockSpace);
        }

        ImGui::End();
    }

    // A layout saved before a panel existed doesn't know about it, so it joins one that is docked in its slot
    void Workspace::DockWithSiblings(const Panel& panel)
    {
        const PanelInfo& info = panel.Info();
        if (info.Slot == DockSlot::Floating || ImGui::FindWindowSettingsByID(ImHashStr(info.Title.c_str())))
            return;

        for (const Panel* other : m_drawOrder)
        {
            if (other == &panel || other->Info().Slot != info.Slot)
                continue;

            const ImGuiWindow* window = ImGui::FindWindowByName(other->Info().Title.c_str());
            if (window && window->DockId != 0)
            {
                ImGui::SetNextWindowDockID(window->DockId, ImGuiCond_FirstUseEver);
                return;
            }
        }
    }

    // The frame of a floating window and its title line, with what closes it. False once that is clicked.
    static bool DrawWindowTitle(const PanelInfo& info)
    {
        const ImRect window = ImGui::GetCurrentWindow()->Rect();
        DrawFloatingFrame({ FromImVec2(window.Min), FromImVec2(window.Max) }, theme::PanelBackground);

        const float height = std::round(theme::Scaled(look::WindowTitleHeight));
        const float border = std::round(theme::Scaled(theme::BorderSize));
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        {
            const FontScope bold(Font::Bold, theme::FontBody);
            drawList->AddText(ImVec2(window.Min.x + theme::Scaled(look::WindowTitleStart), std::round(window.Min.y + (height - ImGui::GetFontSize()) * 0.5f)),
                ToImU32(theme::Text), info.Title.c_str());
        }

        drawList->AddRectFilled(ImVec2(window.Min.x, window.Min.y + height), ImVec2(window.Max.x, window.Min.y + height + border), ToImU32(theme::Border));

        bool stays = true;

        if (info.Closable)
        {
            const float side = std::round(theme::Scaled(look::WindowCloseSize));
            ImGui::SetCursorScreenPos(ImVec2(window.Max.x - theme::Scaled(look::WindowCloseRight) - side, std::round(window.Min.y + (height - side) * 0.5f)));
            stays = !page::Remove("##Close", "Close");
        }

        // The item keeps ImGui from asserting on a panel that draws nothing
        const ImVec2 content(window.Min.x, window.Min.y + height + border);
        ImGui::SetCursorScreenPos(content);
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::SetCursorScreenPos(content);
        return stays;
    }

    void Workspace::DrawPanel(Panel& panel)
    {
        if (!panel.m_open)
        {
            panel.m_visible = false;
            panel.m_focused = false;
            panel.m_hovered = false;
            return;
        }

        const PanelInfo& info = panel.Info();
        const bool filled = m_filled == &panel;

        if (panel.m_focusRequested && !filled)
        {
            ImGui::SetNextWindowFocus();
            panel.m_focusRequested = false;
        }

        DockWithSiblings(panel);

        const bool floating = info.Slot == DockSlot::Floating;
        if (floating)
        {
            // In the middle each time it is opened, and never larger than the window it is over
            const ImGuiViewport* viewport = ImGui::GetMainViewport();
            const float fontSize = ImGui::GetFontSize();
            const float margin = theme::Scaled(theme::SpaceL);

            ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(std::min(info.DefaultSize.x * fontSize, viewport->Size.x - margin),
                                            std::min(info.DefaultSize.y * fontSize, viewport->Size.y - margin)), ImGuiCond_Appearing);
        }

        // Without it each panel takes the focus when it first appears, and the tab bar puts that one in front of the saved one
        ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing;
        const bool unpadded = info.FillsWindow || info.Flush;
        if (unpadded)
        {
            flags |= ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        }

        if (info.FillsWindow)
            flags |= ImGuiWindowFlags_NoNavInputs;

        // A floating window has a title line and a frame of its own, and doesn't dock
        if (floating)
        {
            flags |= ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings
                | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar;
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        }

        // Also one that floats has a tab head, and so looks as a docked one does
        if (!floating)
        {
            ImGuiWindowClass windowClass;
            windowClass.DockingAlwaysTabBar = true;
            ImGui::SetNextWindowClass(&windowClass);
        }

        PushTabStyle();
        panel.m_visible = ImGui::Begin(info.Title.c_str(), nullptr, flags);
        PopTabStyle();

        if (unpadded)
            ImGui::PopStyleVar();

        // A floating window has a close button, while a docked panel is closed from View
        bool open = true;

        if (floating)
        {
            ImGui::PopStyleVar(2);
            open = DrawWindowTitle(info);
        }
        else
        {
            StyleTab(*ImGui::GetCurrentWindow());
            const ImGuiWindow& window = *ImGui::GetCurrentWindow();
            HandleTab(panel, window.DockNode && ImGui::GetCurrentContext()->HoveredId == window.TabId);
        }

        if (filled)
        {
            ImGui::End();
            DrawFilled(panel);
            return;
        }

        panel.m_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows | ImGuiFocusedFlags_NoPopupHierarchy);
        panel.m_hovered = ImGui::IsWindowHovered();

        RunCommands(panel);

        panel.m_drawing = true;
        panel.Draw();
        panel.m_drawing = false;

        if (!floating && !m_filled && IsFloating(*ImGui::GetCurrentWindow()) && ImGui::GetCurrentWindow()->DockTabIsVisible)
            DrawFloating(panel);
        else
            ImGui::End();

        if (floating && info.Closable)
            panel.m_open = open;
    }

    // Before the panel draws, so the actions they queue run in this frame's Draw
    void Workspace::RunCommands(const Panel& panel) const
    {
        if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
            return;

        for (const Command& command : panel.Commands())
            RunIfPressed(command, true);
    }

    void Workspace::DrawFloating(Panel& panel)
    {
        const ImGuiDockNode& node = *ImGui::GetCurrentWindow()->DockNode;
        const ImGuiDockNode& root = *ImGui::DockNodeGetRootNode(ImGui::GetCurrentWindow()->DockNode);
        const ImVec2 min = root.Pos;
        const ImVec2 max(min.x + root.Size.x, min.y + root.Size.y);
        ImGuiWindow* host = node.HostWindow;

        // Over what the panel drew, as its picture reaches the edges
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->PushClipRect(min, max, false);
        drawList->AddRect(min, max, ToImU32(look::FloatingBorder), 0.0f, ImDrawFlags_None, theme::Scaled(theme::BorderSize));
        drawList->PopClipRect();
        ImGui::End();

        if (!host)
            return;

        // The head is the dock node's, so the buttons and the shadow are added to its window
        ImGui::Begin(host->Name);
        DrawOutsideShadow({ FromImVec2(min), FromImVec2(max) });

        ImGui::PushClipRect(min, max, false);
        ImGui::PushID(static_cast<int>(node.ID));
        const HeadButtons pressed = DrawHeadButtons(ImVec2(node.Pos.x + node.Size.x, node.Pos.y), false, panel.Info().Closable);
        ImGui::PopID();
        ImGui::PopClipRect();
        ImGui::End();

        if (pressed.Close)
            panel.Close();
        if (pressed.Fill)
            ToggleFill(panel);
    }

    void Workspace::DrawFilled(Panel& panel)
    {
        const PanelInfo& info = panel.Info();
        ImGuiWindow* original = ImGui::FindWindowByName(info.Title.c_str());

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float line = theme::Scaled(theme::BorderSize);
        const ImVec2 min(viewport->WorkPos.x, viewport->WorkPos.y + line);
        const ImVec2 size(viewport->WorkSize.x, viewport->WorkSize.y - line * 2.0f);

        ImGui::SetNextWindowPos(min);
        ImGui::SetNextWindowSize(size);
        if (std::exchange(panel.m_focusRequested, false))
            ImGui::SetNextWindowFocus();

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ToImVec4(theme::PanelBackground));
        ImGui::Begin(("##Filled" + info.Title).c_str(), nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking
            | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);

        // The head of a tab, with the panel's name as its one tab
        const float height = std::round(theme::Scaled(look::TabHeadHeight));
        const float padding = theme::Scaled(look::TabPadding);
        const float textWidth = ImGui::CalcTextSize(info.Title.c_str()).x;
        const float start = min.x + theme::Scaled(look::TabBarStart);
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        ImGui::SetCursorScreenPos(ImVec2(start, min.y));
        ImGui::InvisibleButton("##Tab", ImVec2(textWidth + padding * 2.0f, height), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
        const bool tabHovered = ImGui::IsItemHovered();

        drawList->AddRectFilled(ImVec2(min.x, min.y + height - line), ImVec2(min.x + size.x, min.y + height), ToImU32(theme::Border));
        drawList->AddText(ImVec2(start + padding, std::round(min.y + (height - ImGui::GetFontSize()) * 0.5f)), ToImU32(theme::Text), info.Title.c_str());
        DrawTabLine(*drawList, start + padding, start + padding + textWidth, min.y + height);

        const HeadButtons pressed = DrawHeadButtons(ImVec2(min.x + size.x, min.y), true, info.Closable);

        const bool unpadded = info.FillsWindow || info.Flush;
        ImGuiWindowFlags flags = unpadded ? ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse : ImGuiWindowFlags_None;
        if (info.FillsWindow)
            flags |= ImGuiWindowFlags_NoNavInputs;

        ImGui::SetCursorScreenPos(ImVec2(min.x, min.y + height));
        if (unpadded)
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::BeginChild("##Content", ImVec2(size.x, size.y - height), ImGuiChildFlags_NavFlattened | ImGuiChildFlags_AlwaysUseWindowPadding, flags);
        if (unpadded)
            ImGui::PopStyleVar();

        panel.m_visible = true;
        panel.m_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows | ImGuiFocusedFlags_NoPopupHierarchy);
        panel.m_hovered = ImGui::IsWindowHovered();
        RunCommands(panel);

        // By the ids and the state of its own window, so what is folded or unfolded there is here too
        ImGui::PushOverrideID(original->ID);
        ImGui::SetStateStorage(&original->StateStorage);
        panel.m_drawing = true;
        panel.Draw();
        panel.m_drawing = false;
        ImGui::SetStateStorage(nullptr);
        ImGui::PopID();

        ImGui::EndChild();
        ImGui::End();

        HandleTab(panel, tabHovered);

        if (pressed.Close)
            panel.Close();
        if (pressed.Fill || (pressed.Close && m_filled))
            m_filled = nullptr;
        if (!m_filled)
            panel.m_focusRequested = !pressed.Close;
    }
}
