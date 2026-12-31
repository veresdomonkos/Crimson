#include "crimson/editor/editor_application.hpp"

#include <crimson/assets/import_cache.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/core/log.hpp>
#include <crimson/core/profiler.hpp>
#include <crimson/scene/project/project.hpp>
#include <nfd.h>
#include <chrono>
#include <exception>
#include <utility>

#include "crimson/editor/editor_paths.hpp"
#include "crimson/editor/editor_resources.hpp"
#include "crimson/editor/project_manager_mode.hpp"
#include "crimson/editor/project_session_mode.hpp"
#include "crimson/editor/ui/host.hpp"

namespace crimson::editor
{
    // Before the UI scale, in the shape of a screen
    constexpr float kProjectManagerWidth = 1120.0f;
    constexpr float kProjectManagerHeight = 630.0f;

    // Before the UI scale. Below this the docked panels can't all have their least size.
    constexpr float kMinimumWidth = 900.0f;
    constexpr float kMinimumHeight = 600.0f;

    static float UiScale(const EditorSettings& settings, const Window& window)
    {
        return ui_scale::Resolve(settings.GetUiScale(), window.ScreenHeight());
    }

    // What a length before the UI scale is in the window's unit
    static float WindowUnit(const Window& window, float scale)
    {
        // The window's unit is pixels on Windows and X11, and points where the screen has more pixels than those
        const float density = window.Width() > 0 ? static_cast<float>(window.PixelSize().x) / static_cast<float>(window.Width()) : 0.0f;
        return density > 0.0f ? scale / density : scale;
    }

    static void FitToProjectManager(Window& window, const EditorSettings& settings)
    {
        const float unit = WindowUnit(window, UiScale(settings, window));
        window.FitToScreen(static_cast<uint32_t>(kProjectManagerWidth * unit), static_cast<uint32_t>(kProjectManagerHeight * unit));
    }

    EditorApplication::EditorApplication(Desktop& desktop, std::span<const EmbeddedFile> engineResources, const std::filesystem::path& projectPath)
        : m_running(true), m_lastTime(std::chrono::steady_clock::now()), m_graphics(desktop.Graphics()),
          m_settings(std::make_unique<EditorSettings>(paths::UserConfigFolder() / "settings.json")),
          // Sized here also for a project that opens maximized, as this is where it goes back to
          m_window(desktop.OpenWindow({ "Crimson", static_cast<uint32_t>(kProjectManagerWidth), static_cast<uint32_t>(kProjectManagerHeight),
                                        [this](Window& window) { FitToProjectManager(window, *m_settings); } }))
    {
        Window& window = *m_window.Window;
        window.SetEventCallback([this](Event& event) { OnEvent(event); });

        if (NFD_Init() != NFD_OKAY)
            LOG_ERROR("[Editor] The folder picker is unavailable: {}", NFD_GetError());

        ImportCache::Engine().SetFolder(paths::EngineCacheFolder());
        ImportCache::Engine().Sweep({});

        SetWindowIcon();

        const std::filesystem::path configFolder = paths::UserConfigFolder();

        m_ui              = std::make_unique<ui::Host>(window, *m_graphics.GPUResources, configFolder / "imgui.ini", engineResources,
                                                       UiScale(*m_settings, window));

        m_input           = std::make_unique<Input>();
        m_icons           = std::make_unique<EditorIcons>(*m_graphics.GPUResources);
        m_recentProjects  = std::make_unique<RecentProjects>(configFolder / "recent_projects.json");

        LimitWindowSize();

        m_services = std::make_unique<EditorServices>(EditorServices{
            .AppWindow = window,
            .Graphics = m_graphics,
            .EngineResources = engineResources,
            .AppInput = *m_input,
            .Icons = *m_icons,
            .Recents = *m_recentProjects,
            .Settings = *m_settings,
            .OpenProject = [this](Project project) { m_requestedProject.emplace(std::move(project)); },
            .CloseProject = [this] { m_closeProjectRequested = true; }
        });

        m_lastTime = std::chrono::steady_clock::now();

        if (projectPath.empty())
            ShowProjectManager();
        else if (auto project = Project::Load(projectPath))
            ShowProject(std::move(*project));
        else
            ShowProjectManager(std::move(project.error()));

        // Only now, so that nothing is seen of it while it loads
        window.Show();
    }

    EditorApplication::~EditorApplication()
    {
        // Before the backend is gone
        m_mode.reset();

        NFD_Quit();
    }

    void EditorApplication::SetWindowIcon()
    {
        std::vector<Texture> images;

        for (const std::string_view path : { "icons/crimson.png", "icons/crimson_64.png", "icons/crimson_32.png", "icons/crimson_16.png" })
        {
            const EmbeddedFile* file = FindEmbeddedFile(GetEditorResources(), path);
            if (std::optional<Texture> image = file ? textures::Decode(file->Data) : std::nullopt)
                images.push_back(std::move(*image));
        }

        std::vector<WindowIcon> sizes;
        for (const Texture& image : images)
            sizes.push_back({ image.Width, image.Height, image.Pixels });

        m_window.Window->SetIcon(sizes);
    }

    void EditorApplication::ShowProjectManager(std::string error)
    {
        m_mode.reset();

        if (!error.empty())
            LOG_ERROR("[Editor] {}", error);

        m_window.Window->SetTitle("Crimson - Projects");
        m_window.Window->Restore();
        FitToProjectManager(*m_window.Window, *m_settings);
        m_mode = std::make_unique<ProjectManagerMode>(*m_services, std::move(error));
    }

    void EditorApplication::ShowProject(Project project)
    {
        // The old mode's GPU resources go first, so two projects are never loaded at once
        m_mode.reset();

        m_recentProjects->Add(project);

        m_mode = std::make_unique<ProjectSessionMode>(*m_services, std::move(project));

        // After the loading, or the last picture would be stretched over the screen for as long as it takes
        m_window.Window->Maximize();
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

    void EditorApplication::RunFrame()
    {
        const auto currentTime = std::chrono::steady_clock::now();
        const auto deltaTime = std::chrono::duration<float>(currentTime - m_lastTime).count();
        m_lastTime = currentTime;

        // Between frames, as nothing may be drawn at two scales
        m_ui->SetScale(UiScale(*m_settings, *m_window.Window));
        LimitWindowSize();
        RenderFrame(deltaTime);

        m_input->Update();
        m_mode->Update(deltaTime);
        m_icons->Sync();

        ApplyRequestedMode();

        CRIMSON_PROFILE_FRAME();
    }

    void EditorApplication::LimitWindowSize()
    {
        Window& window = *m_window.Window;

        const float scale = UiScale(*m_settings, window);
        if (scale == m_limitedScale || window.Width() == 0)
            return;

        m_limitedScale = scale;

        const float unit = WindowUnit(window, scale);
        window.SetMinimumSize(static_cast<uint32_t>(kMinimumWidth * unit), static_cast<uint32_t>(kMinimumHeight * unit));
    }

    void EditorApplication::RenderFrame(float deltaTime)
    {
        CRIMSON_PROFILE_FUNCTION();

        auto& renderer = *m_graphics.Renderer;

        if (!m_window.Window->IsVisible())
            return;

        // First, as only the UI knows which views are seen in this frame
        m_ui->Build(deltaTime, [&] { m_mode->DrawUI(); });

        FrameRecorder frame = renderer.BeginRecording();
        m_mode->Record(frame);
        const VSync vsync = m_settings->GetVSync() ? VSync::On : VSync::Off;
        m_ui->RecordPass(frame, frame.Present(m_window.Surface, m_window.Window->PixelSize(), vsync));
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
