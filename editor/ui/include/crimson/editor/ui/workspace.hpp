#pragma once
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "crimson/editor/ui/commands.hpp"
#include "crimson/editor/ui/panel.hpp"

namespace crimson::editor::ui
{
    // What the line at the bottom of the window says
    struct StatusLine
    {
        std::string Message; // the last thing that was reported
        int Errors = 0;
        int Warnings = 0;
        std::string Info; // at the right, like the graphics API

        // Run by a click on the counts
        std::function<void()> ShowProblems;
    };

    // ImGui::NewFrame, in which ImGui draws the tab heads of floating panels, which then look like the docked ones
    void NewFrame();

    // The editor's window: the top line with the menus, the dock space, the status line and the panels
    class Workspace
    {
    public:
        Workspace();
        ~Workspace();

        Workspace(const Workspace&) = delete;
        Workspace& operator=(const Workspace&) = delete;

        template <typename T, typename... Args>
        T& AddPanel(Args&&... args)
        {
            auto panel = std::make_unique<T>(std::forward<Args>(args)...);
            T& added = *panel;
            Add(std::move(panel));
            return added;
        }

        // A command that works whichever panel is focused
        void AddCommand(Command command);

        // Tools drawn as one group in the middle of the top line every frame, and what comes after them, which doesn't move them
        void SetToolbar(std::function<void()> tools, std::function<void()> after = {})
        {
            m_toolbar = std::move(tools);
            m_afterToolbar = std::move(after);
        }

        // Asked every frame. Without it there is no status line.
        void SetStatus(std::function<StatusLine()> status) { m_status = std::move(status); }

        // The main menu and its shortcuts, the status line, the dock space, and then every open panel
        void Draw();

        [[nodiscard]] std::span<const std::unique_ptr<Panel>> Panels() const { return m_panels; }

        // The panel that covers the dock space for now, or null. The layout under it stays as it is.
        [[nodiscard]] const Panel* Filled() const { return m_filled; }

        // Fills the window with the panel, or if it already does, brings the layout back
        void ToggleFill(Panel& panel);

        // Puts every panel that docks back where the default layout has it, open or closed as at a first start, also one
        // that floats out of the dock. The windows of settings stay as they are.
        void ResetLayout();

        // Which of the panels that can be closed and dock are open, by title, for the next run to start with
        [[nodiscard]] std::map<std::string, bool> OpenPanels() const;
        void SetOpenPanels(const std::map<std::string, bool>& open);
    private:
        void Add(std::unique_ptr<Panel> panel);
        void DrawMainMenu();
        void DrawViewMenu();
        // Whether the panel is the only one of its tab head, which View then can't hide
        [[nodiscard]] bool IsAloneInItsDock(const Panel& panel) const;
        void DrawStatusLine();
        void DrawDockSpace();
        void DrawPanel(Panel& panel);
        void DrawFilled(Panel& panel);
        // Double click fills the window with the panel, and a right click opens the menu of its tab
        void HandleTab(Panel& panel, bool hovered);
        void DrawTabMenu();
        // What a docked panel adds to its tab head, in its dock node's window: the controls of its own, and the outline and
        // buttons of one that floats. Ends the panel's window.
        void DrawNodeHead(Panel& panel);
        void RunCommands(const Panel& panel) const;
        void DockWithSiblings(const Panel& panel);
    private:
        std::vector<std::unique_ptr<Panel>> m_panels;

        // The same panels in the order they are drawn in, which also sets their tabs
        std::vector<Panel*> m_drawOrder;

        std::vector<Command> m_commands;

        std::function<void()> m_toolbar;
        std::function<void()> m_afterToolbar;
        float m_toolbarWidth = 0.0f; // as of the last frame, to center it by

        std::function<StatusLine()> m_status;

        bool m_resetLayout = false;

        Panel* m_filled = nullptr;
        Panel* m_menuPanel = nullptr; // whose tab's menu is open
        bool m_openMenu = false;
    };
}
