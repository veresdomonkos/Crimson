#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <optional>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <crimson/assets/physics_material.hpp>
#include <crimson/physics/physics.hpp>
#include <crimson/runtime/system.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/entity.hpp>

#include "support/physics_game.hpp"

using namespace crimson;
using Catch::Approx;
using crimson::tests::PhysicsGame;

namespace
{
    constexpr glm::vec3 kForward(0.0f, 0.0f, -1.0f);
    const glm::quat kUnturned = glm::identity<glm::quat>();

    // What a system sees in the middle of the camera's view
    struct Looking
    {
        ConstEntity Player;
        ConstEntity At;
    };

    void Describe(TypeBuilder<Looking>& looking) { looking.Named("Looking"); }

    void LookAt(const ScenePart& scene, const Physics& physics, Looking& looking)
    {
        for (const auto [camera, lens, world] : scene.Each<CameraComponent, WorldTransformComponent>())
        {
            const glm::vec3 eye(world.Matrix[3]);
            const glm::vec3 forward(-world.Matrix[2]);

            const std::optional<PhysicsHit> hit = physics.Raycast(eye, forward, 100.0f, { .Ignore = { looking.Player } });
            looking.At = hit ? hit->Body : ConstEntity{};
        }
    }

    const System kLookAt{ "LookAt", Stage::Update, LookAt };
}

TEST_CASE_METHOD(PhysicsGame, "A system finds the entity in the middle of the camera's view", "[physics]")
{
    const Entity player = Crate("Player", {}, { .Kinematic = true });
    Create("Camera", {}, player).Emplace<CameraComponent>();
    const Entity box = Box("Box", { 0.0f, 0.0f, -5.0f });
    Box("Behind", { 0.0f, 0.0f, -8.0f });

    Looking& looking = Playing().Engine().AddService<Looking>();
    looking.Player = player;
    Playing().Engine().AddSystem(kLookAt);

    Steps(2);
    CHECK(looking.At == box);
    CHECK(static_cast<bool>(looking.At));
}

TEST_CASE_METHOD(PhysicsGame, "A ray hits the closest collider, and says where and what it is", "[physics]")
{
    const PhysicsMaterialID rubber = Assets().Create<PhysicsMaterial>("rubber.physmat", {});
    const Entity body = Create("Body", { 0.0f, 0.0f, -5.0f });
    body.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    const Entity near = Box("Near", { 0.0f, 0.0f, 1.0f }, glm::vec3(1.0f), body);
    near.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Material = rubber; });
    Box("Far", { 0.0f, 0.0f, -2.0f }, glm::vec3(1.0f), body);

    CHECK_FALSE(Physics().Raycast({}, kForward, 100.0f)); // before the first step
    Steps(1);

    const std::optional<PhysicsHit> hit = Physics().Raycast({}, kForward * 3.0f, 100.0f);
    REQUIRE(hit);
    CHECK(hit->Body == body);
    CHECK(hit->Collider == near);
    CHECK(hit->Material == rubber);
    CHECK(hit->Distance == Approx(3.5f));
    CHECK(hit->Point.z == Approx(-3.5f));
    CHECK(hit->Normal.z == Approx(1.0f));

    CHECK_FALSE(Physics().Raycast({}, kForward, 3.0f));
    CHECK_FALSE(Physics().Raycast({}, -kForward, 100.0f));
    CHECK_FALSE(Physics().Raycast({}, kForward, 100.0f, { .Ignore = { body } }));
    CHECK_FALSE(Physics().Raycast({}, glm::vec3(0.0f), 100.0f));

    const std::optional<PhysicsHit> inside = Physics().Raycast({ 0.0f, 0.0f, -4.0f }, kForward, 100.0f);
    REQUIRE(inside);
    CHECK(inside->Distance == 0.0f);
    CHECK(inside->Normal.z == Approx(1.0f));
}

TEST_CASE_METHOD(PhysicsGame, "A query finds the layers it is asked for, and not what is destroyed or off", "[physics]")
{
    const CollisionLayerID ghosts = CollisionLayerID::Generate();
    Settings.Layers.push_back({ .Id = ghosts, .Name = "Ghosts" });

    const Entity ghost = Box("Ghost", { 0.0f, 0.0f, -3.0f });
    ghost.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Layer = ghosts; });
    const Entity wall = Box("Wall", { 0.0f, 0.0f, -6.0f });
    Steps(1);

    const auto first = [&](const QueryFilter& filter = {})
    {
        const std::optional<PhysicsHit> hit = Physics().Raycast({}, kForward, 100.0f, filter);
        return hit ? hit->Collider : ConstEntity{};
    };

    CHECK(first() == ghost);
    CHECK(first({ .Layers = { default_layers::kDefault } }) == wall);
    CHECK(first({ .Layers = { default_layers::kDefault, ghosts } }) == ghost);

    // Before the next step, where physics still has it, it doesn't hide what is behind
    SECTION("Off") { ghost.Emplace<InactiveComponent>(); }
    SECTION("Destroyed") { World.DestroyEntity(ghost); }

    CHECK(first() == wall);
}

TEST_CASE_METHOD(PhysicsGame, "A sphere cast and a box cast are stopped by what is beside a ray", "[physics]")
{
    const Entity post = Box("Post", { 1.0f, 0.0f, -5.0f }); // whose side is at 0.5
    Steps(1);

    CHECK_FALSE(Physics().Raycast({}, kForward, 100.0f));
    CHECK_FALSE(Physics().SphereCast({}, 0.4f, kForward, 100.0f));

    const std::optional<PhysicsHit> sphere = Physics().SphereCast({}, 1.0f, kForward, 100.0f);
    REQUIRE(sphere);
    CHECK(sphere->Collider == post);
    CHECK(sphere->Point.x == Approx(0.5f).margin(0.01f));
    CHECK(sphere->Point.z == Approx(-4.5f).margin(0.01f));
    CHECK(sphere->Distance == Approx(5.0f - 0.5f - std::sqrt(0.75f)).margin(0.01f));
    CHECK(sphere->Normal.z > 0.5f);

    const std::optional<PhysicsHit> box = Physics().BoxCast({}, glm::vec3(0.75f), kUnturned, kForward, 100.0f);
    REQUIRE(box);
    CHECK(box->Distance == Approx(3.75f).margin(0.01f));
    CHECK(box->Normal.z == Approx(1.0f).margin(0.01f));
}

TEST_CASE_METHOD(PhysicsGame, "An overlap finds each collider in the place once, also those of a mesh", "[physics]")
{
    const Entity table = Create("Table", {});
    table.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    const Entity left = Box("Left", { -1.0f, 0.0f, 0.0f }, glm::vec3(1.0f), table);
    const Entity right = Box("Right", { 1.0f, 0.0f, 0.0f }, glm::vec3(1.0f), table);
    const Entity floor = Create("Floor", { 0.0f, -1.0f, 0.0f });
    floor.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Type = ColliderShape::Mesh, .Mesh = Assets().Load<Mesh>("engine/meshes/SM_Plane.obj") } });
    Steps(1);

    const auto colliders = [](const std::vector<PhysicsOverlap>& found)
    {
        std::vector<entt::entity> list;
        for (const PhysicsOverlap& overlap : found)
            list.push_back(overlap.Collider.GetRaw());

        return list;
    };

    CHECK(colliders(Physics().OverlapSphere({}, 3.0f)) == std::vector{ left.GetRaw(), right.GetRaw(), floor.GetRaw() });
    CHECK(colliders(Physics().OverlapSphere({ -1.0f, 0.5f, 0.0f }, 0.25f)) == std::vector{ left.GetRaw() });
    CHECK(colliders(Physics().OverlapBox({ 1.0f, 0.5f, 0.0f }, glm::vec3(0.1f), kUnturned)) == std::vector{ right.GetRaw() });
    CHECK(Physics().OverlapSphere({ 0.0f, 10.0f, 0.0f }, 1.0f).empty());
    CHECK(Physics().OverlapSphere({}, 3.0f, { .Ignore = { table, floor } }).empty());
}

TEST_CASE_METHOD(PhysicsGame, "A query passes over a rigid body that has only triggers", "[physics]")
{
    const Entity zone = Create("Zone", { 0.0f, 0.0f, -3.0f });
    zone.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    const Entity part = Create("Part", {}, zone);
    part.Emplace<TriggerComponent>(TriggerComponent{ .Shape = { .Size = glm::vec3(2.0f) } });
    Steps(1);

    for (const bool withTriggers : { false, true })
    {
        const QueryFilter filter{ .Triggers = withTriggers };
        CHECK(Physics().OverlapSphere({ 0.0f, 0.0f, -3.0f }, 1.0f, filter).size() == (withTriggers ? 1 : 0));
        CHECK(Physics().SphereCast({}, 0.5f, kForward, 10.0f, filter).has_value() == withTriggers);
        CHECK(Physics().Raycast({}, kForward, 10.0f, filter).has_value() == withTriggers);
    }
}
