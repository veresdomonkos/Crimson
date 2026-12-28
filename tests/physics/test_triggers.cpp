#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <vector>

#include <glm/glm.hpp>

#include <crimson/physics/physics.hpp>
#include <crimson/runtime/events.hpp>
#include <crimson/runtime/system.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>

#include "support/physics_game.hpp"

using namespace crimson;
using crimson::tests::PhysicsGame;

namespace
{
    struct Zones
    {
        std::vector<Trigger> Pairs;
        std::vector<TriggerContact> Contacts;
        std::vector<Collision> Collisions;

        void Clear() { *this = {}; }
    };

    void Describe(TypeBuilder<Zones>& zones) { zones.Named("Zones"); }

    void Watch(const Events<Trigger>& pairs, const Events<TriggerContact>& contacts, const Events<Collision>& collisions, Zones& zones)
    {
        zones.Pairs.insert(zones.Pairs.end(), pairs.begin(), pairs.end());
        zones.Contacts.insert(zones.Contacts.end(), contacts.begin(), contacts.end());
        zones.Collisions.insert(zones.Collisions.end(), collisions.begin(), collisions.end());
    }

    const System kWatch{ "Watch", Stage::Update, Watch };

    struct Fixture : PhysicsGame
    {
        Zones& Watching()
        {
            Zones& zones = Playing().Engine().AddService<Zones>();
            Playing().Engine().AddSystem(kWatch);
            return zones;
        }

        Entity Zone(std::string name, const glm::vec3& position, const glm::vec3& size = glm::vec3(2.0f), Entity parent = {})
        {
            const Entity entity = Create(std::move(name), position, parent);
            entity.Emplace<TriggerComponent>(TriggerComponent{ .Shape = { .Size = size } });
            return entity;
        }

        static std::vector<TouchPhase> PhasesOf(const auto& events)
        {
            std::vector<TouchPhase> phases;
            for (const auto& event : events)
                phases.push_back(event.Phase);

            return phases;
        }
    };

    const std::vector kEntered{ TouchPhase::Enter };
    const std::vector kLeft{ TouchPhase::Exit };
    const std::vector kEnteredAndLeft{ TouchPhase::Enter, TouchPhase::Exit };
}

TEST_CASE_METHOD(Fixture, "A trigger tells when a body enters and leaves it, and blocks nothing", "[physics]")
{
    const Entity zone = Zone("Zone", { 0.0f, 3.0f, 0.0f });
    const Entity crate = Crate("Crate", { 0.0f, 6.0f, 0.0f });
    const Zones& zones = Watching();

    Steps(128);

    CHECK(PositionOf(crate).y < 0.0f);
    REQUIRE(PhasesOf(zones.Pairs) == kEnteredAndLeft);
    CHECK(PhasesOf(zones.Contacts) == kEnteredAndLeft);
    CHECK(zones.Collisions.empty());

    const Trigger& entered = zones.Pairs.front();
    CHECK(entered.Area.Body == zone);
    CHECK(entered.Area.Collider == zone);
    CHECK_FALSE(entered.Area.Material);
    CHECK(entered.Other.Body == crate);
    CHECK(entered.Other.Collider == crate);
}

TEST_CASE_METHOD(Fixture, "A trigger that moves tells what comes into it and what it leaves, also what sleeps", "[physics]")
{
    Floor();
    Crate("Crate", { 0.0f, 0.5f, 0.0f });
    const bool isBody = GENERATE(false, true);
    const Entity zone = Zone("Zone", { 10.0f, 0.5f, 0.0f });
    if (isBody)
        zone.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    Zones& zones = Watching();

    Steps(200);
    CHECK(zones.Pairs.empty());

    Code().Fixed = [&](ScenePart&, crimson::Physics&) { Move(zone, { 0.0f, 0.5f, 0.0f }); };
    Steps(200);
    CHECK(PhasesOf(zones.Pairs) == kEntered);

    zones.Clear();
    Code().Fixed = [&](ScenePart&, crimson::Physics&) { Move(zone, { -10.0f, 0.5f, 0.0f }); };
    Steps(3);
    CHECK(PhasesOf(zones.Pairs) == kLeft);
}

TEST_CASE_METHOD(Fixture, "A trigger made around what sleeps tells that it is in", "[physics]")
{
    Floor();
    Crate("Crate", { 0.0f, 0.5f, 0.0f });
    const Zones& zones = Watching();
    Steps(200);

    const bool isBody = GENERATE(false, true);
    const Entity zone = Zone("Zone", { 0.0f, 0.5f, 0.0f });
    if (isBody)
        zone.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });

    Steps(3);
    CHECK(PhasesOf(zones.Pairs) == kEntered);
}

TEST_CASE_METHOD(Fixture, "A body that falls asleep in a trigger doesn't leave it", "[physics]")
{
    Floor();
    const Entity crate = Crate("Crate", { 0.0f, 0.5f, 0.0f });
    const bool isBody = GENERATE(false, true);
    const Entity zone = Zone("Zone", { 0.0f, 0.5f, 0.0f });
    if (isBody)
        zone.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    const Zones& zones = Watching();

    Steps(400);
    CHECK(PhasesOf(zones.Pairs) == kEntered);

    Physics().AddImpulse(crate, { 0.0f, 0.1f, 0.0f }); // wakes it
    Steps(200);
    CHECK(PhasesOf(zones.Pairs) == kEntered);
}

TEST_CASE_METHOD(Fixture, "A trigger tells that a body left when either is destroyed or switched off", "[physics]")
{
    Floor();
    const Entity crate = Crate("Crate", { 0.0f, 0.5f, 0.0f });
    const Entity zone = Zone("Zone", { 0.0f, 0.5f, 0.0f });
    Zones& zones = Watching();
    Steps(200);
    zones.Clear();

    bool isCrateGone = false;
    SECTION("The body is destroyed") { World.DestroyEntity(crate); isCrateGone = true; }
    SECTION("The body is switched off") { crate.Emplace<InactiveComponent>(); }
    SECTION("The trigger is destroyed") { World.DestroyEntity(zone); }
    SECTION("The trigger is switched off") { zone.Emplace<InactiveComponent>(); }
    SECTION("The trigger component is removed") { zone.Remove<TriggerComponent>(); }

    Steps(2);
    REQUIRE(PhasesOf(zones.Pairs) == kLeft);
    CHECK(PhasesOf(zones.Contacts) == kLeft);

    CHECK(zones.Pairs.front().Other.Body == crate);
    CHECK(static_cast<bool>(zones.Pairs.front().Other.Body) == !isCrateGone);
}

TEST_CASE_METHOD(Fixture, "A system of a level hears a body leave a trigger outside it when the body is destroyed", "[physics]")
{
    const Entity level = World.CreateEntity("Level");
    const Entity crate = Crate("Crate", { 0.0f, 0.0f, 0.0f }, { .Kinematic = true }, level);
    Zone("Zone", { 0.0f, 0.0f, 0.0f });

    Scope& scope = Playing().AddScope(level);
    const Zones& zones = scope.AddService<Zones>();
    REQUIRE(scope.AddSystem(kWatch));

    Steps(3);
    REQUIRE(PhasesOf(zones.Pairs) == kEntered);

    World.DestroyEntity(crate);
    Steps(3);
    CHECK(PhasesOf(zones.Pairs) == kEnteredAndLeft);
    CHECK(PhasesOf(zones.Contacts) == kEnteredAndLeft);
}

TEST_CASE_METHOD(Fixture, "A trigger that stands still goes along with its parent", "[physics]")
{
    Floor();
    Crate("Crate", { 0.0f, 0.5f, 0.0f });
    const Entity holder = Create("Holder", { 10.0f, 0.0f, 0.0f });
    Zone("Zone", { 0.0f, 0.5f, 0.0f }, glm::vec3(2.0f), holder);
    const Zones& zones = Watching();

    Steps(200);
    CHECK(zones.Pairs.empty());

    Move(holder, {});
    Steps(3);
    CHECK(PhasesOf(zones.Pairs) == kEntered);
}

TEST_CASE_METHOD(Fixture, "The triggers on a body's children are one zone", "[physics]")
{
    const Entity zone = Create("Zone", {});
    zone.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    Zone("Left", { -1.0f, 0.0f, 0.0f }, glm::vec3(2.0f), zone);
    Zone("Right", { 1.0f, 0.0f, 0.0f }, glm::vec3(2.0f), zone);
    const Entity visitor = Crate("Visitor", { -5.0f, 0.0f, 0.0f }, { .Kinematic = true });
    const Zones& zones = Watching();

    Code().Fixed = [&](ScenePart&, crimson::Physics&)
    {
        const float x = visitor.Get<TransformComponent>().Position.x;
        Move(visitor, { x + 0.125f, 0.0f, 0.0f });
    };
    Steps(100);

    CHECK(PhasesOf(zones.Pairs) == kEnteredAndLeft);
    CHECK(zones.Contacts.size() == 4);
}

TEST_CASE_METHOD(Fixture, "Only rigid bodies enter a trigger, and not their own, and by their layers", "[physics]")
{
    const CollisionLayerID ghosts = CollisionLayerID::Generate();
    Settings.Layers.push_back({ .Id = ghosts, .Name = "Ghosts" });
    physics_settings::SetCollide(Settings, ghosts, default_layers::kDefault, false);

    Box("Wall", {});
    Zone("Other zone", {});
    const Entity zone = Zone("Zone", {});

    const Entity carrier = Crate("Carrier", { 10.0f, 0.0f, 0.0f }, { .Kinematic = true });
    carrier.Emplace<TriggerComponent>(TriggerComponent{ .Shape = { .Size = glm::vec3(3.0f) } });

    const Entity ghost = Crate("Ghost", {}, { .Kinematic = true });
    ghost.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Layer = ghosts; });

    const Zones& zones = Watching();
    Steps(3);
    CHECK(zones.Pairs.empty());

    // What is carried around is entered by others
    const Entity guest = Crate("Guest", { 11.0f, 0.0f, 0.0f }, { .Kinematic = true });
    Steps(3);
    REQUIRE(zones.Pairs.size() == 1);
    CHECK(zones.Pairs.front().Area.Body == carrier);
    CHECK(zones.Pairs.front().Other.Body == guest);
}

TEST_CASE_METHOD(Fixture, "The trigger of a body that physics moves goes with it", "[physics]")
{
    const Entity ball = Crate("Ball", { 0.0f, 10.0f, 0.0f });
    ball.Emplace<TriggerComponent>(TriggerComponent{ .Shape = { .Type = ColliderShape::Sphere, .Radius = 2.0f } });
    const Entity below = Crate("Below", { 0.0f, 0.0f, 0.0f }, { .Kinematic = true });
    const Zones& zones = Watching();

    Steps(64);
    CHECK(zones.Pairs.empty());
    Steps(64);

    REQUIRE_FALSE(zones.Pairs.empty());
    CHECK(zones.Pairs.front().Area.Body == ball);
    CHECK(zones.Pairs.front().Other.Body == below);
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
    const Zones& zones = Watching();

    Physics().SetVelocity(bullet, { 0.0f, 0.0f, -480.0f }); // 7.5 m in a step
    Steps(4);

    REQUIRE(zones.Pairs.size() == 4);
    CHECK(PhasesOf(zones.Pairs) == std::vector{ TouchPhase::Enter, TouchPhase::Exit, TouchPhase::Enter, TouchPhase::Exit });
    CHECK(zones.Pairs[0].Area.Body == near);
    CHECK(zones.Pairs[0].Other.Body == bullet);
    CHECK(PhasesOf(zones.Contacts) == PhasesOf(zones.Pairs));
}

TEST_CASE_METHOD(Fixture, "A fast body that goes into a trigger enters and leaves it once", "[physics]")
{
    Settings.Gravity = glm::vec3(0.0f);
    Zone("Zone", { 0.0f, 0.0f, -5.0f }, { 4.0f, 4.0f, 2.0f });
    const Entity bullet = Create("Bullet", {});
    bullet.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Type = ColliderShape::Sphere, .Radius = 0.1f } });
    bullet.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Fast = true });
    const Zones& zones = Watching();

    // Ends a step inside it, and goes through more slowly than its depth a step
    const float speed = GENERATE(320.0f, 64.0f, 37.0f);
    Physics().SetVelocity(bullet, { 0.0f, 0.0f, -speed });
    Steps(40);

    CHECK(PhasesOf(zones.Pairs) == kEnteredAndLeft);
    CHECK(PhasesOf(zones.Contacts) == kEnteredAndLeft);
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
    const Zones& zones = Watching();

    Steps(3);
    CHECK(PhasesOf(zones.Pairs) == kEntered);
}
