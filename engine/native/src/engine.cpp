#include "crimson/native/engine.hpp"

#include "crimson/physics/jolt_physics.hpp"
#include "crimson/physics/physics_types.hpp"
#include "crimson/runtime/device_input.hpp"
#include "crimson/runtime/scope.hpp"
#include "crimson/scene/scene_types.hpp"

namespace crimson
{
    void RegisterEngineTypes(TypeRegistry& types)
    {
        RegisterSceneTypes(types);
        RegisterPhysicsTypes(types);
    }

    std::unique_ptr<Game> MakeGame(Scene& scene, const GameSetup& setup)
    {
        auto game = std::make_unique<Game>(scene);
        ScopeContents scope = game->TopScope();

        scope.Add(setup.Assets);
        game->Drive(scope.AddAs<Input, DeviceInput>(setup.Actions, setup.Window, setup.Input));
        game->Drive(scope.AddAs<Physics, JoltPhysics>(setup.Physics, setup.Assets));

        return game;
    }
}
