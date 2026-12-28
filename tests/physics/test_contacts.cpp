#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

#include <glm/glm.hpp>

#include <crimson/assets/physics_material.hpp>
#include <crimson/physics/physics.hpp>
#include <crimson/runtime/events.hpp>
#include <crimson/runtime/system.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>

#include "support/physics_game.hpp"

using namespace crimson;
using Catch::Approx;
using crimson::tests::PhysicsGame;

namespace
{
    struct Heard
    {
        std::vector<Collision> Collisions;
        std::vector<CollisionContact> Contacts;

        void Clear() { *this = {}; }
    };

    void Describe(TypeBuilder<Heard>& heard) { heard.Named("Heard"); }

    void Listen(const Events<Collision>& collisions, const Events<CollisionContact>& contacts, Heard& heard)
    {
        heard.Collisions.insert(heard.Collisions.end(), collisions.begin(), collisions.end());
        heard.Contacts.insert(heard.Contacts.end(), contacts.begin(), contacts.end());
    }

    const System kListen{ "Listen", Stage::Update, Listen };

    struct Fixture : PhysicsGame
    {
        Heard& Listening()
        {
            Heard& heard = Playing().Engine().AddService<Heard>();
            Playing().Engine().AddSystem(kListen);
            return heard;
        }

        static int CountOf(const auto& events, TouchPhase phase)
        {
            return static_cast<int>(std::ranges::count(events, phase, [](const auto& event) { return event.Phase; }));
        }

        // A kinematic body of two boxes side by side, whose bottoms are at the body's height
        Entity Sled(const glm::vec3& position, const RigidBodyComponent& body)
        {
            const Entity sled = Create("Sled", position);
            sled.Emplace<RigidBodyComponent>(body);
            Box("Left", { -0.75f, 0.5f, 0.0f }, glm::vec3(1.0f), sled);
            Box("Right", { 0.75f, 0.5f, 0.0f }, glm::vec3(1.0f), sled);
            return sled;
        }
    };
}

TEST_CASE_METHOD(Fixture, "A system hears a crate that lands, once, and how hard", "[physics]")
{
    const Entity floor = Floor();
    const Entity crate = Crate("Crate", { 0.0f, 2.5f, 0.0f }, { .Mass = 4.0f });
    const Heard& heard = Listening();

    Steps(300);

    REQUIRE(heard.Collisions.size() == 1);
    const Collision& landing = heard.Collisions.front();
    CHECK(landing.Phase == TouchPhase::Enter);

    const bool isCrateA = landing.A.Body == crate;
    CHECK((isCrateA ? landing.B : landing.A).Body == floor);
    CHECK((isCrateA ? landing.A : landing.B).Collider == crate);
    CHECK(landing.Normal.y == Approx(isCrateA ? -1.0f : 1.0f));
    CHECK(landing.Point.y == Approx(0.0f).margin(0.05f));

    // 2 m of falling
    const float speed = std::sqrt(2.0f * 9.81f * 2.0f);
    CHECK(landing.Speed == Approx(speed).margin(0.3f));
    CHECK(landing.Impulse == Approx(4.0f * speed).margin(2.0f));

    REQUIRE(heard.Contacts.size() == 1);
    CHECK(heard.Contacts.front().Speed == landing.Speed);
}

TEST_CASE_METHOD(Fixture, "Each enter gets its exit, also when a side is destroyed or switched off", "[physics]")
{
    const Entity floor = Floor();
    const Entity crate = Crate("Crate", { 0.0f, 0.5f, 0.0f });
    Heard& heard = Listening();

    Steps(200); // until it sleeps
    CHECK(heard.Collisions.size() == 1);
    heard.Clear();

    bool isDestroyed = false;
    SECTION("The crate is destroyed") { World.DestroyEntity(crate); isDestroyed = true; }
    SECTION("The crate is switched off") { crate.Emplace<InactiveComponent>(); }
    SECTION("The floor is destroyed") { World.DestroyEntity(floor); }
    SECTION("The floor is switched off") { floor.Emplace<InactiveComponent>(); }
    SECTION("The floor moves away") { Move(floor, { 0.0f, -10.0f, 0.0f }); }
    SECTION("The crate jumps away") { Physics().Teleport(crate, { 0.0f, 10.0f, 0.0f }); }

    Steps(2);

    REQUIRE(heard.Collisions.size() == 1);
    const Collision& left = heard.Collisions.front();
    CHECK(left.Phase == TouchPhase::Exit);
    CHECK(left.Speed == 0.0f);
    CHECK(left.Impulse == 0.0f);
    CHECK(IsExactly(left.Point, glm::vec3(0.0f)));
    CHECK(CountOf(heard.Contacts, TouchPhase::Exit) == 1);

    const TouchSide& side = left.A.Body == crate ? left.A : left.B;
    CHECK(side.Body == crate);
    CHECK(static_cast<bool>(side.Body) == !(isDestroyed));
}

TEST_CASE_METHOD(Fixture, "Bodies of several colliders touch once, and each pair of colliders does", "[physics]")
{
    Floor();
    bool isMoving = false;
    SECTION("Resting") {}
    SECTION("Barely moving") { isMoving = true; }

    const Entity sled = Sled({ 0.0f, 0.5f, 0.0f }, {});
    const PhysicsMaterialID ice = Assets().Create<PhysicsMaterial>("ice.physmat", { .Friction = 0.0f });
    for (const entt::entity child : sled.Get<RelationshipComponent>().Children)
        sled.GetEntities()->GetEntity(child).Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Material = ice; });

    Heard& heard = Listening();
    if (isMoving)
    {
        Steps(100);
        Code().Fixed = [&](ScenePart&, crimson::Physics& physics) { physics.SetVelocity(sled, { 0.02f, 0.0f, 0.0f }); };
    }

    Steps(400);

    CHECK(CountOf(heard.Collisions, TouchPhase::Enter) == 1);
    CHECK(CountOf(heard.Collisions, TouchPhase::Exit) == 0);
    CHECK(CountOf(heard.Contacts, TouchPhase::Enter) == 2);
    CHECK(CountOf(heard.Contacts, TouchPhase::Exit) == 0);
    for (const CollisionContact& contact : heard.Contacts)
        CHECK((contact.A.Body == sled ? contact.A : contact.B).Material == ice);

    World.DestroyEntity(sled);
    Steps(1);
    CHECK(CountOf(heard.Collisions, TouchPhase::Exit) == 1);
    CHECK(CountOf(heard.Contacts, TouchPhase::Exit) == 2);
}

TEST_CASE_METHOD(Fixture, "A collider that leaves a body leaves what it touched, while the body goes on touching", "[physics]")
{
    Floor();
    const Entity sled = Sled({ 0.0f, 0.0f, 0.0f }, {});
    Heard& heard = Listening();
    Steps(200);
    heard.Clear();

    const ConstEntity left = sled.GetEntities()->GetEntity(sled.Get<RelationshipComponent>().Children.front());
    World.DestroyEntity(left);
    Steps(2);

    CHECK(heard.Collisions.empty());
    REQUIRE(heard.Contacts.size() == 1);
    CHECK(heard.Contacts.front().Phase == TouchPhase::Exit);
}

TEST_CASE_METHOD(Fixture, "A kinematic body that stands on another asleep doesn't leave it", "[physics]")
{
    Floor();
    const Entity crate = Crate("Crate", { 0.0f, 0.5f, 0.0f });
    const Entity lid = Crate("Lid", { 0.0f, 1.49f, 0.0f }, { .Kinematic = true });
    const Heard& heard = Listening();

    Steps(400);
    CHECK(CountOf(heard.Collisions, TouchPhase::Enter) == 2);
    CHECK(CountOf(heard.Collisions, TouchPhase::Exit) == 0);
}

TEST_CASE_METHOD(Fixture, "A system can destroy what it hears of while it goes through the list", "[physics]")
{
    Floor();
    const Entity first = Crate("First", { -3.0f, 0.5f, 0.0f });
    const Entity second = Crate("Second", { 3.0f, 0.5f, 0.0f });
    Heard& heard = Listening();

    Code().Update = [&](ScenePart& scene, crimson::Physics&)
    {
        for (const Collision& collision : heard.Collisions)
        {
            for (const ConstEntity body : { collision.A.Body, collision.B.Body })
            {
                if (body && body.Has<RigidBodyComponent>())
                    scene.DestroyEntity(body);
            }
        }

        heard.Clear();
    };

    Steps(3);
    CHECK_FALSE(first);
    CHECK_FALSE(second);
}
