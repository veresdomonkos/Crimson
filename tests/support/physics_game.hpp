#pragma once
#include <format>
#include <functional>
#include <optional>
#include <string>

#include <catch2/catch_message.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/physics/physics.hpp>
#include <crimson/runtime/game.hpp>
#include <crimson/runtime/scene_part.hpp>
#include <crimson/runtime/system.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/types/type_builder.hpp>

#include "support/temp_folder.hpp"

namespace crimson::tests
{
    // What the test does in each stage, as the systems of a game do
    struct GameCode
    {
        using Code = std::function<void(ScenePart& scene, Physics& physics)>;

        Code PreUpdate;
        Code Fixed;
        Code Update;
        Code PostUpdate;
    };

    inline void Describe(TypeBuilder<GameCode>& code) { code.Named("Game Code"); }

    template <GameCode::Code GameCode::* When>
    void RunCode(ScenePart& scene, Physics& physics, const GameCode& code)
    {
        if (code.*When)
            (code.*When)(scene, physics);
    }

    inline const System kPreUpdateCode{ "PreUpdateCode", Stage::PreUpdate, RunCode<&GameCode::PreUpdate> };
    inline const System kFixedCode{ "FixedCode", Stage::Fixed, RunCode<&GameCode::Fixed> };
    inline const System kUpdateCode{ "UpdateCode", Stage::Update, RunCode<&GameCode::Update> };
    inline const System kPostUpdateCode{ "PostUpdateCode", Stage::PostUpdate, RunCode<&GameCode::PostUpdate> };

    // A game with physics, whose entities are made before or while it runs
    struct PhysicsGame
    {
        static constexpr double kStep = 1.0 / 64.0; // a number without rounding, so a frame of one step is one

        TempFolder Temp;
        ProjectRuntime Runtime{ GetEngineResources(), Temp.Path() };
        PhysicsSettings Settings = physics_settings::Starter();
        Scene World;
        std::optional<Game> Running;

        AssetManager& Assets() { return Runtime.Assets(); }

        // The first time it is needed, for the settings to be changed before
        Game& Playing()
        {
            if (!Running)
            {
                Running.emplace(World, GameTiming{ .Step = kStep });
                AddPhysics(Running->Engine(), Settings, Assets());
                Running->Engine().AddService<GameCode>();

                for (const System* system : { &kPreUpdateCode, &kFixedCode, &kUpdateCode, &kPostUpdateCode })
                    Running->Engine().AddSystem(*system);
            }

            return *Running;
        }

        GameCode& Code() { return *Playing().Engine().FindService<GameCode>(); }
        crimson::Physics& Physics() { return *Playing().Engine().FindService<crimson::Physics>(); }

        // Frames of exactly one step
        void Steps(int count)
        {
            for (int step = 0; step < count; ++step)
                Playing().RunFrame(kStep);
        }

        Entity Create(std::string name, const glm::vec3& position, Entity parent = {})
        {
            const Entity entity = parent ? World.CreateEntity(std::move(name), parent) : World.CreateEntity(std::move(name));
            Move(entity, position);
            return entity;
        }

        // A box around the entity, which stands still
        Entity Box(std::string name, const glm::vec3& position, const glm::vec3& size = glm::vec3(1.0f), Entity parent = {})
        {
            const Entity entity = Create(std::move(name), position, parent);
            entity.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Size = size } });
            return entity;
        }

        Entity Crate(std::string name, const glm::vec3& position, const RigidBodyComponent& body = {}, Entity parent = {})
        {
            const Entity entity = Box(std::move(name), position, glm::vec3(1.0f), parent);
            entity.Emplace<RigidBodyComponent>(body);
            return entity;
        }

        // Whose top is at a height of 0
        Entity Floor() { return Box("Floor", { 0.0f, -0.5f, 0.0f }, { 100.0f, 1.0f, 100.0f }); }

        static void Move(Entity entity, const glm::vec3& position)
        {
            entity.Patch<TransformComponent>([&](TransformComponent& transform) { transform.Position = position; });
        }

        static void SetScale(Entity entity, const glm::vec3& scale)
        {
            entity.Patch<TransformComponent>([&](TransformComponent& transform) { transform.Scale = scale; });
        }

        static void Turn(Entity entity, const glm::quat& rotation)
        {
            entity.Patch<TransformComponent>([&](TransformComponent& transform) { transform.Rotation = rotation; });
        }

        // Says what it is if not, as Catch can't print a vector
        static bool IsExactly(const glm::vec3& value, const glm::vec3& expected)
        {
            if (value == expected)
                return true;

            UNSCOPED_INFO(std::format("It is ({}, {}, {}) and not ({}, {}, {})", value.x, value.y, value.z, expected.x, expected.y, expected.z));
            return false;
        }

        static glm::vec3 PositionOf(ConstEntity entity) { return glm::vec3(entity.Get<WorldTransformComponent>().Matrix[3]); }
    };
}
