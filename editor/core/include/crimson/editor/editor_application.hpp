#pragma once

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>

#include <crimson/core/embedded_resource.hpp>
#include <crimson/core/input.hpp>
#include <crimson/renderer/desktop.hpp>
#include <crimson/scene/project/project.hpp>

#include "crimson/editor/app_mode.hpp"
#include "crimson/editor/editor_icons.hpp"
#include "crimson/editor/editor_settings.hpp"
#include "crimson/editor/recent_projects.hpp"
#include "crimson/editor/ui/host.hpp"

namespace crimson::editor
{
    // What lives for the whole run: the editor's window, the UI, the user's settings and the mode being shown
	class EditorApplication
	{
	public:
        // Opens its window on the desktop, which must outlive the editor. An empty path starts with the project manager.
        EditorApplication(Desktop& desktop, std::span<const EmbeddedFile> engineResources, const std::filesystem::path& projectPath);
        ~EditorApplication();

        // Once a frame while IsRunning, after the desktop sent the window its events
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
        // Sets the smallest window again when the monitor's scaling is another
        void LimitWindowSize();
        void SetWindowIcon();

        // How big one pixel at 100% is in the unit of the window's size
        [[nodiscard]] float WindowUnit() const;

	    // --- Modes ---
	    void ShowProjectManager(std::string error = {});
	    void ShowProject(Project project);
	    void ApplyRequestedMode();
	private:
	    bool m_running;
        std::chrono::steady_clock::time_point m_lastTime;
        float m_limitedScale = 0.0f; // the scaling the smallest window size was set for

        GraphicsBackend& m_graphics;

        // Before what draws to it, so it closes after all of that is destroyed
        OpenedWindow m_window;

        // Before the rest, so the UI and its ImGui context are destroyed after everything that draws with them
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
