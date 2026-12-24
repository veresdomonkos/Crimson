#include "crimson/editor/editor_application.hpp"

#include <crimson/assets/import_cache.hpp>
#include <crimson/core/core.hpp>
#include <crimson/core/log.hpp>
#include <crimson/core/profiler.hpp>
#include <crimson/scene/project/project.hpp>
#include <crimson/renderer/graphics_api.hpp>
#include <nfd.h>
#include <chrono>
#include <exception>
#include <utility>

#include "crimson/editor/editor_paths.hpp"
#include "crimson/editor/project_manager_mode.hpp"
#include "crimson/editor/project_session_mode.hpp"
#include "crimson/editor/ui/host.hpp"

namespace crimson::editor
{
    constexpr uint32_t kProjectManagerWidth = 1000;
    constexpr uint32_t kProjectManagerHeight = 620;
    constexpr uint32_t kEditorWidth = 1280;
    constexpr uint32_t kEditorHeight = 720;

    WindowData EditorApplication::StartWindow()
    {
        // The editor's callback replaces this one when it starts
        return WindowData{ "Crimson", kProjectManagerWidth, kProjectManagerHeight, [](Event&) {} };
    }

    EditorApplication::EditorApplication(Window& window, GraphicsBackend& graphics, GraphicsApi api, std::span<const EmbeddedFile> engineResources,
                                         const std::filesystem::path& projectPath)
        : m_running(true), m_lastTime(std::chrono::steady_clock::now()), m_window(window), m_graphics(graphics)
    {
        // Before anything resizes the window, as that sends events right away
        m_window.SetEventCallback(BIND_FN(OnEvent));

        if (NFD_Init() != NFD_OKAY)
            LOG_ERROR("[Editor] The folder picker is unavailable: {}", NFD_GetError());

        ImportCache::Engine().SetFolder(paths::EngineCacheFolder());
        ImportCache::Engine().Sweep({});

        const std::filesystem::path configFolder = paths::UserConfigFolder();

        m_ui              = std::make_unique<ui::Host>(m_window, *m_graphics.GPUResources, configFolder / "imgui.ini", engineResources);

        m_input           = std::make_unique<Input>();
        m_icons           = std::make_unique<EditorIcons>(*m_graphics.GPUResources);
        m_recentProjects  = std::make_unique<RecentProjects>(configFolder / "recent_projects.json");
        m_settings        = std::make_unique<EditorSettings>(configFolder / "settings.json");

        m_services = std::make_unique<EditorServices>(EditorServices{
            .AppWindow = m_window,
            .Graphics = m_graphics,
            .EngineResources = engineResources,
            .AppInput = *m_input,
            .RendererType = api,
            .Icons = *m_icons,
            .Recents = *m_recentProjects,
            .Settings = *m_settings,
            .OpenProject = [this](Project project) { m_requestedProject.emplace(std::move(project)); },
            .CloseProject = [this] { m_closeProjectRequested = true; }
        });

        m_lastTime = std::chrono::steady_clock::now();

        if (projectPath.empty())
        {
            ShowProjectManager();
            return;
        }

        if (auto project = Project::Load(projectPath))
            ShowProject(std::move(*project));
        else
            ShowProjectManager(std::move(project.error()));
    }

    EditorApplication::~EditorApplication()
    {
        // Before the backend is gone
        m_mode.reset();

        // The window outlives the editor, so its events must no longer reach it
        m_window.SetEventCallback([](Event&) {});

        NFD_Quit();
    }

    void EditorApplication::ShowProjectManager(std::string error)
    {
        m_mode.reset();

        if (!error.empty())
            LOG_ERROR("[Editor] {}", error);

        m_window.SetTitle("Crimson - Projects");
        m_window.Restore();
        m_window.SetSize(kProjectManagerWidth, kProjectManagerHeight);
        m_mode = std::make_unique<ProjectManagerMode>(*m_services, std::move(error));
    }

    void EditorApplication::ShowProject(Project project)
    {
        // The old mode's GPU resources go first, so two projects are never loaded at once
        m_mode.reset();

        m_recentProjects->Add(project);

        m_window.SetTitle(project.Name() + " - Crimson Editor");

        // The size is what it goes back to when no longer maximized
        m_window.SetSize(kEditorWidth, kEditorHeight);
        m_window.Maximize();

        m_mode = std::make_unique<ProjectSessionMode>(*m_services, std::move(project));
    }

    void EditorApplication::ApplyRequestedMode()
    {
        if (m_requestedProject)
        {
            Project project = std::move(*m_requestedProject);
            m_requestedProject.reset();
            ShowProject(std::move(project));
        }
        else if (m_closeProjectRequested)
        {
            ShowProjectManager();
        }
        else
        {
            return;
        }

        m_closeProjectRequested = false;

        // Loading isn't part of any frame, so the camera shouldn't see it as one
        m_lastTime = std::chrono::steady_clock::now();
    }

    void EditorApplication::Run()
    {
        while (m_running)
            RunFrame();
    }

    void EditorApplication::RunFrame()
    {
        const auto currentTime = std::chrono::steady_clock::now();
        const auto deltaTime = std::chrono::duration<float>(currentTime - m_lastTime).count();
        m_lastTime = currentTime;

        {
            CRIMSON_PROFILE_SCOPE("Poll Events");
            m_window.PollEvents();
        }
        RenderFrame(deltaTime);

        m_input->Update();
        m_mode->Update(deltaTime);
        m_icons->Sync();

        ApplyRequestedMode();

        CRIMSON_PROFILE_FRAME();
    }

    void EditorApplication::RenderFrame(float deltaTime)
    {
        CRIMSON_PROFILE_FUNCTION();

        auto& renderer = *m_graphics.Renderer;

        if (!renderer.CanRender())
            return;

        // First, as only the UI knows which views are seen in this frame
        m_ui->Build(deltaTime, [&] { m_mode->DrawUI(); });

        FrameRecorder frame = renderer.BeginRecording();
        m_mode->Record(frame);
        m_ui->RecordPass(frame);
        renderer.Submit(std::move(frame));
    }

	void EditorApplication::OnEvent(Event& event)
	{
        m_input->OnEvent(event);

        if (!m_mode || !m_mode->TakeEvent(event))
            m_ui->OnEvent(event);

		EventDispatcher dispatcher(event);

		dispatcher.Dispatch<WindowCloseEvent>([this](WindowCloseEvent& event) {
			RequestQuit();
			return true;
		});
	}
}
