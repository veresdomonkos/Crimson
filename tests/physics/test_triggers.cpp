#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <optional>

#include <glm/glm.hpp>

#include <crimson/physics/physics.hpp>
#include <crimson/physics/physics_components.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>

#include "support/physics_game.hpp"
#include "support/touch_listener.hpp"

using namespace crimson;
using crimson::tests::PhysicsGame;
using crimson::tests::TouchListener;

namespace
{
    struct Fixture : PhysicsGame
    {
        Entity Zone(std::string name, const glm::vec3& position, const glm::vec3& size = glm::vec3(2.0f), Entity parent = {})
        {
            const Entity entity = Create(std::move(name), position, parent);
            entity.Emplace<TriggerComponent>(TriggerComponent{ .Shape = { .Size = size } });
            return entity;
        }
    };
}

TEST_CASE_METHOD(Fixture, "A trigger tells when a body enters and leaves it, and blocks nothing", "[physics]")
{
    const Entity zone = Zone("Zone", { 0.0f, 3.0f, 0.0f });
    const Entity crate = Crate("Crate", { 0.0f, 6.0f, 0.0f });
    const TouchListener& ofZone = zone.Emplace<TouchListener>();
    const TouchListener& ofCrate = crate.Emplace<TouchListener>();

    Steps(128);

    CHECK(PositionOf(crate).y < 0.0f);
    REQUIRE(ofZone.Heard == "Tt");

    const Trigger& entered = ofZone.Triggers.front();
    CHECK(entered.IsArea);
    CHECK(entered.Self.Body == zone);
    CHECK(entered.Self.Collider == zone);
    CHECK_FALSE(entered.Self.Material);
    CHECK(entered.Other.Body == crate);
    CHECK(entered.Other.Collider == crate);

    // What goes through it is told too
    REQUIRE(ofCrate.Heard == "Tt");
    CHECK_FALSE(ofCrate.Triggers.front().IsArea);
    CHECK(ofCrate.Triggers.front().Self.Body == crate);
    CHECK(ofCrate.Triggers.front().Other.Body == zone);
}

TEST_CASE_METHOD(Fixture, "A trigger that moves tells what comes into it and what it leaves, also what sleeps", "[physics]")
{
    Floor();
    Crate("Crate", { 0.0f, 0.5f, 0.0f });
    const bool isBody = GENERATE(false, true);
    const Entity zone = Zone("Zone", { 10.0f, 0.5f, 0.0f });
    if (isBody)
        zone.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    TouchListener& ofZone = zone.Emplace<TouchListener>();

    Steps(200);
    CHECK(ofZone.Heard.empty());

    Code().OnBeforePhysics = [&](crimson::Physics&) { Move(zone, { 0.0f, 0.5f, 0.0f }); };
    Steps(200);
    CHECK(ofZone.Heard == "T");

    Code().OnBeforePhysics = [&](crimson::Physics&) { Move(zone, { -10.0f, 0.5f, 0.0f }); };
    Steps(3);
    CHECK(ofZone.Heard == "Tt");
}

TEST_CASE_METHOD(Fixture, "A trigger made around what sleeps tells that it is in", "[physics]")
{
    Floor();
    Crate("Crate", { 0.0f, 0.5f, 0.0f });
    Steps(200);

    const bool isBody = GENERATE(false, true);
    const Entity zone = Zone("Zone", { 0.0f, 0.5f, 0.0f });
    if (isBody)
        zone.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    const TouchListener& ofZone = zone.Emplace<TouchListener>();

    Steps(3);
    CHECK(ofZone.Heard == "T");
}

TEST_CASE_METHOD(Fixture, "A body that falls asleep in a trigger doesn't leave it", "[physics]")
{
    Floor();
    const Entity crate = Crate("Crate", { 0.0f, 0.5f, 0.0f });
    const bool isBody = GENERATE(false, true);
    const Entity zone = Zone("Zone", { 0.0f, 0.5f, 0.0f });
    if (isBody)
        zone.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    const TouchListener& ofZone = zone.Emplace<TouchListener>();

    Steps(400);
    CHECK(ofZone.Heard == "T");

    Physics().AddImpulse(crate, { 0.0f, 0.1f, 0.0f }); // wakes it
    Steps(200);
    CHECK(ofZone.Heard == "T");
}

TEST_CASE_METHOD(Fixture, "A trigger tells that a body left when either is destroyed or switched off", "[physics]")
{
    Floor();
    const Entity crate = Crate("Crate", { 0.0f, 0.5f, 0.0f });
    const Entity zone = Zone("Zone", { 0.0f, 0.5f, 0.0f });
    const TouchListener& ofCrate = crate.Emplace<TouchListener>();
    const TouchListener& ofZone = zone.Emplace<TouchListener>();
    Steps(200);

    SECTION("The body is destroyed")
    {
        World.DestroyEntity(crate);
        Steps(2);
        REQUIRE(ofZone.Heard == "Tt");
        CHECK(ofZone.Triggers.back().Other.Body == crate);
        CHECK_FALSE(ofZone.Triggers.back().Other.Body);
    }

    SECTION("The body is switched off")
    {
        crate.Emplace<InactiveComponent>();
        Steps(2);
        REQUIRE(ofZone.Heard == "Tt");
        CHECK(ofZone.Triggers.back().Other.Body == crate);
        CHECK(static_cast<bool>(ofZone.Triggers.back().Other.Body));
    }

    // Which also touches the floor
    SECTION("The trigger is destroyed")
    {
        World.DestroyEntity(zone);
        Steps(2);
        CHECK(ofCrate.Heard.ends_with("t"));
    }

    SECTION("The trigger is switched off")
    {
        zone.Emplace<InactiveComponent>();
        Steps(2);
        CHECK(ofCrate.Heard.ends_with("t"));
    }

    SECTION("The trigger component is removed")
    {
        zone.Remove<TriggerComponent>();
        Steps(2);
        CHECK(ofCrate.Heard.ends_with("t"));
        CHECK(ofZone.Heard == "Tt");
    }
}

TEST_CASE_METHOD(Fixture, "A trigger that stands still goes along with its parent", "[physics]")
{
    Floor();
    Crate("Crate", { 0.0f, 0.5f, 0.0f });
    const Entity holder = Create("Holder", { 10.0f, 0.0f, 0.0f });
    const TouchListener& ofZone = Zone("Zone", { 0.0f, 0.5f, 0.0f }, glm::vec3(2.0f), holder).Emplace<TouchListener>();

    Steps(200);
    CHECK(ofZone.Heard.empty());

    Move(holder, {});
    Steps(3);
    CHECK(ofZone.Heard == "T");
}

TEST_CASE_METHOD(Fixture, "The triggers on a body's children are one zone", "[physics]")
{
    const Entity zone = Create("Zone", {});
    zone.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    const TouchListener& ofZone = zone.Emplace<TouchListener>();
    const TouchListener& ofLeft = Zone("Left", { -1.0f, 0.0f, 0.0f }, glm::vec3(2.0f), zone).Emplace<TouchListener>();
    const TouchListener& ofRight = Zone("Right", { 1.0f, 0.0f, 0.0f }, glm::vec3(2.0f), zone).Emplace<TouchListener>();
    const Entity visitor = Crate("Visitor", { -5.0f, 0.0f, 0.0f }, { .Kinematic = true });

    Code().OnBeforePhysics = [&](crimson::Physics&)
    {
        const float x = visitor.Get<TransformComponent>().Position.x;
        Move(visitor, { x + 0.125f, 0.0f, 0.0f });
    };
    Steps(100);

    // And each of them is told of itself
    CHECK(ofZone.Heard == "Tt");
    CHECK(ofLeft.Heard == "Tt");
    CHECK(ofRight.Heard == "Tt");
}

TEST_CASE_METHOD(Fixture, "Only rigid bodies enter a trigger, and not their own, and by their layers", "[physics]")
{
    const CollisionLayerID ghosts = CollisionLayerID::Generate();
    Settings.Layers.push_back({ .Id = ghosts, .Name = "Ghosts" });
    physics_settings::SetCollide(Settings, ghosts, default_layers::kDefault, false);

    Box("Wall", {});
    const TouchListener& ofOther = Zone("Other zone", {}).Emplace<TouchListener>();
    const TouchListener& ofZone = Zone("Zone", {}).Emplace<TouchListener>();

    const Entity carrier = Crate("Carrier", { 10.0f, 0.0f, 0.0f }, { .Kinematic = true });
    carrier.Emplace<TriggerComponent>(TriggerComponent{ .Shape = { .Size = glm::vec3(3.0f) } });

    const Entity ghost = Crate("Ghost", {}, { .Kinematic = true });
    ghost.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Layer = ghosts; });

    const TouchListener& ofCarrier = carrier.Emplace<TouchListener>();
    Steps(3);
    CHECK(ofOther.Heard.empty());
    CHECK(ofZone.Heard.empty());
    CHECK(ofCarrier.Heard.empty());

    // What is carried around is entered by others
    const Entity guest = Crate("Guest", { 11.0f, 0.0f, 0.0f }, { .Kinematic = true });
    Steps(3);
    REQUIRE(ofCarrier.Heard == "T");
    CHECK(ofCarrier.Triggers.front().Other.Body == guest);
}

TEST_CASE_METHOD(Fixture, "The trigger of a body that physics moves goes with it", "[physics]")
{
    const Entity ball = Crate("Ball", { 0.0f, 10.0f, 0.0f });
    ball.Emplace<TriggerComponent>(TriggerComponent{ .Shape = { .Type = ColliderShape::Sphere, .Radius = 2.0f } });
    const Entity below = Crate("Below", { 0.0f, 0.0f, 0.0f }, { .Kinematic = true });
    const TouchListener& ofBall = ball.Emplace<TouchListener>();

    Steps(64);
    CHECK(ofBall.Heard.empty());
    Steps(64);

    REQUIRE(ofBall.Heard.starts_with("T"));
    CHECK(ofBall.Triggers.front().IsArea);
    CHECK(ofBall.Triggers.front().Other.Body == below);
    CHECK_FALSE(Physics().OverlapSphere(PositionOf(ball) + glm::vec3(1.5f, 0.0f, 0.0f), 0.1f, { .Triggers = true }).empty());
}

TEST_CASE_METHOD(Fixture, "A fast body that crosses a thin trigger within one step enters and exits it", "[physics]")
{
    Settings.Gravity = glm::vec3(0.0f);
    Zone("Far", { 0.0f, 0.0f, -7.0f }, { 4.0f, 4.0f, 0.05f });
    const Entity near = Zone("Near", { 0.0f, 0.0f, -5.0f }, { 4.0f, 4.0f, 0.05f });
    const Entity bullet = Create("Bullet", {});
    bullet.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Type = ColliderShape::Sphere, .Radius = 0.1f } });
    bullet.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Fast = true });
    const TouchListener& ofBullet = bullet.Emplace<TouchListener>();
    const TouchListener& ofNear = near.Emplace<TouchListener>();

    Physics().SetVelocity(bullet, { 0.0f, 0.0f, -480.0f }); // 7.5 m in a step
    Steps(4);

    REQUIRE(ofBullet.Heard == "TtTt");
    CHECK(ofBullet.Triggers[0].Other.Body == near);
    CHECK(ofBullet.Triggers[2].Other.Body != near);
    CHECK(ofNear.Heard == "Tt");
}

TEST_CASE_METHOD(Fixture, "A fast body that goes into a trigger enters and leaves it once", "[physics]")
{
    Settings.Gravity = glm::vec3(0.0f);
    const TouchListener& ofZone = Zone("Zone", { 0.0f, 0.0f, -5.0f }, { 4.0f, 4.0f, 2.0f }).Emplace<TouchListener>();
    const Entity bullet = Create("Bullet", {});
    bullet.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Type = ColliderShape::Sphere, .Radius = 0.1f } });
    bullet.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Fast = true });

    // Ends a step inside it, and goes through more slowly than its depth a step
    const float speed = GENERATE(320.0f, 64.0f, 37.0f);
    Physics().SetVelocity(bullet, { 0.0f, 0.0f, -speed });
    Steps(40);

    CHECK(ofZone.Heard == "Tt");
}

TEST_CASE_METHOD(Fixture, "A query finds triggers only if asked", "[physics]")
{
    const Entity zone = Zone("Zone", { 0.0f, 0.0f, -3.0f });
    const Entity wall = Box("Wall", { 0.0f, 0.0f, -8.0f });
    Steps(1);

    const std::optional<PhysicsHit> solid = Physics().Raycast({}, { 0.0f, 0.0f, -1.0f }, 100.0f);
    REQUIRE(solid);
    CHECK(solid->Collider == wall);

    const std::optional<PhysicsHit> any = Physics().Raycast({}, { 0.0f, 0.0f, -1.0f }, 100.0f, { .Triggers = true });
    REQUIRE(any);
    CHECK(any->Collider == zone);
    CHECK(Physics().OverlapSphere({ 0.0f, 0.0f, -3.0f }, 0.5f).empty());
    CHECK(Physics().OverlapSphere({ 0.0f, 0.0f, -3.0f }, 0.5f, { .Triggers = true }).size() == 1);
}

TEST_CASE_METHOD(Fixture, "A trigger of a mesh has an inside", "[physics]")
{
    const Entity zone = Create("Zone", {});
    zone.Emplace<TriggerComponent>(TriggerComponent{ .Shape = { .Type = ColliderShape::Mesh, .Mesh = Assets().Load<Mesh>("engine/meshes/SM_Cube.obj") } });
    SetScale(zone, glm::vec3(5.0f));
    Crate("Crate", {}, { .Kinematic = true });
    const TouchListener& ofZone = zone.Emplace<TouchListener>();

    Steps(3);
    CHECK(ofZone.Heard == "T");
}
