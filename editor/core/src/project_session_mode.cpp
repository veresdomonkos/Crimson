#include "crimson/editor/project_session_mode.hpp"

#include <crimson/core/log.hpp>
#include <crimson/core/profiler.hpp>
#include <stb_image/stb_image_write.h>
#include <crimson/scene/scene_camera.hpp>
#include <crimson/scene/project/shader_includes.hpp>
#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <format>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <glm/gtc/matrix_transform.hpp>

#include "crimson/editor/editor_settings.hpp"
#include "crimson/editor/panels/asset_browser_panel.hpp"
#include "crimson/editor/panels/console_panel.hpp"
#include "crimson/editor/panels/hierarchy_panel.hpp"
#include "crimson/editor/panels/inspector_panel.hpp"
#include "crimson/editor/panels/preferences_panel.hpp"
#include "crimson/editor/panels/project_settings_panel.hpp"
#include "crimson/editor/panels/scene_settings_panel.hpp"
#include "crimson/editor/project_preview.hpp"
#include "crimson/editor/panels/scene_viewport_panel.hpp"
#include "crimson/editor/panels/viewport_panel.hpp"
#include "crimson/editor/script_editor.hpp"
#include "crimson/editor/ui/dialog.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    constexpr uint32_t kMainTargetWidth = 1920;
    constexpr uint32_t kMainTargetHeight = 1080;

    constexpr std::string_view kToneMapMaterial = "engine/materials/internal/M_ToneMap.mat";
    constexpr std::string_view kOutlineMaterial = "engine/materials/internal/M_Outline.mat";

    static std::string FormatTime(std::filesystem::file_time_type time)
    {
        const auto system = std::chrono::time_point_cast<std::chrono::system_clock::duration>(std::chrono::file_clock::to_sys(time));
        const std::time_t seconds = std::chrono::system_clock::to_time_t(system);

        std::ostringstream text;
        text << std::put_time(std::localtime(&seconds), "%Y-%m-%d %H:%M");
        return text.str();
    }

    ProjectSessionMode::ProjectSessionMode(EditorServices& services, Project project)
        : m_services(services),
          m_session(std::move(project), m_services.EngineResources, m_services.Recents, m_services.AppWindow, [this] { return IsEditing(); }),
          m_gpuAssets(m_session.GetAssets(), GpuResources()),
          m_assetThumbnails(std::make_unique<AssetThumbnails>(m_session.GetAssets(), GpuResources())),
          m_sceneView(m_camera, static_cast<float>(kMainTargetWidth) / kMainTargetHeight),
          m_plugins(MakeTypePlugins()),
          m_context{ .Session = m_session, .Thumbnails = *m_assetThumbnails, .Plugins = m_plugins,
                     .OpenCodeFile = [this](const std::filesystem::path& file) { script_editor::Open(m_services.Settings.GetScriptEditor(), file, m_session.GetProject().Root()); },
                     .ShowAsset = [this](AssetID asset) { m_assetBrowser->Ping(asset); },
                     .ShowEntity = [this](ConstEntity entity) { m_hierarchy->Ping(entity); },
                     .ShowAction = [this](ActionID action) { m_projectSettings->ShowAction(action); },
                     .FocusEntity = [this](ConstEntity entity) { FocusOn(entity); } },
          m_sceneTarget(GpuResources(), kMainTargetWidth, kMainTargetHeight),
          m_gameTarget(GpuResources(), kMainTargetWidth, kMainTargetHeight),
          m_notifications([this] { m_console->Show(); })
    {
        LOG_INFO("[Editor] Opening project '{}' at {}", m_session.GetProject().Name(), m_session.GetProject().Root().string());

        // For code editors to find the engine's shader headers, which may have changed since the project was last open
        ExportShaderIncludes(m_session.GetProject(), m_services.EngineResources);

        // What the renderer draws with besides the scene's own: the tone mapping and the outlines. Nothing refers to them, so
        // nothing else loads them.
        const AssetDatabase& database = m_session.GetAssets().Database();
        m_session.GetAssetEditor().Load(database.Find<Material>(kToneMapMaterial));
        m_session.GetAssetEditor().Load(database.Find<Material>(kOutlineMaterial));

        // The renderer looks up what it uses from the first frame, and the setup below already does
        m_gpuAssets.Sync();

        m_sceneRenderer = std::make_unique<SceneRenderer>(GpuResources(), *m_services.Graphics.Renderer, m_gpuAssets, m_session.GetAssets().Database());
        m_gizmoRenderer = std::make_unique<GizmoRenderer>(GpuResources(), m_services.EngineResources);
        SetupRenderer();
        SetupUI();
        SetupCommands();

        m_cameraController = std::make_unique<SceneCameraController>(m_camera, m_services.AppInput, m_services.AppWindow, *m_sceneViewport);

        Restore();
    }

    ProjectSessionMode::~ProjectSessionMode()
    {
        // Frames still in flight are using all of this
        m_services.Graphics.Device->WaitIdle();

        Remember();
        SavePreview();
    }

    std::filesystem::path ProjectSessionMode::StateFile() const
    {
        return m_session.GetProject().DataDir() / "editor.json";
    }

    void ProjectSessionMode::Restore()
    {
        const EditorSettings::Layout& layout = m_services.Settings.GetLayout();

        m_workspace.SetOpenPanels(layout.Panels);
        m_sceneViewport->SetTool(static_cast<SceneTool>(std::clamp(layout.Tool, 0, static_cast<int>(SceneTool::EditShape))));
        m_sceneViewport->SetSpace(static_cast<ui::GizmoSpace>(std::clamp(layout.Space, 0, static_cast<int>(ui::GizmoSpace::World))));
        m_gamePanel->SetRatio(layout.GameRatio);
        m_sceneViewport->SetGizmoSettings(layout.Gizmos);
        m_console->SetView({ layout.ShowMessages, layout.ShowWarnings, layout.ShowErrors, layout.GroupMessages, layout.ConsoleDetailsWidth });

        std::map<std::string, PickerWindow::View> views;
        for (const auto& [kind, pictures] : layout.PickerPictures)
            views[kind] = pictures ? PickerWindow::View::Grid : PickerWindow::View::List;
        m_context.Picker.SetViews(std::move(views));

        if (layout.TileSize > 0.0f)
            m_assetBrowser->SetTileSize(layout.TileSize);
        if (layout.FolderTreeWidth > 0.0f)
            m_assetBrowser->SetTreeWidth(layout.FolderTreeWidth);
        ui::props::SetLabelWidth(layout.LabelWidth);

        m_state = project_state::Load(StateFile());
        m_assetBrowser->SetFolder(m_state.AssetsFolder);
        ui::SetFoldedSections(m_state.FoldedSections);
        ShowSceneState();
    }

    void ProjectSessionMode::Remember()
    {
        const ConsolePanel::View console = m_console->GetView();

        EditorSettings::Layout layout{
            .Panels = m_workspace.OpenPanels(),
            .Tool = static_cast<int>(m_sceneViewport->Tool()),
            .Space = static_cast<int>(m_sceneViewport->Space()),
            .Gizmos = m_sceneViewport->GetGizmoSettings(),
            .GameRatio = m_gamePanel->Ratio(),
            .ShowMessages = console.Messages,
            .ShowWarnings = console.Warnings,
            .ShowErrors = console.Errors,
            .GroupMessages = console.Group,
            .TileSize = m_assetBrowser->TileSize(),
            .LabelWidth = ui::props::LabelWidth(),
            .FolderTreeWidth = m_assetBrowser->TreeWidth(),
            .ConsoleDetailsWidth = console.DetailsWidth
        };
        for (const auto& [kind, view] : m_context.Picker.Views())
            layout.PickerPictures[kind] = view == PickerWindow::View::Grid;

        m_services.Settings.SetLayout(std::move(layout));

        const ProjectState before = m_state;
        m_state.AssetsFolder = m_assetBrowser->Folder();
        m_state.FoldedSections = ui::FoldedSections();
        KeepSceneState();

        if (m_state != before && m_session.GetProject().EnsureDataDir())
            project_state::Save(StateFile(), m_state);
    }

    void ProjectSessionMode::KeepSceneState()
    {
        if (m_stateScene)
            m_state.Scenes[m_stateScene] = { m_hierarchy->Closed(), m_cameraController->State() };
    }

    void ProjectSessionMode::ShowSceneState()
    {
        m_stateScene = m_session.GetSceneAsset();

        const auto found = m_state.Scenes.find(m_stateScene);
        const SceneState state = found != m_state.Scenes.end() ? found->second : SceneState{};

        m_hierarchy->SetClosed(state.Closed);

        if (state.Camera)
            m_cameraController->SetState(*state.Camera);
        else
            m_cameraController->FrameAll(m_session.GetScene(), m_session.GetAssets());
    }

    void ProjectSessionMode::SavePreview()
    {
        if (!m_sceneDrawn || !m_session.GetProject().EnsureDataDir())
            return;

        const glm::uvec2 size = m_sceneTarget.Size();
        const std::vector<std::byte> pixels = GpuResources().ReadColorPixels(m_sceneTarget.GetTexture());

        // Smaller, as it is only shown small, by the average of each square of pixels
        const uint32_t step = std::max(1u, (size.x + kPreviewWidth - 1) / kPreviewWidth);
        const glm::uvec2 small = glm::max(size / step, glm::uvec2(1));
        std::vector<uint8_t> preview(std::size_t{ small.x } * small.y * 4, 255);

        for (uint32_t y = 0; y < small.y; ++y)
        {
            // The first row that was read is the bottom one
            const uint32_t top = size.y - 1 - y * step;

            for (uint32_t x = 0; x < small.x; ++x)
            {
                for (int channel = 0; channel < 3; ++channel)
                {
                    uint32_t sum = 0;
                    for (uint32_t dy = 0; dy < step; ++dy)
                        for (uint32_t dx = 0; dx < step; ++dx)
                            sum += std::to_integer<uint32_t>(pixels[(std::size_t{ top - dy } * size.x + x * step + dx) * 4 + channel]);

                    preview[(std::size_t{ y } * small.x + x) * 4 + channel] = static_cast<uint8_t>(sum / (step * step));
                }
            }
        }

        const std::u8string file = (m_session.GetProject().DataDir() / kPreviewFile).u8string();
        if (!stbi_write_png(reinterpret_cast<const char*>(file.c_str()), static_cast<int>(small.x), static_cast<int>(small.y), 4, preview.data(), static_cast<int>(small.x * 4)))
            LOG_WARN("[Editor] Can't save the project's picture");
    }

    void ProjectSessionMode::SetupRenderer()
    {
        const AssetManager& assets = m_session.GetAssets();

        m_sceneRenderer->SetToneMapMaterial(assets.Database().Find<Material>(kToneMapMaterial));
        m_sceneRenderer->SetOutlineMaterial(assets.Database().Find<Material>(kOutlineMaterial));
    }

    void ProjectSessionMode::SetupUI()
    {
        m_sceneViewport = &m_workspace.AddPanel<SceneViewportPanel>(m_sceneTarget, m_context, m_sceneView);
        m_workspace.AddPanel<ViewportPanel>(ui::PanelInfo{ .Title = "Shadow Map", .Icon = ui::icons::kTexture, .Slot = ui::DockSlot::Right, .TabOrder = 2, .OpenAtStart = false, .FillsWindow = true },
                                                m_sceneRenderer->GetShadowAtlas(), 1.0f);
        m_gamePanel = &m_workspace.AddPanel<GamePanel>(m_gameTarget, m_session, m_frameStats);
        m_assetBrowser = &m_workspace.AddPanel<AssetBrowserPanel>(m_context, m_services.AppWindow);
        m_console = &m_workspace.AddPanel<ConsolePanel>([this](const std::string& path, int line) { OpenCodeAt(path, line); });
        m_hierarchy = &m_workspace.AddPanel<HierarchyPanel>(m_context);

        for (ui::Command& command : m_hierarchy->EntityCommands())
            m_workspace.AddCommand(std::move(command));
        m_workspace.AddPanel<InspectorPanel>(m_context);
        m_workspace.AddPanel<SceneSettingsPanel>(m_context);
        m_preferences = &m_workspace.AddPanel<PreferencesPanel>(m_services.Settings, m_services.AppWindow);
        m_projectSettings = &m_workspace.AddPanel<ProjectSettingsPanel>(m_context, m_services.AppInput, m_services.AppWindow);

        m_workspace.SetToolbar([this] { DrawPlayToolbar(); }, [this] { DrawPlayTime(); });
        m_workspace.SetStatus([this] { return Status(); });
    }

    void ProjectSessionMode::OpenCodeAt(const std::string& path, int line)
    {
        const std::filesystem::path root = m_session.GetProject().Root();

        // A shader of the engine is part of the program, with no file to open
        if (!std::filesystem::is_regular_file(root / path))
            return;

        script_editor::Open(m_services.Settings.GetScriptEditor(), root / path, root, line);
    }

    ui::StatusLine ProjectSessionMode::Status()
    {
        return { .Message = m_notifications.Last(), .Errors = m_console->ErrorCount(), .Warnings = m_console->WarningCount(),
                 .Info = m_services.Graphics.Api == GraphicsApi::Vulkan ? "Vulkan" : "OpenGL",
                 .ShowProblems = [this] { m_console->Show(); } };
    }

    void ProjectSessionMode::UpdateTitle()
    {
        std::string title = m_session.GetProject().Name();

        if (const AssetInfo* info = m_session.GetAssets().Database().GetInfo(m_session.GetSceneAsset()))
            title += " / " + std::filesystem::path(info->Path).filename().string() + (m_session.IsSceneChanged() ? " *" : "");

        title += " - Crimson";

        if (title == m_title)
            return;

        m_services.AppWindow.SetTitle(title);
        m_title = std::move(title);
    }

    void ProjectSessionMode::DrawPlayToolbar()
    {
        const PlayMode& play = m_session.GetPlayMode();
        const bool playing = play.IsPlaying();

        // One button to play and to stop, with an id of its own as its icon changes. Stays lit while the game runs, rather than dimmed.
        const std::string playOrStop = std::string(playing ? ui::icons::kStop : ui::icons::kPlay) + "###Play";
        if (ui::ToolButton(playOrStop, playing, ui::theme::TextOnAccent))
        {
            m_session.SetPlaying(!playing);

            if (!playing)
            {
                m_returnToScene = m_sceneViewport->IsVisible() && !m_gamePanel->IsVisible();
                m_gameCameUp = false;
                m_gamePanel->Show();
            }
        }
        ui::Tooltip(playing ? "Stop" : "Play");

        {
            const ui::Disabled disabled(!playing);
            if (ui::ToolButton(ui::icons::kPause, play.IsPaused()))
                m_session.SetPaused(!play.IsPaused());
            ui::Tooltip("Pause");
        }

        {
            const ui::Disabled disabled(!playing || !play.IsPaused());
            if (ui::ToolButton(ui::icons::kStep))
                m_session.Step();
            ui::Tooltip("Run one step");
        }
    }

    void ProjectSessionMode::DrawPlayTime()
    {
        const PlayMode& play = m_session.GetPlayMode();

        if (play.IsPlaying())
        {
            const auto seconds = static_cast<int>(play.Seconds());
            ui::Text(std::format("{}:{:02}", seconds / 60, seconds % 60), ui::TextStyle::Muted);
        }
    }

    // "Undo", or "Undo Rename" for a step with a label
    static std::string WithLabel(std::string_view action, std::string_view label)
    {
        return label.empty() ? std::string(action) : std::string(action) + " " + std::string(label);
    }

    void ProjectSessionMode::SetupCommands()
    {
        // Undoing and redoing can create entities, which load GPU resources, so they wait until after the frame
        m_workspace.AddCommand({ .MenuPath = "File/Save All", .Priority = 0, .Shortcuts = { { Key::S, KeyModifiers::Control } },
                                 .Run = [this] { SaveAll(); } });

        m_workspace.AddCommand({ .MenuPath = "File/Close Project", .Priority = 20,
                                 .Run = [this] { RequestClose(m_services.CloseProject); } });

        m_workspace.AddCommand({ .MenuPath = "Edit/Undo", .Priority = 100, .Shortcuts = { { Key::Z, KeyModifiers::Control } }, .Repeats = true,
                                 .Enabled = [this] { return m_session.GetHistory().CanUndo(); },
                                 .Text = [this] { return WithLabel("Undo", m_session.GetHistory().UndoLabel()); },
                                 .Run = [this] { m_context.Deferred.emplace_back([this] { m_session.Undo(); }); } });

        m_workspace.AddCommand({ .MenuPath = "Edit/Redo", .Priority = 101,
                                 .Shortcuts = { { Key::Y, KeyModifiers::Control }, { Key::Z, KeyModifiers::Control | KeyModifiers::Shift } }, .Repeats = true,
                                 .Enabled = [this] { return m_session.GetHistory().CanRedo(); },
                                 .Text = [this] { return WithLabel("Redo", m_session.GetHistory().RedoLabel()); },
                                 .Run = [this] { m_context.Deferred.emplace_back([this] { m_session.Redo(); }); } });

        m_workspace.AddCommand({ .MenuPath = "Edit/Preferences...", .Priority = 150,
                                 .Run = [this] { m_preferences->Show(); } });

        m_workspace.AddCommand({ .MenuPath = "Edit/Project Settings...", .Priority = 151,
                                 .Run = [this] { m_projectSettings->Show(); } });

        // While flying, F is a key of the camera
        m_workspace.AddCommand({ .Shortcuts = { { Key::F } },
                                 .Enabled = [this] { return m_session.GetSelected() && !m_services.AppInput.IsMouseButtonDown(MouseButton::Right); },
                                 .Run = [this] { FocusOn(m_session.GetSelected()); } });
    }

    // Looking through a camera, the view is the camera's, so there is nothing to move
    void ProjectSessionMode::FocusOn(ConstEntity entity)
    {
        if (!m_sceneView.GetLookThrough(m_session.GetScene()))
            m_cameraController->Frame(m_session.GetScene(), entity, m_session.GetAssets());
    }

    void ProjectSessionMode::RunDeferred()
    {
        // An action can add more, which run in the same go
        for (size_t i = 0; i < m_context.Deferred.size(); ++i)
        {
            const std::function<void()> action = std::move(m_context.Deferred[i]);
            action();
        }

        m_context.Deferred.clear();
    }

    bool ProjectSessionMode::IsEditing() const
    {
        return ui::input::IsEditingItem() || m_context.GizmoInUse || m_context.Picker.IsInUse();
    }

    bool ProjectSessionMode::SaveAll()
    {
        const bool saved = m_session.SaveAll();

        // What went wrong is already in the Console, and on screen, as each failure logs an error
        if (saved)
        {
            const char* text = m_session.GetPlayMode().IsPlaying() ? "Saved. Changes in the running scene are gone after Stop" : "Saved";
            m_notifications.Push(Notifications::Kind::Success, text);
        }

        return saved;
    }

    bool ProjectSessionMode::TakeEvent(Event& event)
    {
        return m_projectSettings->TakeEvent(event) || m_gamePanel->TakeEvent(event);
    }

    void ProjectSessionMode::RequestClose(std::function<void()> proceed)
    {
        m_session.RequestClose(std::move(proceed));
    }

    void ProjectSessionMode::DrawUnsavedChangesDialog()
    {
        ui::Dialog dialog("Unsaved Changes", "UnsavedChanges", [this] { return m_session.IsClosePending(); });
        if (!dialog)
            return;

        std::vector<AssetID> unsaved = m_session.UnsavedAssets();
        if (m_session.IsSceneChanged())
            unsaved.insert(unsaved.begin(), m_session.GetSceneAsset());

        std::string names;
        for (const AssetID id : unsaved)
        {
            if (const AssetInfo* info = m_session.GetAssets().Database().GetInfo(id))
                names += (names.empty() ? "" : "\n") + info->Path;
        }

        dialog.Paragraph("These have changes that aren't saved:");
        dialog.Paragraph(names);

        const std::optional<ui::DialogRole> pressed =
            dialog.Buttons({ { "Save All" }, { "Discard", ui::DialogRole::Discard }, { "Cancel", ui::DialogRole::Cancel } });

        // Stays if something couldn't be saved, as it is better than losing the edit
        if (pressed == ui::DialogRole::Main && m_session.SaveAllAndClose())
            m_notifications.Push(Notifications::Kind::Success, "Saved");
        else if (pressed == ui::DialogRole::Discard)
            m_session.DiscardAllAndClose();
        else if (pressed == ui::DialogRole::Cancel)
            m_session.CancelClose();
    }

    void ProjectSessionMode::DrawRecoveryDialog()
    {
        ui::Dialog dialog("Recover Scene", "RecoverScene", [this] { return m_session.GetOfferedRecovery().has_value(); });
        if (!dialog)
            return;

        const AssetInfo* info = m_session.GetAssets().Database().GetInfo(m_session.GetSceneAsset());

        dialog.Paragraph(std::format("The editor didn't close normally after changes to {} that were never saved.", info ? info->Path : "this scene"));
        dialog.Paragraph(std::format("A copy of them from {} was kept.", FormatTime(*m_session.GetOfferedRecovery())));

        const std::optional<ui::DialogRole> pressed = dialog.Buttons({ { "Restore" }, { "Discard", ui::DialogRole::Discard } });

        if (pressed == ui::DialogRole::Main)
            m_session.RestoreRecovery();
        else if (pressed == ui::DialogRole::Discard)
            m_session.DiscardRecovery();
    }

    void ProjectSessionMode::DrawReloadDialog()
    {
        ui::Dialog dialog("Scene Changed on Disk", "SceneChangedOnDisk", [this] { return m_session.IsReloadPending(); });
        if (!dialog)
            return;

        const AssetInfo* info = m_session.GetAssets().Database().GetInfo(m_session.GetSceneAsset());

        dialog.Paragraph(std::format("{} was changed outside the editor, and the scene has changes that aren't saved.", info ? info->Path : "The scene"));
        dialog.Paragraph("Keeping your changes replaces what the file says the next time you save.");

        const std::optional<ui::DialogRole> pressed = dialog.Buttons({ { "Keep My Changes" }, { "Reload", ui::DialogRole::Discard } });

        if (pressed == ui::DialogRole::Main)
            m_session.KeepSceneEdits();

        // The scene is drawn from, so it is replaced between frames
        if (pressed == ui::DialogRole::Discard)
            m_context.Deferred.emplace_back([this] { m_session.ReloadScene(); });
    }

    void ProjectSessionMode::DrawUI()
    {
        // The Scene view sets it again while the gizmo is dragged, and may not draw the gizmo at all
        m_context.GizmoInUse = false;

        m_workspace.Draw();
        UpdateTitle();

        // Above the panels
        m_notifications.Draw();

        m_context.Picker.Draw();
        DrawUnsavedChangesDialog();
        DrawRecoveryDialog();
        DrawReloadDialog();
    }

    void ProjectSessionMode::Record(FrameRecorder& frame)
    {
        // The panels edit while they are drawn, and what they just assigned has no GPU copy yet
        m_gpuAssets.Sync();

        const Scene& scene = m_session.GetScene();
        const SceneEnvironment& environment = m_session.GetSettings().Environment;

        m_sceneRenderer->SetToneMapping(environment.Exposure, environment.ToneMapper);

        FrameLighting& lighting = frame.Lighting();
        lighting.AmbientColor = environment.Ambient.Rgb;
        m_sceneRenderer->BuildLighting(scene, lighting);

        // Only what is seen is drawn
        std::vector<SceneViewInfo> views;

        if (m_sceneViewport->IsVisible())
        {
            views.push_back(m_sceneTarget.ViewFrom(m_sceneView.GetView(scene), m_session.GetSelected()));
            m_sceneDrawn = true;
        }

        if (const ConstEntity camera = FindMainCamera(scene, scene.GetSettings().MainCamera); camera && m_gamePanel->IsVisible())
        {
            const CameraView view = ComputeCameraView(camera.Get<CameraComponent>(), camera.Get<WorldTransformComponent>().Matrix, m_gameTarget.Aspect());
            views.push_back(m_gameTarget.ViewFrom(view, {}));
        }

        m_sceneRenderer->Record(frame, scene, views);

        // Over the picture once it is done, and only in the Scene view
        if (m_sceneViewport->IsVisible())
        {
            // A camera sees what the Game view's shape lets it
            const float gameAspect = m_gamePanel->Ratio() > 0.0f ? m_gamePanel->Ratio() : m_gameTarget.Aspect();

            m_gizmoRenderer->Record(frame, m_sceneViewport->CollectSceneGizmos(gameAspect), m_sceneView.GetView(scene),
                                    m_sceneTarget.GetTexture(), m_sceneTarget.GetDepth(), m_sceneTarget.Size(), ui::theme::Scaled(1.0f));
        }
    }

    void ProjectSessionMode::Update(float deltaTime)
    {
        RunDeferred();
        m_session.Update(deltaTime);
        ReturnFromGame();

        // Another scene was opened, which the camera and the Hierarchy don't know of yet
        if (m_session.GetSceneAsset() != m_stateScene)
        {
            KeepSceneState();
            ShowSceneState();
        }

        // With the recovery copy's rhythm, for a crash to lose little
        m_sinceRemembered += deltaTime;
        if (m_sinceRemembered >= ProjectSession::kRecoverySeconds)
        {
            m_sinceRemembered = 0.0f;
            Remember();
        }

        const Input input = m_gamePanel->HasInput() ? m_services.AppInput.SeenFrom(m_gamePanel->GetImagePosition()) : Input{};
        m_session.RunGame(deltaTime, input);

        // Once the edits and what the session did are in, and not in Record, as the UI that was built shows them
        m_assetThumbnails->Sync();

        m_sceneView.Update(m_session.GetScene());
        UpdateFrameStats();

        // Often enough for a shader saved in another program to show up about right away
        constexpr float kShaderCheckSeconds = 0.5f;

        m_sinceShaderCheck += deltaTime;
        if (m_sinceShaderCheck >= kShaderCheckSeconds)
        {
            m_sinceShaderCheck = 0.0f;

            m_session.ReimportChanged();
        }

        if (const size_t missing = m_session.TakeMissingAssets())
        {
            const std::string text = missing == 1
                ? "1 asset this scene uses is missing, see the Console"
                : std::to_string(missing) + " assets this scene uses are missing, see the Console";

            m_notifications.Push(Notifications::Kind::Warning, text);
        }

        const std::optional<glm::vec3> side = m_sceneViewport->TakeViewSide();
        const bool toggleProjection = m_sceneViewport->TakeProjectionToggle();

        // The editor camera stays where it is while a scene camera is looked through
        if (m_sceneView.GetLookThrough(m_session.GetScene()))
            m_cameraController->CancelGesture();
        else
        {
            if (side)
                m_cameraController->ViewFrom(*side);
            if (toggleProjection)
                m_cameraController->ToggleProjection();

            m_cameraController->Update(deltaTime);
        }
    }

    void ProjectSessionMode::ReturnFromGame()
    {
        if (!m_returnToScene)
            return;

        if (m_session.GetPlayMode().IsPlaying())
        {
            if (m_gamePanel->IsVisible())
                m_gameCameUp = true;
            else if (m_gameCameUp)
                m_returnToScene = false;
        }
        else if (m_gameCameUp)
        {
            m_sceneViewport->Show();
            m_returnToScene = false;
        }
    }

    void ProjectSessionMode::UpdateFrameStats()
    {
        const auto now = std::chrono::steady_clock::now();
        FrameStats& stats = m_frameStats;

        stats.Render = m_services.Graphics.Renderer->GetStats();

        if (stats.LastFrameTime)
        {
            const double frameSeconds = std::chrono::duration<double>(now - *stats.LastFrameTime).count();

            stats.WindowSeconds += frameSeconds;
            stats.WindowWaitSeconds += stats.Render.WaitSeconds;
            stats.WindowWorstSeconds = std::max(stats.WindowWorstSeconds, frameSeconds);
            ++stats.WindowFrames;

            if (stats.WindowSeconds >= 1.0)
            {
                const double frames = stats.WindowFrames;

                stats.AverageFps = static_cast<float>(frames / stats.WindowSeconds);
                stats.AverageFrameMs = static_cast<float>(stats.WindowSeconds / frames * 1000.0);
                stats.WorstFrameMs = static_cast<float>(stats.WindowWorstSeconds * 1000.0);
                stats.AverageWaitMs = static_cast<float>(stats.WindowWaitSeconds / frames * 1000.0);
                stats.AverageCpuMs = stats.AverageFrameMs - stats.AverageWaitMs;

                stats.WindowSeconds = 0.0;
                stats.WindowWaitSeconds = 0.0;
                stats.WindowWorstSeconds = 0.0;
                stats.WindowFrames = 0;
            }
        }

        stats.LastFrameTime = now;
    }
}
