#pragma once
#include <functional>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "crimson/editor/ui/commands.hpp"
#include "crimson/editor/ui/panel.hpp"
#include "crimson/editor/ui/types.hpp"

namespace crimson::editor::ui
{
    // A frame around the whole window, over everything in it
    void DrawWindowFrame(Color color, float thickness);

    // The editor's window: the main menu, the dock space and the panels in it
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

        // Drawn in the middle of the menu bar every frame
        void SetToolbar(std::function<void()> draw) { m_toolbar = std::move(draw); }

        // The main menu and its shortcuts, the dock space, and then every open panel
        void Draw();

        [[nodiscard]] std::span<const std::unique_ptr<Panel>> Panels() const { return m_panels; }
    private:
        void Add(std::unique_ptr<Panel> panel);
        void DrawMainMenu();
        void DrawViewMenu();
        void DrawDockSpace();
        void DrawPanel(Panel& panel);
        void DockWithSiblings(const Panel& panel);
    private:
        std::vector<std::unique_ptr<Panel>> m_panels;

        // The same panels in the order they are drawn in, which also sets their tabs
        std::vector<Panel*> m_drawOrder;

        std::vector<Command> m_commands;

        std::function<void()> m_toolbar;
        float m_toolbarWidth = 0.0f; // as of the last frame, to center it by

        bool m_resetLayout = false;
    };
}
