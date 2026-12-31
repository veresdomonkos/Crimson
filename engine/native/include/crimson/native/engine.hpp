#pragma once
#include <memory>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/core/window.hpp"
#include "crimson/core/window_input.hpp"
#include "crimson/runtime/game.hpp"
#include "crimson/scene/project/input_actions.hpp"
#include "crimson/scene/project/physics_settings.hpp"
#include "crimson/scene/scene.hpp"

namespace crimson
{
    class TypeRegistry;

    // Lists every type that the engine has, for a project to have them (ProjectRuntime)
    void RegisterEngineTypes(TypeRegistry& types);

    // What the engine's part of a game is made from. What is a reference has to outlive the game.
    struct GameSetup
    {
        AssetManager& Assets;
        const WindowInput& Input;
        const crimson::Window& Window; // the one it is played in
        InputActions Actions;          // with the player's own bindings already (input_actions::Apply)
        PhysicsSettings Physics;
    };

    // A game whose top scope has the AssetManager, the Input and the Physics besides the Time. It isn't started, so that more can be
    // added. The scene has to outlive it.
    [[nodiscard]] std::unique_ptr<Game> MakeGame(Scene& scene, const GameSetup& setup);
}
