#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include <glm/glm.hpp>

#include <crimson/physics/physics.hpp>
#include <crimson/physics/physics_components.hpp>
#include <crimson/physics/physics_material.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>

#include "support/physics_game.hpp"
#include "support/touch_listener.hpp"

using namespace crimson;
using Catch::Approx;
using crimson::tests::PhysicsGame;
using crimson::tests::TouchListener;

namespace
{
    struct Fixture : PhysicsGame
    {
        // A body of two boxes side by side, whose bottoms are at the body's height
        Entity Sled(const glm::vec3& position, const RigidBodyComponent& body)
        {
            const Entity sled = Create("Sled", position);
            sled.Emplace<RigidBodyComponent>(body);
            Box("Left", { -0.75f, 0.5f, 0.0f }, glm::vec3(1.0f), sled);
            Box("Right", { 0.75f, 0.5f, 0.0f }, glm::vec3(1.0f), sled);
            return sled;
        }

        Entity Child(Entity parent, size_t index) { return World.GetEntity(parent.Get<RelationshipComponent>().Children.at(index)); }
    };
}

TEST_CASE_METHOD(Fixture, "A crate that lands is told once, and how hard, and so is the floor", "[physics]")
{
    const Entity floor = Floor();
    const Entity crate = Crate("Crate", { 0.0f, 2.5f, 0.0f }, { .Mass = 4.0f });
    const TouchListener& ofCrate = crate.Emplace<TouchListener>();
    const TouchListener& ofFloor = floor.Emplace<TouchListener>();

    Steps(300);

    REQUIRE(ofCrate.Heard == "C");
    const Collision& landing = ofCrate.Collisions.front();
    CHECK(landing.Self.Body == crate);
    CHECK(landing.Self.Collider == crate);
    CHECK(landing.Other.Body == floor);
    CHECK(landing.Normal.y == Approx(1.0f));
    CHECK(landing.Point.y == Approx(0.0f).margin(0.05f));

    // 2 m of falling
    const float speed = std::sqrt(2.0f * 9.81f * 2.0f);
    CHECK(landing.Speed == Approx(speed).margin(0.3f));
    CHECK(landing.Impulse == Approx(4.0f * speed).margin(2.0f));

    REQUIRE(ofFloor.Heard == "C");
    CHECK(ofFloor.Collisions.front().Self.Body == floor);
    CHECK(ofFloor.Collisions.front().Other.Body == crate);
    CHECK(ofFloor.Collisions.front().Normal.y == Approx(-1.0f));
    CHECK(ofFloor.Collisions.front().Speed == landing.Speed);
}

TEST_CASE_METHOD(Fixture, "Each enter gets its exit, also when a side is destroyed or switched off", "[physics]")
{
    const Entity floor = Floor();
    const Entity crate = Crate("Crate", { 0.0f, 0.5f, 0.0f });
    TouchListener& ofCrate = crate.Emplace<TouchListener>();
    TouchListener& ofFloor = floor.Emplace<TouchListener>();

    Steps(200); // until it sleeps
    CHECK(ofCrate.Heard == "C");
    ofCrate.Clear();
    ofFloor.Clear();

    // The one that is left is told
    bool isCrateLeft = false;
    bool isOtherThere = true;
    SECTION("The crate is destroyed") { World.DestroyEntity(crate); isOtherThere = false; }
    SECTION("The crate is switched off") { crate.Emplace<InactiveComponent>(); }
    SECTION("The floor is destroyed") { World.DestroyEntity(floor); isCrateLeft = true; isOtherThere = false; }
    SECTION("The floor is switched off") { floor.Emplace<InactiveComponent>(); isCrateLeft = true; }
    SECTION("The floor moves away") { Move(floor, { 0.0f, -10.0f, 0.0f }); }
    SECTION("The crate jumps away") { Physics().Teleport(crate, { 0.0f, 10.0f, 0.0f }); }

    Steps(2);

    const TouchListener& left = isCrateLeft ? ofCrate : ofFloor;
    REQUIRE(left.Heard == "c");
    const Collision& exit = left.Collisions.front();
    CHECK(exit.Speed == 0.0f);
    CHECK(exit.Impulse == 0.0f);
    CHECK(IsExactly(exit.Point, glm::vec3(0.0f)));
    CHECK(exit.Other.Body == (isCrateLeft ? floor : crate));
    CHECK(static_cast<bool>(exit.Other.Body) == isOtherThere);
}

TEST_CASE_METHOD(Fixture, "A body of several colliders is told once, and each of its colliders too", "[physics]")
{
    const Entity floor = Floor();
    bool isMoving = false;
    SECTION("Resting") {}
    SECTION("Barely moving") { isMoving = true; }

    const Entity sled = Sled({ 0.0f, 0.5f, 0.0f }, {});
    const PhysicsMaterialID ice = Assets().Create<PhysicsMaterial>("ice.physmat", { .Friction = 0.0f });
    for (const size_t index : { 0, 1 })
        Child(sled, index).Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Material = ice; });

    const TouchListener& ofSled = sled.Emplace<TouchListener>();
    const TouchListener& ofLeft = Child(sled, 0).Emplace<TouchListener>();
    const TouchListener& ofRight = Child(sled, 1).Emplace<TouchListener>();
    const TouchListener& ofFloor = floor.Emplace<TouchListener>();

    if (isMoving)
    {
        Steps(100);
        Code().OnBeforePhysics = [&](crimson::Physics& physics) { physics.SetVelocity(sled, { 0.02f, 0.0f, 0.0f }); };
    }

    Steps(400);

    CHECK(ofSled.Heard == "C");
    CHECK(ofFloor.Heard == "C");
    for (const TouchListener* part : { &ofLeft, &ofRight })
    {
        REQUIRE(part->Heard == "C");
        CHECK(part->Collisions.front().Self.Body == sled);
        CHECK(part->Collisions.front().Self.Collider == part->GetEntity());
        CHECK(part->Collisions.front().Self.Material == ice);
    }

    Code().OnBeforePhysics = {};
    World.DestroyEntity(sled);
    Steps(1);
    CHECK(ofFloor.Heard == "Cc");
}

TEST_CASE_METHOD(Fixture, "A collider that leaves a body leaves what it touched, while the body goes on touching", "[physics]")
{
    const Entity floor = Floor();
    const Entity sled = Sled({ 0.0f, 0.0f, 0.0f }, {});
    const Entity left = Child(sled, 0);
    const TouchListener& ofSled = sled.Emplace<TouchListener>();
    const TouchListener& ofFloor = floor.Emplace<TouchListener>();

    // One can hear of another entity, also of what it leaves by being destroyed
    TouchListener& ofLeft = Create("Judge", { 0.0f, 50.0f, 0.0f }).Emplace<TouchListener>();
    ofLeft.Of = left;
    Steps(200);
    REQUIRE(ofLeft.Heard == "C");

    World.DestroyEntity(left);
    Steps(2);

    CHECK(ofSled.Heard == "C");
    CHECK(ofFloor.Heard == "C");
    CHECK(ofLeft.Heard == "Cc");
    CHECK_FALSE(ofLeft.Collisions.back().Self.Collider);
}

TEST_CASE_METHOD(Fixture, "A kinematic body that stands on another asleep doesn't leave it", "[physics]")
{
    Floor();
    const TouchListener& ofCrate = Crate("Crate", { 0.0f, 0.5f, 0.0f }).Emplace<TouchListener>();
    const TouchListener& ofLid = Crate("Lid", { 0.0f, 1.49f, 0.0f }, { .Kinematic = true }).Emplace<TouchListener>();

    Steps(400);
    CHECK(ofCrate.Heard == "CC");
    CHECK(ofLid.Heard == "C");
}

TEST_CASE_METHOD(Fixture, "What is told of a touch can destroy both sides, and the others are still told", "[physics]")
{
    Floor();
    const Entity first = Crate("First", { -3.0f, 0.5f, 0.0f });
    const Entity second = Crate("Second", { -3.0f, 1.49f, 0.0f });
    const Entity other = Crate("Other", { 3.0f, 0.5f, 0.0f });

    for (const Entity crate : { first, second, other })
    {
        crate.Emplace<TouchListener>().OnHit = [this](const Collision& hit)
        {
            for (const ConstEntity body : { hit.Self.Body, hit.Other.Body })
            {
                if (body.Has<RigidBodyComponent>())
                    World.DestroyEntity(body);
            }
        };
    }

    Steps(3);
    CHECK_FALSE(first);
    CHECK_FALSE(second);
    CHECK_FALSE(other);
}
