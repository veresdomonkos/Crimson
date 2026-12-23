#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <unordered_map>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <crimson/runtime/game.hpp>
#include <crimson/runtime/scene_part.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>

using namespace crimson;
using Catch::Approx;

// A physics engine that keeps a world of its own in step with the scene, made only with what any system can use
namespace
{
    struct BodyComponent
    {
        float Fall = 1.0f; // units a second
    };

    void Describe(ComponentBuilder<BodyComponent>& body) { body.Named("body", "Body").Field("fall", &BodyComponent::Fall); }

    struct FakePhysics
    {
        struct Body
        {
            float Fall;
            glm::mat4 World;
            glm::mat4 Written; // what the scene had after it was last written there, to tell when someone else moved it
        };

        std::unordered_map<entt::entity, Body> Bodies;
        int Steps = 0;
        int Teleports = 0;

        FakePhysics() = default;
        FakePhysics(const FakePhysics&) = delete;
    };

    void Describe(TypeBuilder<FakePhysics>& physics) { physics.Named("Physics"); }

    void SyncBodies(const Changes<BodyComponent>& bodies, const Changes<WorldTransformComponent>& worlds, FakePhysics& physics)
    {
        for (const entt::entity gone : bodies.Removed())
            physics.Bodies.erase(gone);

        for (const ConstEntity body : bodies.Added())
        {
            const glm::mat4& world = body.Get<WorldTransformComponent>().Matrix;
            physics.Bodies.emplace(body.GetRaw(), FakePhysics::Body{ body.Get<BodyComponent>().Fall, world, world });
        }

        for (const ConstEntity body : bodies.Changed())
            physics.Bodies.at(body.GetRaw()).Fall = body.Get<BodyComponent>().Fall;

        for (const ConstEntity moved : worlds.Changed())
        {
            const auto body = physics.Bodies.find(moved.GetRaw());
            const glm::mat4& world = moved.Get<WorldTransformComponent>().Matrix;

            if (body != physics.Bodies.end() && body->second.Written != world)
            {
                body->second.World = body->second.Written = world;
                ++physics.Teleports;
            }
        }
    }

    void StepPhysics(FakePhysics& physics, const Time& time)
    {
        ++physics.Steps;
        for (auto& [entity, body] : physics.Bodies)
            body.World[3].y -= body.Fall * time.Delta;
    }

    void WriteBodies(ScenePart& scene, FakePhysics& physics)
    {
        for (const auto [entity, body] : scene.Each<BodyComponent>())
        {
            // One that was made in this step gets its body in the next
            const auto made = physics.Bodies.find(entity.GetRaw());
            if (made == physics.Bodies.end())
                continue;

            const TransformComponent local = scene.ToLocal(entity, made->second.World);
            entity.Patch<TransformComponent>([&](TransformComponent& transform) { transform = local; });
        }

        // Rounding makes this a little different from what was written
        for (const auto [entity, body, world] : scene.Each<BodyComponent, WorldTransformComponent>())
        {
            if (const auto made = physics.Bodies.find(entity.GetRaw()); made != physics.Bodies.end())
                made->second.Written = world.Matrix;
        }
    }

    const System kSyncBodies{ "SyncBodies", Stage::PreFixed, SyncBodies };
    const System kStepPhysics{ "StepPhysics", Stage::Fixed, StepPhysics };
    const System kWriteBodies{ "WriteBodies", Stage::PostFixed, WriteBodies };

    // Makes a body in every step, after the bodies of that step were made
    void Fire(ScenePart& scene) { scene.CreateEntity("Shot", scene.Top()).Emplace<BodyComponent>(); }

    const System kFire{ "Fire", Stage::Fixed, Fire };

    struct Fixture
    {
        Scene World;
        Game Running{ World, { .Step = 0.0625 } };
        FakePhysics& Physics = Running.Engine().AddService<FakePhysics>();

        Fixture()
        {
            for (const System* system : { &kSyncBodies, &kStepPhysics, &kWriteBodies })
                REQUIRE(Running.Engine().AddSystem(*system));
        }

        // A scene with ten bodies under a turned and scaled entity
        Entity Load(std::string name)
        {
            const Entity top = World.CreateEntity(std::move(name));
            top.Patch<TransformComponent>([](TransformComponent& transform)
            {
                transform.Position = { 3.0f, 1.0f, 7.0f };
                transform.Rotation = glm::angleAxis(0.7f, glm::normalize(glm::vec3(1.0f, 2.0f, 3.0f)));
                transform.Scale = glm::vec3(1.7f);
            });

            for (int i = 0; i < 10; ++i)
                World.CreateEntity("Body", top).Emplace<BodyComponent>();
            return top;
        }

        Entity BodyIn(Entity top) { return World.GetEntity(top.Get<RelationshipComponent>().Children.at(0)); }

        static glm::vec3 PositionOf(ConstEntity entity) { return glm::vec3(entity.Get<WorldTransformComponent>().Matrix[3]); }
    };
}

TEST_CASE_METHOD(Fixture, "Bodies are made, step at a fixed rate and are written back", "[runtime]")
{
    const Entity body = BodyIn(Load("Level"));
    const glm::vec3 start = PositionOf(body);

    for (int i = 0; i < 32; ++i)
        Running.RunFrame(0.03125);

    CHECK(Physics.Bodies.size() == 10);
    CHECK(Physics.Steps == 16);
    CHECK(Physics.Teleports == 0);

    const glm::vec3 position = PositionOf(body);
    CHECK(position.x == Approx(start.x).margin(0.001));
    CHECK(position.y == Approx(start.y - 1.0f).margin(0.001));
    CHECK(position.z == Approx(start.z).margin(0.001));

    body.Patch<BodyComponent>([](BodyComponent& value) { value.Fall = 16.0f; });
    Running.RunFrame(0.0625);
    CHECK(PositionOf(body).y == Approx(start.y - 2.0f).margin(0.001));
}

TEST_CASE_METHOD(Fixture, "A body that is made in a step is in the physics from the next one on", "[runtime]")
{
    const Entity gun = World.CreateEntity("Gun");
    Running.AddScope(gun).AddSystem(kFire);

    Running.RunFrame(0.0625);
    const Entity shot = BodyIn(gun);
    CHECK(Physics.Bodies.empty());
    CHECK(PositionOf(shot).y == 0.0f);

    Running.RunFrame(0.0625);
    CHECK(Physics.Bodies.size() == 1);
    CHECK(PositionOf(shot).y == Approx(-0.0625f).margin(0.001));
}

TEST_CASE_METHOD(Fixture, "A body that something else moved goes on from there", "[runtime]")
{
    const Entity level = Load("Level");
    const Entity body = BodyIn(level);
    Running.RunFrame(0.0625);

    body.Patch<TransformComponent>([](TransformComponent& transform) { transform.Position.x += 1.0f; });
    const float moved = PositionOf(body).x;
    Running.RunFrame(0.0625);
    Running.RunFrame(0.0625);
    CHECK(Physics.Teleports == 1);
    CHECK(PositionOf(body).x == Approx(moved).margin(0.001));

    // All ten are under it
    level.Patch<TransformComponent>([](TransformComponent& transform) { transform.Position.x += 5.0f; });
    Running.RunFrame(0.0625);
    Running.RunFrame(0.0625);
    CHECK(Physics.Teleports == 11);
    CHECK(PositionOf(body).x == Approx(moved + 5.0f).margin(0.001));
}

TEST_CASE_METHOD(Fixture, "The bodies of an unloaded scene are removed, and the others go on", "[runtime]")
{
    const Entity stays = Load("Stays");
    const Entity goes = Load("Goes");
    Running.AddScope(goes);
    Running.RunFrame(0.0625);
    CHECK(Physics.Bodies.size() == 20);

    const entt::entity gone = BodyIn(goes).GetRaw();
    const float height = PositionOf(BodyIn(stays)).y;

    // The new scene's entities are in the slots of the old one
    World.DestroyEntity(goes);
    const Entity next = Load("Next");
    Running.RunFrame(0.0625);

    CHECK(Physics.Bodies.size() == 20);
    CHECK_FALSE(Physics.Bodies.contains(gone));
    CHECK(Physics.Bodies.contains(BodyIn(next).GetRaw()));
    CHECK(PositionOf(BodyIn(stays)).y == Approx(height - 0.0625f).margin(0.001));
}
