#pragma once
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "crimson/editor/ui/commands.hpp"
#include "crimson/editor/ui/panel.hpp"
#include "crimson/editor/ui/types.hpp"

namespace crimson::editor::ui
{
    // A frame around the whole window, over everything in it
    void DrawWindowFrame(Color color);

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
    private:
        void Add(std::unique_ptr<Panel> panel);
        void DrawMainMenu();
        void DrawViewMenu();
        // Whether the panel is the only one of its tab head, which View then can't hide
        [[nodiscard]] bool IsAloneInItsDock(const Panel& panel) const;
        void DrawStatusLine();
        void DrawDockSpace();
        void DrawPanel(Panel& panel);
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
    };
}
