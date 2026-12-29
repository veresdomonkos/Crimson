#pragma once
#include <functional>
#include <memory>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/gpu/gpu_assets.hpp>
#include <crimson/scene/project/project.hpp>
#include <crimson/scene/scene_renderer.hpp>

#include "crimson/editor/app_mode.hpp"
#include "crimson/editor/editor_camera.hpp"
#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/frame_stats.hpp"
#include "crimson/editor/gizmos/gizmo_renderer.hpp"
#include "crimson/editor/inspector/type_plugin.hpp"
#include "crimson/editor/project_session.hpp"
#include "crimson/editor/project_state.hpp"
#include "crimson/editor/scene_camera_controller.hpp"
#include "crimson/editor/scene_view.hpp"
#include "crimson/editor/view_target.hpp"
#include "crimson/editor/panels/asset_browser_panel.hpp"
#include "crimson/editor/panels/console_panel.hpp"
#include "crimson/editor/panels/game_panel.hpp"
#include "crimson/editor/panels/hierarchy_panel.hpp"
#include "crimson/editor/panels/notifications.hpp"
#include "crimson/editor/panels/preferences_panel.hpp"
#include "crimson/editor/panels/project_settings_panel.hpp"
#include "crimson/editor/panels/scene_viewport_panel.hpp"
#include "crimson/editor/panels/viewport_panel.hpp"
#include "crimson/editor/ui/workspace.hpp"

namespace crimson::editor
{
    // The editor with one project open: draws the project's ProjectSession, and asks it what to do. Everything that
    // belongs to the project lives and dies with this.
    class ProjectSessionMode final : public AppMode
    {
    public:
        ProjectSessionMode(EditorServices& services, Project project);
        ~ProjectSessionMode() override;

        void DrawUI() override;
        void Record(FrameRecorder& frame) override;
        void Update(float deltaTime) override;
        void RequestClose(std::function<void()> proceed) override;
        bool TakeEvent(Event& event) override;

        [[nodiscard]] EditorContext& GetContext() { return m_context; }
        [[nodiscard]] SceneView& GetSceneView() { return m_sceneView; }
        [[nodiscard]] ProjectSession& GetSession() { return m_session; }
        [[nodiscard]] const GpuAssets& GetGpuAssets() const { return m_gpuAssets; }
        [[nodiscard]] ui::Workspace& GetWorkspace() { return m_workspace; }
    private:
        // --- Setup called from constructor ---
        void SetupRenderer();
        void SetupUI();
        void SetupCommands();
        void FocusOn(ConstEntity entity);

        void UpdateFrameStats();

        // Brings the Scene view back after Stop, where Play took it out of sight
        void ReturnFromGame();

        // Puts the panels as they were left, and keeps how they are now for the next run
        void Restore();
        void Remember();
        // Of the scene in m_stateScene: from the panels into the project's state, and back
        void KeepSceneState();
        void ShowSceneState();
        // The Scene view's last picture, which the project manager shows
        void SavePreview();
        [[nodiscard]] std::filesystem::path StateFile() const;

        // Play, Pause, Step and Stop, and how long the game has run beside them
        void DrawPlayToolbar();
        void DrawPlayTime();

        // Of a file of the project, by its path in it
        void OpenCodeAt(const std::string& path, int line);

        // What the line at the bottom of the window says
        [[nodiscard]] ui::StatusLine Status();
        // The window's title has the project and the scene, with a * while it has unsaved changes
        void UpdateTitle();
        void DrawUnsavedChangesDialog();
        void DrawRecoveryDialog();
        void DrawReloadDialog();

        // Whether any ran
        void RunDeferred();

        // Saves everything, and says so if it worked
        bool SaveAll();

        // A field, the gizmo, the picker or anything else in the middle of being changed, which is one step once it is done
        [[nodiscard]] bool IsEditing() const;

        // --- Utils ---
        [[nodiscard]] GpuResourceManager& GpuResources() { return *m_services.Graphics.GPUResources; }
    private:
        // Declared so that whatever uses something is destroyed before it
        EditorServices& m_services;
        ProjectSession m_session;
        GpuAssets m_gpuAssets;
        std::unique_ptr<AssetThumbnails> m_assetThumbnails;

        EditorCamera m_camera;

        // What the Scene view is seen from, the editor camera or a scene camera. Part of the editor, never saved.
        SceneView m_sceneView;

        TypePlugins m_plugins;
        EditorContext m_context;
        std::unique_ptr<SceneRenderer> m_sceneRenderer;
        std::unique_ptr<GizmoRenderer> m_gizmoRenderer; // over the Scene view's picture only

        // The pictures of the Scene view and the Game panel
        ViewTarget m_sceneTarget;
        ViewTarget m_gameTarget;

        FrameStats m_frameStats;

        ui::Workspace m_workspace;
        std::string m_title; // as the window has it
        SceneViewportPanel* m_sceneViewport = nullptr;
        GamePanel* m_gamePanel = nullptr;
        AssetBrowserPanel* m_assetBrowser = nullptr;
        HierarchyPanel* m_hierarchy = nullptr;
        ConsolePanel* m_console = nullptr;
        PreferencesPanel* m_preferences = nullptr;
        ProjectSettingsPanel* m_projectSettings = nullptr;

        // Clicking a message shows the Console
        Notifications m_notifications;
        std::unique_ptr<SceneCameraController> m_cameraController;

        float m_sinceShaderCheck = 0.0f;

        // Play was pressed with the Scene view in front, so Stop goes back to it, unless another tab is picked in between
        bool m_returnToScene = false;
        bool m_gameCameUp = false; // as it takes a frame or two after Play

        ProjectState m_state; // as it was last read or written
        SceneID m_stateScene; // whose part of it the panels show
        float m_sinceRemembered = 0.0f;
        bool m_sceneDrawn = false;
    };
}
