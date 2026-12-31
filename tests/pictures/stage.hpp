#pragma once
#include <chrono>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string_view>

#include <glm/vec2.hpp>
#include <imgui.h>

#include <crimson/backends/sdl_desktop.hpp>
#include <crimson/editor/editor_application.hpp>
#include <crimson/editor/project_session_mode.hpp>
#include <crimson/editor/ui/host.hpp>
#include <crimson/renderer/desktop.hpp>

#include "pictures/picture.hpp"
#include "pictures/sample_projects.hpp"

namespace crimson::pictures
{
    // An editor on a hidden window, which a scenario brings to what its picture shows. It drives the editor only by what is
    // public, so a scenario does what a user could.
    class Stage
    {
    public:
        // The window has the size. The folder is for the projects and what the editor keeps for the user. It is removed
        // first, so one stage can't see what another left.
        Stage(backends::SDLDesktop& desktop, const std::filesystem::path& folder, glm::uvec2 size);

        // Each starts what is shown, so a scenario calls one of the three, first
        void ShowProjectManager(std::initializer_list<Sample> recent);
        void OpenProject(Sample sample);
        void ShowGallery(void (*draw)()); // parts of the UI layer, with no editor around them

        // Closes the project, which keeps how it was left, and shows the project manager
        void CloseProject();

        // Each throws when there is no such thing, so there is no picture of something else
        void SelectEntity(std::string_view name);
        void SelectAsset(std::string_view path);
        void ShowAsset(std::string_view path); // as a reference field does: in the Assets panel, which unfolds for a sub-asset
        void ShowPanel(std::string_view title);

        // Gives the editor's window another size, as maximizing it or dragging its edge would
        void Resize(glm::uvec2 size);

        // Puts the pointer on an item, by its id. Throws when no item with the id can be pointed at.
        void Point(ImGuiID item);

        // Puts the pointer at a place in the window, for what takes no keyboard focus and so can't be found by its id
        void PointAt(glm::vec2 position);

        // Makes the column of the layout that a panel is docked in this wide
        void SetPanelWidth(std::string_view title, float width);

        // Grabs an item and holds it that far from the middle of another, with the button still down
        void DragOnto(ImGuiID item, ImGuiID target, ImVec2 offset);

        // Right-clicks an item, by its id, which opens its context menu
        void RightClick(ImGuiID item);

        // Presses a button or a row, by its id. Throws when nothing was pressed, and names it by what.
        void Press(ImGuiID item, std::string_view what);

        // Runs frames for that long, as views and highlights follow the clock
        void Run(float seconds);

        // Runs on before a picture is taken: long enough for hover delays and thumbnails, and until a highlight is gone
        void Settle();

        // What the window shows
        [[nodiscard]] Picture Capture();

        // The part of the window that a panel is in
        [[nodiscard]] Area PanelArea(std::string_view title);

        [[nodiscard]] editor::ProjectSessionMode& Session();
        // As the window sends it, for what reads the game's input rather than the UI's
        void Send(WindowEvent& event) { m_app->OnEvent(event); }
        [[nodiscard]] editor::EditorSettings& Settings() { return m_app->Services().Settings; }
    private:
        // Notes the surface of the window the editor opens, which its picture is read from
        class NotingDesktop final : public Desktop
        {
        public:
            explicit NotingDesktop(backends::SDLDesktop& desktop) : m_desktop(desktop) {}

            [[nodiscard]] GraphicsBackend& Graphics() override { return m_desktop.Graphics(); }
            [[nodiscard]] OpenedWindow OpenWindow(const WindowData& data) override;
            [[nodiscard]] const Surface& LastSurface() const { return *m_surface; }
            [[nodiscard]] GpuResourceManager& Gpu() { return *m_desktop.Graphics().GPUResources; }
            void PollEvents() { m_desktop.PollEvents(); }
        private:
            backends::SDLDesktop& m_desktop;
            std::optional<Surface> m_surface;
        };

        // The UI alone, on a window of its own
        struct Gallery
        {
            Gallery(NotingDesktop& desktop, const std::filesystem::path& layoutFile, glm::uvec2 size, void (*draw)());

            OpenedWindow Opened; // before the UI, which needs it to the end
            editor::ui::Host Ui;
            void (*Draw)();
        };

        void Start(const std::filesystem::path& project);
        void RunFrames(int count); // each after the window got its events, as in the editor's own loop
        [[nodiscard]] AssetID FindAsset(std::string_view path);

        NotingDesktop m_desktop;
        std::filesystem::path m_folder;
        glm::uvec2 m_size;
        std::optional<editor::EditorApplication> m_app;
        std::optional<Gallery> m_gallery;
        std::chrono::steady_clock::time_point m_highlightEnd;
    };
}
