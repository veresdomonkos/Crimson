#pragma once

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>

#include <crimson/core/embedded_resource.hpp>
#include <crimson/core/input.hpp>
#include <crimson/core/window.hpp>
#include <crimson/renderer/graphics_api.hpp>
#include <crimson/renderer/graphics_backend.hpp>
#include <crimson/scene/project/project.hpp>

#include "crimson/editor/app_mode.hpp"
#include "crimson/editor/editor_icons.hpp"
#include "crimson/editor/editor_settings.hpp"
#include "crimson/editor/recent_projects.hpp"
#include "crimson/editor/ui/host.hpp"

namespace crimson::editor
{
    // What lives for the whole run in a window the caller opened: the UI, the user's settings and the mode being shown
	class EditorApplication
	{
	public:
        // The window and backend must outlive the editor; api is the one they were opened with. An empty path starts
        // with the project manager.
        EditorApplication(Window& window, GraphicsBackend& graphics, GraphicsApi api, std::span<const EmbeddedFile> engineResources,
                          const std::filesystem::path& projectPath);
        ~EditorApplication();

        // What the caller opens the window with, before the editor sets its title and size
        [[nodiscard]] static WindowData StartWindow();

        // Once a frame while IsRunning, after the window sent its events
		void RunFrame();
        // What the window calls for each of its events, also for driving the editor from outside
        void OnEvent(Event& event);
		[[nodiscard]] EditorServices& Services() { return *m_services; }
		[[nodiscard]] AppMode& CurrentMode() { return *m_mode; }
		[[nodiscard]] const AppMode& CurrentMode() const { return *m_mode; }
		[[nodiscard]] bool IsRunning() const { return m_running; }

		// The same as the window's close button
		void RequestQuit() { m_mode->RequestClose([this] { m_running = false; }); }
	private:
	    // --- Frame ---
        void RenderFrame(float deltaTime);

	    // --- Modes ---
	    void ShowProjectManager(std::string error = {});
	    void ShowProject(Project project);
	    void ApplyRequestedMode();
	private:
	    bool m_running;
        std::chrono::steady_clock::time_point m_lastTime;

        Window& m_window;
        GraphicsBackend& m_graphics;

        // Declared first, so the UI and its ImGui context are destroyed after everything that draws with them
        std::unique_ptr<ui::Host>        m_ui;

	    std::unique_ptr<Input>           m_input;
	    std::unique_ptr<EditorIcons>     m_icons;
	    std::unique_ptr<RecentProjects>  m_recentProjects;
	    std::unique_ptr<EditorSettings>  m_settings;
	    std::unique_ptr<EditorServices>  m_services;

	    std::unique_ptr<AppMode> m_mode;

	    std::optional<Project> m_requestedProject;
	    bool m_closeProjectRequested = false;
	};
}
