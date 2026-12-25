#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <crimson/physics/physics.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/derived_components.hpp>

#include "support/physics_game.hpp"

using namespace crimson;
using Catch::Approx;
using crimson::tests::GameCode;
using crimson::tests::PhysicsGame;

static constexpr float kSame = 0.001f;
static constexpr glm::vec3 kToTwin(0.0f, 50.0f, 0.0f);

static bool IsSame(const glm::mat3& a, const glm::mat3& b)
{
    return glm::distance(a[0], b[0]) <= kSame && glm::distance(a[1], b[1]) <= kSame && glm::distance(a[2], b[2]) <= kSame;
}

// Where the entity's axes point in the world, without its scale
static glm::mat3 AxesOf(ConstEntity entity)
{
    const glm::mat3 world(entity.Get<WorldTransformComponent>().Matrix);
    return { glm::normalize(world[0]), glm::normalize(world[1]), glm::normalize(world[2]) };
}

TEST_CASE_METHOD(PhysicsGame, "A camera under a moving body moves evenly at any frame rate, and Fixed has the exact pose", "[physics]")
{
    Settings.Gravity = {};
    const Entity body = Crate("Body", {});
    const Entity camera = Create("Camera", { 0.0f, 1.0f, 0.0f }, body);
    camera.Emplace<CameraComponent>();
    Physics().SetVelocity(body, { 0.0f, 0.0f, 4.0f });

    std::vector<float> steps;
    std::vector<float> frames;
    Code().Fixed = [&](ScenePart&, crimson::Physics&) { steps.push_back(PositionOf(camera).z); };
    Code().Update = [&](ScenePart&, crimson::Physics&) { frames.push_back(PositionOf(camera).z); };

    const double frame = GENERATE(1.0 / 144.0, 1.0 / 50.0);
    for (int count = 0; count < 100; ++count)
        Playing().RunFrame(frame);

    // Jolt slows a body down a little (its linear damping), so what is compared are neighbours. The first steps start it.
    REQUIRE(frames.size() == 100);
    for (std::size_t index = 11; index < frames.size(); ++index)
    {
        const float speed = (frames[index] - frames[index - 1]) / static_cast<float>(frame);
        const float before = (frames[index - 1] - frames[index - 2]) / static_cast<float>(frame);
        CHECK(speed == Approx(before).epsilon(0.002));
    }

    REQUIRE(steps.size() > 20);
    for (std::size_t index = 11; index < steps.size(); ++index)
    {
        const float speed = (steps[index] - steps[index - 1]) / static_cast<float>(kStep);
        const float before = (steps[index - 1] - steps[index - 2]) / static_cast<float>(kStep);
        CHECK(speed == Approx(before).epsilon(0.002));
    }
}

TEST_CASE_METHOD(PhysicsGame, "Where a body is teleported in a frame without a step stays until the next one", "[physics]")
{
    Settings.Gravity = {};
    const Entity crate = Crate("Crate", {}, GENERATE(RigidBodyComponent{}, RigidBodyComponent{ .Kinematic = true }));

    if (crate.Get<RigidBodyComponent>().Kinematic)
        Code().Fixed = [&](ScenePart&, crimson::Physics&) { Move(crate, crate.Get<TransformComponent>().Position + glm::vec3(0.0f, 0.0f, 0.1f)); };
    else
        Physics().SetVelocity(crate, { 0.0f, 0.0f, 6.4f });

    Steps(4);
    Playing().RunFrame(kStep / 4.0);

    Physics().Teleport(crate, { 7.0f, 0.0f, 0.0f });
    Playing().RunFrame(kStep / 4.0);
    CHECK(IsExactly(PositionOf(crate), glm::vec3(7.0f, 0.0f, 0.0f)));
    Playing().RunFrame(kStep / 4.0);
    CHECK(IsExactly(PositionOf(crate), glm::vec3(7.0f, 0.0f, 0.0f)));

    // From where it was teleported, and drawn at the start of the step now
    Playing().RunFrame(kStep / 4.0);
    CHECK(IsExactly(PositionOf(crate), glm::vec3(7.0f, 0.0f, 0.0f)));
    Playing().RunFrame(kStep / 2.0);
    CHECK(PositionOf(crate).x == 7.0f);
    CHECK(PositionOf(crate).z == Approx(0.05f).margin(0.002f));
}

// The twin moves the same, and nobody turns or teleports it
TEST_CASE_METHOD(PhysicsGame, "A dynamic body that is only turned, or only moved, in every frame keeps the rest of its movement", "[physics]")
{
    const double frame = GENERATE(1.0 / 60.0, 1.0 / 144.0);
    const auto stage = GENERATE(&GameCode::PreUpdate, &GameCode::Fixed, &GameCode::Update);
    const bool isTurned = GENERATE(true, false);
    const float parentHeight = GENERATE(1.0f, 2.0f);
    const float parentSpeed = GENERATE(0.0f, 0.01f);
    CAPTURE(frame, stage == &GameCode::PreUpdate, stage == &GameCode::Fixed, isTurned, parentHeight, parentSpeed);

    Settings.Gravity = {};
    const Entity parent = Create("Parent", {});
    SetScale(parent, { 1.0f, parentHeight, 1.0f });
    const Entity body = Crate("Body", {}, {}, parent);
    const Entity twin = Crate("Twin", kToTwin);
    for (const Entity entity : { body, twin })
    {
        if (isTurned)
            Physics().SetVelocity(entity, { 0.0f, 0.0f, 8.0f });
        else
            Physics().SetAngularVelocity(entity, { 0.0f, 3.0f, 0.0f });
    }

    // From the first step on a parent doesn't take it along
    Steps(1);

    float written = 0.0f;
    glm::quat rotation = glm::identity<glm::quat>();
    glm::vec3 position(0.0f);
    Code().*stage = [&](ScenePart&, crimson::Physics& physics)
    {
        written += 0.02f;
        Move(parent, { parentSpeed * written, 0.0f, 0.0f });
        Turn(parent, glm::angleAxis(100.0f * parentSpeed * written, glm::vec3(0.0f, 1.0f, 0.0f)));

        rotation = glm::angleAxis(written, glm::normalize(glm::vec3(1.0f, 2.0f, 3.0f)));
        position = { written, 0.0f, 0.0f };

        // Both are meant under the parent
        const glm::mat4& parentWorld = parent.Get<WorldTransformComponent>().Matrix;
        if (isTurned)
        {
            // As the editor does with what is typed
            Turn(body, rotation);
            TransformComponent world;
            world.SetFromMatrix(body.Get<WorldTransformComponent>().Matrix);
            physics.SetRotation(body, world.Rotation);
        }
        else
        {
            physics.Teleport(body, glm::vec3(parentWorld * glm::vec4(position, 1.0f)));
        }
    };

    for (double time = 0.0; time < 1.0; time += frame)
    {
        Playing().RunFrame(frame);
        CAPTURE(time);

        const glm::mat4& parentWorld = parent.Get<WorldTransformComponent>().Matrix;
        if (isTurned)
        {
            REQUIRE(glm::distance(PositionOf(body) + kToTwin, PositionOf(twin)) <= kSame);
            REQUIRE(IsSame(glm::mat3(body.Get<WorldTransformComponent>().Matrix), glm::mat3(parentWorld) * glm::mat3_cast(rotation)));
        }
        else
        {
            REQUIRE(IsSame(AxesOf(body), AxesOf(twin)));
            REQUIRE(glm::distance(PositionOf(body), glm::vec3(parentWorld * glm::vec4(position, 1.0f))) <= kSame);
        }
    }
}

TEST_CASE_METHOD(PhysicsGame, "A kinematic body that is only turned in every frame is still drawn between the steps where it moves", "[physics]")
{
    const double frame = GENERATE(1.0 / 60.0, 1.0 / 144.0);
    const auto stage = GENERATE(&GameCode::PreUpdate, &GameCode::Update);
    CAPTURE(frame, stage == &GameCode::PreUpdate);

    const Entity body = Crate("Body", {}, { .Kinematic = true });
    const Entity twin = Crate("Twin", kToTwin, { .Kinematic = true });
    const glm::vec3 axis = glm::normalize(glm::vec3(1.0f, 2.0f, 3.0f));

    Code().Fixed = [&](ScenePart&, crimson::Physics&)
    {
        for (const Entity entity : { body, twin })
            Move(entity, entity.Get<TransformComponent>().Position + glm::vec3(0.0f, 0.0f, 0.125f));
    };

    float written = 0.0f;
    Code().*stage = [&](ScenePart&, crimson::Physics& physics)
    {
        written += 0.02f;
        physics.SetRotation(body, glm::angleAxis(written, axis));
    };

    for (double time = 0.0; time < 1.0; time += frame)
    {
        Playing().RunFrame(frame);
        CAPTURE(time);

        REQUIRE(glm::distance(PositionOf(body) + kToTwin, PositionOf(twin)) <= kSame);
        REQUIRE(IsSame(AxesOf(body), glm::mat3_cast(glm::angleAxis(written, axis))));
    }
}
