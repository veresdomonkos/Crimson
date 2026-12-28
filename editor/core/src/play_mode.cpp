#include "crimson/editor/play_mode.hpp"

#include <utility>

#include <crimson/core/log.hpp>
#include <crimson/physics/physics.hpp>
#include <crimson/runtime/device_input.hpp>
#include <crimson/runtime/scope.hpp>
#include <crimson/runtime/time.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/project/project.hpp>

namespace crimson::editor
{
    // Physics puts back what others write to a body's Transform, and what is dragged or typed in the editor has to stay
    static void TeleportToTransform(Physics& physics, Entity entity)
    {
        TransformComponent world;
        world.SetFromMatrix(entity.Get<WorldTransformComponent>().Matrix);
        physics.Teleport(entity, world.Position, world.Rotation);
    }

    void PlayMode::Start(std::span<const StartScene> scenes, const ProjectSettings& settings)
    {
        // Not the starter's, which would look like the project's
        const InputActions actions = settings.Input.value_or(InputActions{});
        const PhysicsSettings physics = settings.Physics.value_or(PhysicsSettings{});

        if (!settings.Input)
            LOG_ERROR("[Play] The game runs without input actions, as those in {} can't be read: {}", Project::kFileName, settings.Input.error().Error);
        if (!settings.Physics)
            LOG_ERROR("[Play] The game runs with normal gravity and without collision layers, as those in {} can't be read: {}", Project::kFileName,
                      settings.Physics.error().Error);

        OpenGameScene(m_scene.Content, scenes, m_assets);
        m_scene.TopId = scenes.back().Root.Get<IdComponent>().Id;

        m_game.emplace(m_scene.Content);
        m_game->Top().Add(m_assets);
        AddInput(*m_game, m_input, m_window, actions);
        AddPhysics(*m_game, physics, m_assets);
        m_game->Start();

        m_scene.Editor.SetAfterWrite([&running = *m_game->Find<Physics>()](Entity entity, const TypeInfo& component)
        {
            if (&component == &TypeOf<TransformComponent>() && entity.Has<RigidBodyComponent>())
                TeleportToTransform(running, entity);
        });
    }

    void PlayMode::Stop()
    {
        m_scene.Editor.SetAfterWrite({});

        // A game's scene can't be cleared
        m_game.reset();
        m_scene.Content.Clear();
        m_paused = false;
        m_step = false;
    }

    void PlayMode::Update(float deltaTime, const WindowInput& input)
    {
        if (!m_game)
            return;

        m_input = input;

        if (!m_paused)
            m_game->RunFrame(deltaTime);
        else if (std::exchange(m_step, false))
            m_game->RunFrame(GameTiming{}.Step);
    }

    double PlayMode::Seconds() const
    {
        return m_game ? m_game->Find<Time>()->Elapsed : 0.0;
    }
}
