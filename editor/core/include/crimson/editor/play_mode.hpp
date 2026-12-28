#pragma once
#include <optional>
#include <span>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/core/window_input.hpp>
#include <crimson/core/window.hpp>
#include <crimson/runtime/game.hpp>
#include <crimson/runtime/game_scene.hpp>
#include <crimson/scene/project/project_settings.hpp>

#include "crimson/editor/editor_scene.hpp"
#include "crimson/editor/selection.hpp"

namespace crimson::editor
{
    // A running game, from Play to Stop: its scene and what drives it
    class PlayMode
    {
    public:
        // The window is the one the game is played in
        PlayMode(AssetManager& assets, Selection& selection, const Window& window)
            : m_assets(assets), m_window(window), m_scene(nullptr, assets, selection) {}

        // Copies the scenes (OpenGameScene) and runs them, from the start, with the input actions and the physics of the project until Stop.
        // What of them can't be read is an error, and the game goes without it.
        void Start(std::span<const StartScene> scenes, const ProjectSettings& settings);
        void Stop();

        // Runs the frame, or the one step that was asked for while paused. Nothing without a game.
        void Update(float deltaTime, const WindowInput& input);

        void SetPaused(bool paused) { m_paused = paused; }
        void Step() { m_step = m_paused; }

        [[nodiscard]] bool IsPlaying() const { return m_game.has_value(); }
        [[nodiscard]] bool IsPaused() const { return m_paused; }
        [[nodiscard]] double Seconds() const; // the engine scope's Time.Elapsed

        [[nodiscard]] EditorScene& GetScene() { return m_scene; }
        [[nodiscard]] Game* GetGame() { return m_game ? &*m_game : nullptr; }
    private:
        AssetManager& m_assets;
        const Window& m_window;

        // Always there, and empty while nothing runs, so an entity of it that a panel still has is only invalid
        EditorScene m_scene;
        WindowInput m_input;

        std::optional<Game> m_game; // after the scene and the input it uses
        bool m_paused = false;
        bool m_step = false;
    };
}
