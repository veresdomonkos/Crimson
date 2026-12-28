#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <string>
#include <utility>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <crimson/assets/physics_material.hpp>
#include <crimson/physics/hull_edges.hpp>
#include <crimson/physics/physics.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/entity.hpp>

#include "support/log_counter.hpp"
#include "support/physics_game.hpp"

using namespace crimson;
using Catch::Approx;
using crimson::tests::LogCounter;
using crimson::tests::PhysicsGame;

namespace
{
    // What rests on something sinks in a little, up to Jolt's penetration slop
    constexpr float kRest = 0.03f;
    constexpr float kExact = 0.0001f;

    constexpr glm::vec3 kUp(0.0f, 1.0f, 0.0f);

    // Counts the writes to one entity's transform
    class WriteCounter
    {
    public:
        explicit WriteCounter(Entity entity) : m_entity(entity) { m_entity.GetEntities()->Follow<TransformComponent>(*this); }
        ~WriteCounter() { m_entity.GetEntities()->Unfollow<TransformComponent>(*this); }

        WriteCounter(const WriteCounter&) = delete;
        WriteCounter& operator=(const WriteCounter&) = delete;

        void OnAdded(entt::entity) {}
        void OnRemoved(entt::entity) {}

        void OnChanged(entt::entity entity)
        {
            if (entity == m_entity.GetRaw())
                ++m_count;
        }

        [[nodiscard]] int Count() const { return m_count; }
    private:
        Entity m_entity;
        int m_count = 0;
    };

    struct Fixture : PhysicsGame
    {
        static bool IsAt(ConstEntity entity, const glm::vec3& position, float margin = kExact)
        {
            const glm::vec3 there = PositionOf(entity);
            UNSCOPED_INFO("At " << there.x << ", " << there.y << ", " << there.z);
            return glm::distance(there, position) <= margin;
        }

        bool IsStill(ConstEntity entity)
        {
            return IsExactly(Physics().GetVelocity(entity), glm::vec3(0.0f)) && IsExactly(Physics().GetAngularVelocity(entity), glm::vec3(0.0f));
        }

        static glm::vec3 UpOf(ConstEntity entity) { return glm::normalize(glm::vec3(entity.Get<WorldTransformComponent>().Matrix[1])); }
    };
}

TEST_CASE_METHOD(Fixture, "A crate falls and rests on a collider without a body, and isn't written any more once it sleeps", "[physics]")
{
    Floor();
    const Entity crate = Crate("Crate", { 0.0f, 3.0f, 0.0f });

    Steps(16);
    CHECK(PositionOf(crate).y == Approx(3.0f - 0.5f * 9.81f * 0.0625f).margin(0.05f));

    Steps(300);
    CHECK(IsAt(crate, { 0.0f, 0.5f, 0.0f }, kRest));

    const WriteCounter writes(crate);
    Steps(64);
    CHECK(writes.Count() == 0);
}

TEST_CASE_METHOD(Fixture, "The project's gravity counts", "[physics]")
{
    Settings.Gravity = { 2.0f, 0.0f, 0.0f };
    const Entity crate = Crate("Crate", {});

    Steps(64);
    CHECK(PositionOf(crate).x == Approx(1.0f).margin(0.05f));
    CHECK(PositionOf(crate).y == 0.0f);
}

TEST_CASE_METHOD(Fixture, "The colliders under a body keep their places in it and move as one", "[physics]")
{
    Floor();
    const Entity table = Create("Table", { 0.0f, 1.5f, 0.0f });
    table.Emplace<RigidBodyComponent>();
    const Entity left = Box("Left", { -2.0f, -0.5f, 0.0f }, glm::vec3(1.0f), table);
    const Entity legs = Create("Legs", { 2.0f, 0.0f, 0.0f }, table);
    const Entity right = Box("Right", { 0.0f, -0.5f, 0.0f }, glm::vec3(1.0f), legs);

    Steps(200);
    CHECK(IsAt(table, { 0.0f, 1.0f, 0.0f }, kRest));
    CHECK(left.Get<TransformComponent>().Position == glm::vec3(-2.0f, -0.5f, 0.0f));
    CHECK(IsAt(right, PositionOf(table) + glm::vec3(2.0f, -0.5f, 0.0f), 0.01f));
    CHECK(UpOf(table).y > 0.999f);

    // What moves in it takes its shape along, and wakes it
    Move(legs, { 2.0f, 1.0f, 0.0f });
    Steps(200);
    CHECK(UpOf(table).y < 0.99f);
}

TEST_CASE_METHOD(Fixture, "A crate whose origin is at its feet rests with the origin on the floor", "[physics]")
{
    ColliderComponent collider = GENERATE(
        ColliderComponent{ .Shape = { .Type = ColliderShape::Box, .Center = { 0.0f, 0.5f, 0.0f } } },
        ColliderComponent{ .Shape = { .Type = ColliderShape::Sphere, .Center = { 0.0f, 0.5f, 0.0f } } },
        ColliderComponent{ .Shape = { .Type = ColliderShape::Capsule, .Center = { 0.0f, 1.0f, 0.0f } } });
    CAPTURE(static_cast<int>(collider.Shape.Type));

    Floor();
    const Entity crate = Create("Crate", { 0.0f, 0.2f, 0.0f });
    crate.Emplace<RigidBodyComponent>();

    SECTION("On its own entity")
    {
        crate.Emplace<ColliderComponent>(collider);
    }

    SECTION("On a child that is turned and scaled")
    {
        const Entity child = Create("Shape", { 0.0f, 0.0f, 0.0f }, crate);
        SetScale(child, glm::vec3(2.0f));
        Turn(child, glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f)));
        collider.Shape.Center = { collider.Shape.Center.y, 0.0f, 0.0f }; // which the turn points up
        if (collider.Shape.Type == ColliderShape::Capsule)
            collider.Shape.Center.x = collider.Shape.Radius;
        child.Emplace<ColliderComponent>(collider);
    }

    SECTION("On a mirrored one")
    {
        SetScale(crate, { 1.0f, -1.0f, 1.0f });
        collider.Shape.Center = -collider.Shape.Center;
        crate.Emplace<ColliderComponent>(collider);
    }

    SECTION("Under an uneven scale, by its axis for the center and the largest for a sphere's radius")
    {
        SetScale(crate, { 1.0f, 2.0f, 1.0f });
        crate.Emplace<ColliderComponent>(collider);
    }

    Steps(20);
    CHECK(IsAt(crate, { 0.0f, 0.0f, 0.0f }, kRest));
}

TEST_CASE_METHOD(Fixture, "A collider that becomes a mesh is at the entity's origin, and back at its center after", "[physics]")
{
    const MeshID cube = Assets().Load<Mesh>("engine/meshes/SM_Cube.obj");
    REQUIRE(cube);
    Floor();
    const Entity crate = Create("Crate", { 0.0f, 0.5f, 0.0f });
    crate.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Mesh = cube, .Center = { 0.0f, 0.5f, 0.0f } } });
    crate.Emplace<RigidBodyComponent>();

    Steps(100);
    CHECK(IsAt(crate, { 0.0f, 0.0f, 0.0f }, kRest));

    Physics().Teleport(crate, { 0.0f, 2.0f, 0.0f });
    crate.Patch<ColliderComponent>([](ColliderComponent& collider) { collider.Shape.Type = ColliderShape::Mesh; });
    Steps(200);
    CHECK(IsAt(crate, { 0.0f, 0.5f, 0.0f }, kRest));

    Physics().Teleport(crate, { 0.0f, 2.0f, 0.0f });
    crate.Patch<ColliderComponent>([](ColliderComponent& collider) { collider.Shape.Type = ColliderShape::Box; });
    Steps(200);
    CHECK(IsAt(crate, { 0.0f, 0.0f, 0.0f }, kRest));
}

TEST_CASE_METHOD(Fixture, "A new center moves the shape and not the entity", "[physics]")
{
    Settings.Gravity = {};
    const Entity crate = Crate("Crate", {});
    const Entity ball = Crate("Ball", { 0.0f, 5.0f, 0.0f });
    Steps(1);

    crate.Patch<ColliderComponent>([](ColliderComponent& collider) { collider.Shape.Center = { 0.0f, 5.0f, 5.0f }; });
    Steps(1);
    CHECK(IsAt(crate, {}));

    // It is hit where the shape is now
    Physics().SetVelocity(ball, { 0.0f, 0.0f, 8.0f });
    Steps(64);
    CHECK(PositionOf(ball).z < 7.0f);
    CHECK(PositionOf(crate).z > 0.5f);
}

TEST_CASE_METHOD(Fixture, "A body whose collider is away from it keeps its origin", "[physics]")
{
    Settings.Gravity = {};
    const Entity body = Create("Body", { 1.0f, 2.0f, 3.0f });
    body.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Center = { 2.0f, 0.0f, 0.0f } } });
    body.Emplace<RigidBodyComponent>();
    Steps(100);
    CHECK(IsAt(body, { 1.0f, 2.0f, 3.0f }));

    const glm::quat turned = glm::angleAxis(1.0f, kUp);
    Physics().Teleport(body, { 4.0f, 5.0f, 6.0f }, turned);
    CHECK(IsAt(body, { 4.0f, 5.0f, 6.0f }));
    Steps(100);
    CHECK(IsAt(body, { 4.0f, 5.0f, 6.0f }));
    CHECK(std::abs(glm::dot(body.Get<TransformComponent>().Rotation, turned)) == Approx(1.0f));

    body.Patch<RigidBodyComponent>([](RigidBodyComponent& value) { value.Kinematic = true; });
    Code().Fixed = [&](ScenePart&, crimson::Physics&) { Move(body, body.Get<TransformComponent>().Position + glm::vec3(0.25f, 0.0f, 0.0f)); };
    Steps(8);
    CHECK(IsAt(body, { 5.75f, 5.0f, 6.0f })); // drawn one step late
}

TEST_CASE_METHOD(Fixture, "The velocity of a spinning body is that of its center of mass, and at a point that of the point", "[physics]")
{
    Settings.Gravity = {};
    const Entity body = Create("Body", {});
    body.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Type = ColliderShape::Sphere, .Center = { 1.0f, 0.0f, 0.0f } } });
    body.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Mass = 2.0f });

    Steps(1); // which finds its center of mass
    Physics().SetVelocity(body, { 0.0f, 3.0f, 0.0f });
    Physics().SetAngularVelocity(body, { 0.0f, 0.0f, 2.0f });
    CHECK(glm::distance(Physics().GetVelocity(body), { 0.0f, 3.0f, 0.0f }) < kExact);
    CHECK(glm::distance(Physics().GetAngularVelocity(body), { 0.0f, 0.0f, 2.0f }) < kExact);
    CHECK(glm::distance(Physics().GetVelocityAt(body, PositionOf(body)), { 0.0f, 1.0f, 0.0f }) < kExact);

    Physics().AddImpulse(body, { 0.0f, -6.0f, 0.0f });
    CHECK(glm::length(Physics().GetVelocity(body)) < kExact);
}

TEST_CASE_METHOD(Fixture, "Forces last for a step and impulses are one push, at the center of mass or at a point", "[physics]")
{
    Settings.Gravity = {};
    const Entity body = Crate("Crate", {}, { .Mass = 2.0f });

    Code().Fixed = [&](ScenePart&, crimson::Physics& physics)
    {
        physics.AddForce(body, { 4.0f, 0.0f, 0.0f });
        physics.AddTorque(body, { 0.0f, 0.1f, 0.0f });
    };
    Steps(32);
    CHECK(Physics().GetVelocity(body).x == Approx(1.0f).margin(0.03f));
    CHECK(Physics().GetAngularVelocity(body).y > 0.0f);

    Code().Fixed = {};
    const float speed = Physics().GetVelocity(body).x;
    Steps(1);
    CHECK(Physics().GetVelocity(body).x == Approx(speed).margin(0.01f));

    Physics().Teleport(body, {}, glm::identity<glm::quat>());
    Physics().SetVelocity(body, {});
    Physics().SetAngularVelocity(body, {});
    Physics().AddImpulseAt(body, { 0.0f, 2.0f, 0.0f }, { 0.5f, 0.0f, 0.0f });
    CHECK(Physics().GetVelocity(body).y == Approx(1.0f));
    CHECK(Physics().GetAngularVelocity(body).z > 0.0f);

    Physics().AddAngularImpulse(body, { 1.0f, 0.0f, 0.0f });
    CHECK(Physics().GetAngularVelocity(body).x > 0.0f);

    Physics().AddForceAt(body, { 0.0f, 0.0f, 128.0f }, { 0.0f, 0.5f, 0.0f });
    Steps(1);
    CHECK(Physics().GetVelocity(body).z == Approx(1.0f).margin(0.01f));
}

TEST_CASE_METHOD(Fixture, "Layers that ignore each other pass through each other", "[physics]")
{
    const CollisionLayerID ghosts = CollisionLayerID::Generate();
    Settings.Layers.push_back({ ghosts, "Ghosts" });
    physics_settings::SetCollide(Settings, default_layers::kDefault, ghosts, false);
    Floor();

    SECTION("As a whole")
    {
        const Entity crate = Crate("Crate", { 0.0f, 0.6f, 0.0f });
        const Entity ghost = Crate("Ghost", { 5.0f, 0.6f, 0.0f });
        ghost.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Layer = ghosts; });

        Steps(64);
        CHECK(IsAt(crate, { 0.0f, 0.5f, 0.0f }, kRest));
        CHECK(PositionOf(ghost).y < -3.0f);

        // And also once it is changed while playing
        crate.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Layer = ghosts; });
        Steps(64);
        CHECK(PositionOf(crate).y < -3.0f);
    }

    SECTION("As one part of a body")
    {
        // The part below goes into the floor, and the one above it stops it
        const Entity body = Create("Body", { 0.0f, 3.0f, 0.0f });
        body.Emplace<RigidBodyComponent>();
        const Entity below = Box("Below", { 0.0f, -1.0f, 0.0f }, glm::vec3(1.0f), body);
        Box("Above", { 0.0f, 1.0f, 0.0f }, { 4.0f, 1.0f, 4.0f }, body);
        below.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Layer = ghosts; });

        Steps(200);
        CHECK(IsAt(body, { 0.0f, -0.5f, 0.0f }, kRest));
    }

    SECTION("Between the parts of two bodies")
    {
        const auto make = [&](std::string name, const glm::vec3& position)
        {
            const Entity body = Create(std::move(name), position);
            body.Emplace<RigidBodyComponent>();
            Box("Solid", {}, { 4.0f, 0.5f, 4.0f }, body);
            Box("Ghost", { 0.0f, 1.0f, 0.0f }, glm::vec3(1.0f), body).Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Layer = ghosts; });
            return body;
        };

        const Entity lower = make("Lower", { 0.0f, 0.3f, 0.0f });
        const Entity upper = make("Upper", { 0.0f, 2.0f, 0.0f });

        // The upper solid goes through the lower ghost, and the ghosts stop each other
        Steps(200);
        CHECK(IsAt(lower, { 0.0f, 0.25f, 0.0f }, kRest));
        CHECK(IsAt(upper, { 0.0f, 1.25f, 0.0f }, 2.0f * kRest));
    }
}

TEST_CASE_METHOD(Fixture, "A layer that is gone counts as the default one, with one error", "[physics]")
{
    const LogCounter errors(LogLevel::Error, "no collision layer");
    const CollisionLayerID gone = CollisionLayerID::Generate();
    Floor();

    const Entity first = Crate("First", { 0.0f, 1.0f, 0.0f });
    const Entity second = Crate("Second", { 5.0f, 1.0f, 0.0f });
    for (const Entity crate : { first, second })
        crate.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Layer = gone; });

    Steps(100);
    CHECK(IsAt(first, { 0.0f, 0.5f, 0.0f }, kRest));
    CHECK(IsAt(second, { 5.0f, 0.5f, 0.0f }, kRest));
    CHECK(errors.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "What a surface is made of says how far a crate slides and how it bounces", "[physics]")
{
    const PhysicsMaterialID ice = Assets().Create<PhysicsMaterial>("ice.physmat", { .Friction = 0.02f });
    const PhysicsMaterialID wood = Assets().Create<PhysicsMaterial>("wood.physmat", { .Friction = 0.6f });
    const PhysicsMaterialID rubber = Assets().Create<PhysicsMaterial>("rubber.physmat", { .Bounciness = 0.9f });
    Floor();

    const auto make = [&](float side, PhysicsMaterialID material)
    {
        const Entity crate = Crate("Crate", { side, 0.5f, 0.0f });
        crate.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Material = material; });
        Physics().SetVelocity(crate, { 0.0f, 0.0f, 4.0f });
        return crate;
    };

    const Entity onIce = make(-3.0f, ice);
    const Entity onWood = make(0.0f, wood);
    const Entity changed = make(3.0f, {});
    changed.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Material = ice; });

    const Entity ball = Crate("Ball", { 6.0f, 3.0f, 0.0f });
    ball.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider = { .Shape = { .Type = ColliderShape::Sphere }, .Material = rubber }; });

    Steps(48); // falls for 0.71 s, and is on its way up again after 0.75 s
    CHECK(Physics().GetVelocity(ball).y > 4.0f);

    Steps(16);
    CHECK(PositionOf(onIce).z > PositionOf(onWood).z + 1.0f);
    CHECK(PositionOf(changed).z == Approx(PositionOf(onIce).z).margin(0.05f));

    // The asset itself, while it slides
    const float speed = Physics().GetVelocity(onIce).z;
    REQUIRE(speed > 2.0f);
    REQUIRE(Assets().Patch(ice, [](PhysicsMaterial& material) { material.Friction = 2.0f; }));
    Steps(40);
    CHECK(glm::length(Physics().GetVelocity(onIce)) < 0.1f);
}

TEST_CASE_METHOD(Fixture, "Each part of a body has its own material", "[physics]")
{
    // A slope of 30 degrees: the default of 0.5 slides on it, and 1 with 1 doesn't
    const PhysicsMaterialID rough = Assets().Create<PhysicsMaterial>("rough.physmat", { .Friction = 1.0f });
    const PhysicsMaterialID smooth = Assets().Create<PhysicsMaterial>("smooth.physmat", { .Friction = 0.0f });
    const glm::quat slope = glm::angleAxis(glm::radians(30.0f), glm::vec3(1.0f, 0.0f, 0.0f));

    const Entity floor = Floor();
    Turn(floor, slope);
    floor.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Material = rough; });

    // Two parts side by side in one plane, whose contacts Jolt would merge
    const Entity body = Create("Body", PositionOf(floor) + slope * glm::vec3(0.0f, 1.0f, 0.0f));
    Turn(body, slope);
    body.Emplace<RigidBodyComponent>();
    const Entity left = Box("Left", { -1.0f, 0.0f, 0.0f }, glm::vec3(1.0f), body);
    const Entity right = Box("Right", { 1.0f, 0.0f, 0.0f }, glm::vec3(1.0f), body);
    const glm::vec3 start = PositionOf(body);

    const auto setMaterials = [&](PhysicsMaterialID a, PhysicsMaterialID b)
    {
        left.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Material = a; });
        right.Patch<ColliderComponent>([&](ColliderComponent& collider) { collider.Material = b; });
    };

    SECTION("Both rough, it stays")
    {
        setMaterials(rough, rough);
        Steps(64);
        CHECK(IsAt(body, start, 0.1f));
    }

    SECTION("With a smooth one it slides, and turns around the rough one")
    {
        setMaterials(smooth, rough);
        Steps(64);
        CHECK_FALSE(IsAt(body, start, 0.1f));
        CHECK(std::abs(glm::dot(body.Get<TransformComponent>().Rotation, slope)) < 0.9999f);
    }
}

TEST_CASE_METHOD(Fixture, "A dynamic body stays where it is when its parent moves, and what isn't one follows", "[physics]")
{
    Settings.Gravity = {};
    const Entity parent = Create("Parent", {});
    SetScale(parent, glm::vec3(2.0f));
    const Entity dynamic = Crate("Dynamic", { 1.0f, 0.0f, 0.0f }, {}, parent);
    const Entity kinematic = Crate("Kinematic", { 0.0f, 10.0f, 0.0f }, { .Kinematic = true }, parent);
    const Entity still = Box("Still", { 0.0f, 20.0f, 0.0f }, glm::vec3(1.0f), parent);

    const auto push = [&](ScenePart&, crimson::Physics&)
    {
        parent.Patch<TransformComponent>([](TransformComponent& transform)
        {
            transform.Position.z += 0.5f;
            transform.Rotation = glm::normalize(glm::angleAxis(0.1f, kUp) * transform.Rotation);
        });
    };

    Steps(2);
    auto stage = GENERATE(&crimson::tests::GameCode::PreUpdate, &crimson::tests::GameCode::Fixed, &crimson::tests::GameCode::Update);
    Code().*stage = push;

    // Frames shorter and longer than a step
    for (const double frame : { 0.007, 0.02, 0.013, 0.004, 0.035 })
    {
        Playing().RunFrame(frame);
        CHECK(IsAt(dynamic, { 2.0f, 0.0f, 0.0f }, 0.001f));
        CHECK(dynamic.Get<TransformComponent>().Scale == glm::vec3(1.0f));
    }

    const glm::mat4 world = parent.Get<WorldTransformComponent>().Matrix;
    CHECK(IsAt(kinematic, glm::vec3(world * glm::vec4(0.0f, 10.0f, 0.0f, 1.0f)), 0.001f));
    CHECK(IsAt(still, glm::vec3(world * glm::vec4(0.0f, 20.0f, 0.0f, 1.0f)), 0.001f));

    // The simulation has them where they are seen
    Code().*stage = {};
    const Entity ball = Crate("Ball", PositionOf(still) + glm::vec3(-5.0f, 0.0f, 0.0f));
    Physics().SetVelocity(ball, { 10.0f, 0.0f, 0.0f });
    Steps(64);
    CHECK(PositionOf(ball).x < PositionOf(still).x);
}

TEST_CASE_METHOD(Fixture, "A dynamic body under another one isn't carried by it", "[physics]")
{
    Settings.Gravity = {};
    const Entity outer = Crate("Outer", {});
    const Entity between = Create("Between", { 0.0f, 3.0f, 0.0f }, outer);
    const Entity inner = Crate("Inner", { 0.0f, 0.0f, 0.0f }, {}, between);

    Physics().SetVelocity(outer, { 0.0f, 0.0f, 2.0f });
    Physics().SetAngularVelocity(outer, { 1.0f, 0.0f, 0.0f });

    for (int frame = 0; frame < 20; ++frame)
    {
        Playing().RunFrame(0.01);
        CHECK(IsAt(inner, { 0.0f, 3.0f, 0.0f }, 0.001f));
    }

    CHECK(PositionOf(outer).z > 0.3f);
}

TEST_CASE_METHOD(Fixture, "A kinematic body that moves in Fixed pushes, and is drawn between the steps", "[physics]")
{
    Settings.Gravity = {};
    const Entity pusher = Crate("Pusher", {}, { .Kinematic = true });
    const Entity crate = Crate("Crate", { 0.0f, 0.0f, 1.1f });

    const auto push = [&](ScenePart&, crimson::Physics&) { Move(pusher, pusher.Get<TransformComponent>().Position + glm::vec3(0.0f, 0.0f, 0.125f)); };
    Code().Fixed = push;
    Steps(4);
    CHECK(PositionOf(crate).z > 1.34f);
    CHECK(Physics().GetVelocity(crate).z == Approx(8.0f).margin(1.0f));
    CHECK(PositionOf(pusher).z == Approx(0.375f));

    // Half a step later it is half the way to where the last step put it
    Playing().RunFrame(kStep / 2.0);
    CHECK(PositionOf(pusher).z == Approx(0.4375f));

    // It stops where it is told last
    Code().Fixed = {};
    Steps(4);
    CHECK(PositionOf(pusher).z == 0.5f);
    CHECK(IsExactly(Physics().GetVelocity(pusher), glm::vec3(0.0f)));
}

TEST_CASE_METHOD(Fixture, "What is written while physics has the Transform is put back, with one error", "[physics]")
{
    Settings.Gravity = {};
    const Entity parent = Create("Parent", {});
    const Entity dynamic = Crate("Dynamic", {});
    const Entity kinematic = Crate("Kinematic", { 5.0f, 0.0f, 0.0f }, { .Kinematic = true });
    const Entity pushed = Crate("Pushed", { 5.0f, 0.0f, 1.5f });
    Steps(2);

    const LogCounter errors(LogLevel::Error, "wrote the Transform of");
    const LogCounter named(LogLevel::Error, "'Dynamic'");

    // Its own scale, another parent and what goes through Physics are no writes of the pose
    SetScale(dynamic, glm::vec3(0.5f));
    World.Entities().SetParent(dynamic, parent);
    World.Entities().SetParent(kinematic, parent);
    Physics().Teleport(dynamic, { 0.0f, 1.0f, 0.0f });
    Physics().SetRotation(kinematic, glm::angleAxis(1.0f, kUp));
    Steps(2);
    CHECK(errors.Count() == 0);

    Code().Update = [&](ScenePart&, crimson::Physics&)
    {
        Move(dynamic, { 0.0f, 0.0f, 9.0f });
        Move(kinematic, { 5.0f, 0.0f, 9.0f });
    };
    Steps(20);
    Code().Update = {};
    Steps(1);
    CHECK(IsAt(dynamic, { 0.0f, 1.0f, 0.0f }));
    CHECK(IsAt(kinematic, { 5.0f, 0.0f, 0.0f }));
    CHECK(IsAt(pushed, { 5.0f, 0.0f, 1.5f }));
    CHECK(errors.Count() == 2);
    CHECK(named.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "What is made can be pushed in the same system", "[physics]")
{
    Settings.Gravity = {};
    Entity bullet;
    Entity rock;

    Code().Update = [&](ScenePart& scene, crimson::Physics& physics)
    {
        bullet = scene.CreateEntity(scene.Top());
        CHECK(IsExactly(physics.GetVelocity(bullet), glm::vec3(0.0f)));
        bullet.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Type = ColliderShape::Sphere, .Radius = 0.1f } });
        bullet.Emplace<RigidBodyComponent>();
        physics.SetVelocity(bullet, { 0.0f, 0.0f, 32.0f });
        CHECK(IsExactly(physics.GetVelocity(bullet), glm::vec3(0.0f, 0.0f, 32.0f)));

        rock = scene.CreateEntity(scene.Top());
        Move(rock, { 5.0f, 0.0f, 0.0f });
        rock.Emplace<ColliderComponent>();
        rock.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Mass = 4.0f });
        physics.AddImpulse(rock, { 0.0f, 0.0f, 8.0f });
    };
    Steps(1);
    Code().Update = {};

    // Drawn one step late, and slowed down a little by the linear damping
    Steps(32);
    CHECK(PositionOf(bullet).z == Approx(15.5f).margin(0.5f));
    CHECK(PositionOf(rock).z == Approx(1.0f).margin(0.05f));

    // One that is let go of can be thrown at once
    const Entity held = Crate("Held", { 10.0f, 0.0f, 0.0f }, { .Kinematic = true });
    Steps(1);
    held.Patch<RigidBodyComponent>([](RigidBodyComponent& body) { body.Kinematic = false; });
    Physics().SetVelocity(held, { 0.0f, 0.0f, 8.0f });
    Steps(32);
    CHECK(PositionOf(held).z == Approx(3.875f).margin(0.1f));
}

TEST_CASE_METHOD(Fixture, "A teleport jumps, and the velocity stays", "[physics]")
{
    Settings.Gravity = {};
    const Entity crate = Crate("Crate", {});
    Physics().SetVelocity(crate, { 0.0f, 0.0f, 6.4f });
    Steps(4);

    Physics().Teleport(crate, { 100.0f, 0.0f, 0.0f });

    // Nowhere between the two, not even in a frame without a step
    Playing().RunFrame(kStep / 2.0);
    CHECK(IsExactly(PositionOf(crate), glm::vec3(100.0f, 0.0f, 0.0f)));

    Playing().RunFrame(kStep / 2.0);
    CHECK(PositionOf(crate).x == 100.0f);
    CHECK(PositionOf(crate).z == 0.0f);
    Steps(1);
    CHECK(PositionOf(crate).z == Approx(0.1f).margin(0.01f));
    CHECK(Physics().GetVelocity(crate).z == Approx(6.4f).margin(0.1f));
}

TEST_CASE_METHOD(Fixture, "A kinematic body that is teleported pushes nothing on its way", "[physics]")
{
    Settings.Gravity = {};
    const Entity pusher = Crate("Pusher", {}, { .Kinematic = true });
    const Entity crate = Crate("Crate", { 0.0f, 0.0f, 3.0f });
    Steps(1);

    Physics().Teleport(pusher, { 0.0f, 0.0f, 6.0f }, glm::identity<glm::quat>());
    Steps(8);
    CHECK(IsExactly(PositionOf(pusher), glm::vec3(0.0f, 0.0f, 6.0f)));
    CHECK(IsAt(crate, { 0.0f, 0.0f, 3.0f }));

}

TEST_CASE_METHOD(Fixture, "A body follows its components while the game runs, and keeps its velocity", "[physics]")
{
    Settings.Gravity = {};
    const Entity crate = Crate("Crate", {});
    Physics().SetVelocity(crate, { 0.0f, 0.0f, 1.0f });
    Steps(1);

    crate.Patch<RigidBodyComponent>([](RigidBodyComponent& body) { body.Mass = 10.0f; });
    crate.Patch<ColliderComponent>([](ColliderComponent& collider) { collider = { .Shape = { .Type = ColliderShape::Capsule, .Radius = 1.0f, .Height = 4.0f } }; });
    SetScale(crate, glm::vec3(0.5f));
    Steps(1);
    CHECK(Physics().GetVelocity(crate).z == Approx(1.0f).margin(0.01f));

    Physics().AddImpulse(crate, { 0.0f, 0.0f, 10.0f });
    CHECK(Physics().GetVelocity(crate).z == Approx(2.0f).margin(0.01f));

    // As large as the scale makes it: a radius of 0.5
    Box("Wall", { 0.0f, 0.0f, 3.0f });
    Steps(96);
    CHECK(PositionOf(crate).z == Approx(2.0f).margin(kRest));

    crate.Patch<RigidBodyComponent>([](RigidBodyComponent& body) { body.Kinematic = true; });
    Steps(1);
    const glm::vec3 position = PositionOf(crate);
    Steps(10);
    CHECK(IsExactly(PositionOf(crate), position));
}

TEST_CASE_METHOD(Fixture, "Pushing what physics doesn't move is an error, and nothing for what is gone or off", "[physics]")
{
    const Entity wall = Box("Wall", {});
    const Entity lift = Crate("Lift", { 5.0f, 0.0f, 0.0f }, { .Kinematic = true });
    const Entity off = Crate("Off", { 10.0f, 0.0f, 0.0f });
    off.Emplace<InactiveComponent>();
    const Entity gone = Crate("Gone", { 15.0f, 0.0f, 0.0f });
    World.DestroyEntity(gone);
    Steps(1);

    const LogCounter errors(LogLevel::Error, "isn't moved by physics");
    const LogCounter named(LogLevel::Error, "'Wall'");
    Physics().AddImpulse(wall, kUp);
    Steps(1);
    CHECK(errors.Count() == 1);
    CHECK(named.Count() == 1);
    Physics().SetVelocity(lift, kUp);
    CHECK(IsExactly(Physics().GetVelocity(lift), glm::vec3(0.0f)));
    Steps(1);
    CHECK(errors.Count() == 2);

    for (const Entity entity : { off, gone, Entity() })
    {
        Physics().AddForce(entity, kUp);
        Physics().SetVelocity(entity, kUp);
        Physics().Teleport(entity, kUp, glm::identity<glm::quat>());
        CHECK(IsExactly(Physics().GetVelocity(entity), glm::vec3(0.0f)));
    }

    CHECK(IsExactly(Physics().GetVelocity(wall), glm::vec3(0.0f)));
    Steps(1);
    CHECK(errors.Count() == 2);
}

TEST_CASE_METHOD(Fixture, "A rigid body that is added takes the colliders under it, and leaves them when it goes", "[physics]")
{
    Floor();
    const Entity group = Create("Group", { 0.0f, 5.0f, 0.0f });
    const Entity a = Box("A", { -1.0f, 0.0f, 0.0f }, glm::vec3(1.0f), group);
    const Entity b = Box("B", { 1.0f, 0.0f, 0.0f }, glm::vec3(1.0f), group);
    Steps(4);
    CHECK(IsAt(a, { -1.0f, 5.0f, 0.0f }));

    group.Emplace<RigidBodyComponent>();
    Physics().SetVelocity(group, {});
    Steps(200);
    CHECK(IsAt(group, { 0.0f, 0.5f, 0.0f }, kRest));

    group.Remove<RigidBodyComponent>();
    const Entity crate = Crate("Crate", { 1.0f, 3.0f, 0.0f });
    Steps(200);
    CHECK(IsAt(group, { 0.0f, 0.5f, 0.0f }, kRest));
    CHECK(IsAt(crate, { 1.0f, 1.5f, 0.0f }, 2.0f * kRest));

    // One of them on its own leaves the other
    group.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    b.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    Steps(1);
    World.DestroyEntity(b);
    Steps(100);
    CHECK(PositionOf(crate).y == Approx(0.5f).margin(kRest));
    CHECK(IsAt(a, { -1.0f, 0.5f, 0.0f }, kRest));
}

TEST_CASE_METHOD(Fixture, "What is switched off isn't in the simulation, and is again when it is switched on", "[physics]")
{
    const Entity floor = Floor();
    const Entity crate = Crate("Crate", { 0.0f, 0.5f, 0.0f });
    Steps(100);

    crate.Emplace<InactiveComponent>();
    floor.Emplace<InactiveComponent>();
    Steps(20);
    CHECK(IsAt(crate, { 0.0f, 0.5f, 0.0f }, kRest));

    // Falls, as the floor is still off
    crate.Remove<InactiveComponent>();
    Steps(16);
    CHECK(PositionOf(crate).y < 0.4f);

    Physics().Teleport(crate, { 0.0f, 0.6f, 0.0f });
    Physics().SetVelocity(crate, {});
    floor.Remove<InactiveComponent>();
    Steps(60);
    CHECK(IsAt(crate, { 0.0f, 0.5f, 0.0f }, kRest));
}

TEST_CASE_METHOD(Fixture, "A collider goes to the body it is put under", "[physics]")
{
    Floor();
    const Entity crate = Crate("Crate", { 0.0f, 0.5f, 0.0f });
    const Entity block = Box("Block", { 0.0f, 3.0f, 0.0f });
    Steps(4);
    CHECK(IsAt(block, { 0.0f, 3.0f, 0.0f }));

    // Now it hangs over one side, and tips the crate over
    Move(block, { 2.0f, 0.6f, 0.0f });
    REQUIRE(World.SetParent(block, crate));
    Steps(4);
    Physics().AddImpulse(crate, { 0.0f, 20.0f, 0.0f });
    Steps(10);
    CHECK(PositionOf(block).y > 1.5f);

    REQUIRE(World.SetParent(block, World.Entities().GetRoot()));
    const glm::vec3 position = PositionOf(block);
    Steps(100);
    CHECK(IsAt(block, position, 0.001f));
}

TEST_CASE_METHOD(Fixture, "A sleeping crate falls when what it is on goes or moves", "[physics]")
{
    const Entity floor = Floor();
    const Entity shelf = Box("Shelf", { 0.0f, 4.5f, 0.0f });
    const Entity crate = Crate("Crate", { 0.0f, 5.5f, 0.0f });
    Steps(200);
    REQUIRE(IsAt(crate, { 0.0f, 5.5f, 0.0f }, kRest));

    SECTION("Destroyed") { World.DestroyEntity(shelf); }
    SECTION("Moved") { Move(shelf, { 20.0f, 4.5f, 0.0f }); }
    SECTION("Without its collider") { shelf.Remove<ColliderComponent>(); }
    SECTION("Smaller") { shelf.Patch<ColliderComponent>([](ColliderComponent& collider) { collider.Shape.Size.y = 0.1f; }); }

    Steps(16);
    CHECK(PositionOf(crate).y < 5.4f);
    CHECK(floor);
}

TEST_CASE_METHOD(Fixture, "A lift that stands still sleeps with what lies on it, and both wake when it goes on", "[physics]")
{
    const Entity lift = Crate("Lift", {}, { .Kinematic = true });
    const Entity crate = Crate("Crate", { 0.0f, 1.0f, 0.0f });

    Code().Fixed = [&](ScenePart&, crimson::Physics&) { Move(lift, PositionOf(lift) + glm::vec3(0.0f, 0.0078125f, 0.0f)); };
    Steps(64);
    Code().Fixed = {};
    Steps(1);
    CHECK(IsStill(lift));

    // What Jolt still simulates on something has a tiny speed
    Steps(150);
    CHECK(IsStill(lift));
    CHECK(IsStill(crate));

    const float between = PositionOf(crate).y - PositionOf(lift).y;
    glm::vec3 step(0.0f);
    SECTION("Up") { step = { 0.0f, 0.015625f, 0.0f }; }
    SECTION("Down") { step = { 0.0f, -0.015625f, 0.0f }; }
    SECTION("Slower than what Jolt lets fall asleep") { step = { 0.0f, 0.0001f, 0.0f }; }

    Code().Fixed = [&](ScenePart&, crimson::Physics&) { Move(lift, PositionOf(lift) + step); };
    Steps(1);
    CHECK(Physics().GetVelocity(lift).y == Approx(step.y / kStep).epsilon(0.01));
    Steps(63);
    CHECK(PositionOf(crate).y - PositionOf(lift).y == Approx(between).margin(0.001));
}

TEST_CASE_METHOD(Fixture, "A sleeping lift wakes what lies on it however slowly it starts", "[physics]")
{
    // At a height of 0, where a float has room for a movement so small
    const Entity lift = Crate("Lift", {}, { .Kinematic = true });
    const Entity crate = Crate("Crate", { 0.0f, 1.0f, 0.0f });
    Steps(200);
    REQUIRE(IsStill(crate));

    constexpr float kSlow = 0.00000001f;
    Code().Fixed = [&](ScenePart&, crimson::Physics&) { Move(lift, PositionOf(lift) + glm::vec3(0.0f, kSlow, 0.0f)); };
    // The first step, where a woken crate has the lift's speed. Later the solver's noise is larger than that.
    Steps(1);
    CHECK(Physics().GetVelocity(crate).y > 0.5f * kSlow / static_cast<float>(kStep));
}

TEST_CASE_METHOD(Fixture, "A sleeping kinematic body wakes when its parent, SetRotation or its kind moves it", "[physics]")
{
    const Entity metro = Crate("Metro", {}, { .Kinematic = true });
    const Entity seat = Crate("Seat", { 3.0f, 0.0f, 0.0f }, { .Kinematic = true }, metro);
    const Entity crate = Crate("Crate", { 3.0f, 1.0f, 0.0f });
    Steps(200);
    REQUIRE(IsStill(seat));
    REQUIRE(IsStill(crate));

    SECTION("Its parent")
    {
        Code().Fixed = [&](ScenePart&, crimson::Physics&) { Move(metro, PositionOf(metro) + glm::vec3(0.0f, 0.015625f, 0.0f)); };
        Steps(64);
        CHECK(Physics().GetVelocity(seat).y == Approx(1.0f).epsilon(0.01));
        CHECK(Physics().GetVelocity(crate).y == Approx(1.0f).epsilon(0.01));
    }

    SECTION("SetRotation")
    {
        Physics().SetRotation(seat, glm::angleAxis(0.01f, kUp));
        Steps(1);
        CHECK(Physics().GetAngularVelocity(seat).y == Approx(0.64f).epsilon(0.01));
        Steps(1);
        CHECK(IsStill(seat));
    }

    SECTION("It is let go")
    {
        seat.Patch<RigidBodyComponent>([](RigidBodyComponent& body) { body.Kinematic = false; });
        Steps(32);
        CHECK(PositionOf(seat).y < -1.0f);
        CHECK(PositionOf(crate).y < 0.0f);
    }
}

TEST_CASE_METHOD(Fixture, "The bodies of an unloaded level go, and the others stay", "[physics]")
{
    Floor();
    const Entity crate = Crate("Crate", { 0.0f, 3.0f, 0.0f });
    const Entity level = Create("Level", {});
    Playing().AddScope(level);
    for (int index = 0; index < 10; ++index)
        Crate("Crate", { 0.0f, 0.5f + static_cast<float>(index), 5.0f }, {}, level);
    Box("Platform", { 0.0f, 1.0f, 0.0f }, glm::vec3(1.0f), level);

    Steps(200);
    CHECK(IsAt(crate, { 0.0f, 2.0f, 0.0f }, kRest));

    World.DestroyEntity(level);
    Steps(200);
    CHECK(IsAt(crate, { 0.0f, 0.5f, 0.0f }, kRest));
}

TEST_CASE_METHOD(Fixture, "A moving body keeps its scale", "[physics]")
{
    const auto [parentScale, scale] = GENERATE(
        std::pair(glm::vec3(1.0f), glm::vec3(0.3f)),
        std::pair(glm::vec3(1.7f), glm::vec3(1.0f, 2.0f, 3.0f)),
        std::pair(glm::vec3(1.0f), glm::vec3(-1.0f, 1.0f, 1.0f)),
        std::pair(glm::vec3(1.0f, -2.0f, 1.0f), glm::vec3(1.0f, 1.0f, -1.5f)),
        std::pair(glm::vec3(1.0f, 2.0f, 3.0f), glm::vec3(1.0f)));
    CAPTURE(parentScale.y, scale.x, scale.y, scale.z);

    Settings.Gravity = {};
    const Entity parent = Create("Parent", { 1.0f, 2.0f, 3.0f });
    SetScale(parent, parentScale);
    const Entity crate = Crate("Crate", { 1.0f, 0.0f, 0.0f }, {}, parent);
    SetScale(crate, scale);

    const glm::vec3 start = PositionOf(crate);
    const glm::vec3 up = UpOf(crate);
    Steps(1);
    CHECK(IsAt(crate, start));
    CHECK(glm::distance(UpOf(crate), up) < 0.001f);

    Physics().SetAngularVelocity(crate, { 0.3f, 1.0f, 0.2f });
    Steps(1000);
    CHECK(crate.Get<TransformComponent>().Scale == scale);
    CHECK(glm::length(crate.Get<TransformComponent>().Rotation) == Approx(1.0f));
    CHECK(IsAt(crate, start, 0.01f));
}

TEST_CASE_METHOD(Fixture, "A fast body doesn't pass a thin wall", "[physics]")
{
    Settings.Gravity = {};
    Box("Wall", { 0.0f, 0.0f, 5.0f }, { 10.0f, 10.0f, 0.05f });

    const auto shoot = [&](bool fast)
    {
        const Entity bullet = Create("Bullet", {});
        bullet.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Type = ColliderShape::Sphere, .Radius = 0.05f } });
        bullet.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Fast = fast });
        Physics().SetVelocity(bullet, { 0.0f, 0.0f, 300.0f });
        Steps(16);
        const float z = PositionOf(bullet).z;
        World.DestroyEntity(bullet);
        return z;
    };

    CHECK(shoot(true) < 5.0f);
    CHECK(shoot(false) > 5.0f);
}

TEST_CASE_METHOD(Fixture, "A mesh is exact without a dynamic body, and its hull with one", "[physics]")
{
    const MeshID plane = Assets().Load<Mesh>("engine/meshes/SM_Plane.obj");
    const MeshID ball = Assets().Load<Mesh>("engine/meshes/SM_Sphere.obj");
    REQUIRE(plane);
    REQUIRE(ball);

    const Entity ground = Create("Ground", {});
    ground.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Type = ColliderShape::Mesh, .Mesh = plane } });
    SetScale(ground, GENERATE(glm::vec3(2.0f, 1.0f, 2.0f), glm::vec3(-2.0f, 1.0f, 2.0f)));

    const Entity crate = Crate("Crate", { 0.0f, 1.0f, 0.0f });
    const Entity sphere = Create("Sphere", { 5.0f, 2.0f, 0.0f });
    sphere.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Type = ColliderShape::Mesh, .Mesh = ball } });
    sphere.Emplace<RigidBodyComponent>();
    SetScale(sphere, glm::vec3(2.0f));

    // An exact one that moves, and carries what is on it
    const Entity lift = Create("Lift", { 0.0f, 3.0f, 50.0f });
    lift.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Type = ColliderShape::Mesh, .Mesh = plane } });
    lift.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Kinematic = true });
    const Entity passenger = Crate("Passenger", { 0.0f, 3.5f, 50.0f });
    Code().Fixed = [&](ScenePart&, crimson::Physics&) { Move(lift, lift.Get<TransformComponent>().Position + glm::vec3(0.0f, 0.01f, 0.0f)); };

    Steps(150);
    CHECK(IsAt(crate, { 0.0f, 0.5f, 0.0f }, kRest));
    CHECK(PositionOf(sphere).y == Approx(1.0f).margin(0.05f));
    CHECK(PositionOf(passenger).y == Approx(PositionOf(lift).y + 0.5f).margin(0.05f));
}

TEST_CASE_METHOD(Fixture, "A collider without a usable shape is left out with one error", "[physics]")
{
    const LogCounter missing(LogLevel::Error, "'Statue' is left out: its mesh isn't loaded");
    const LogCounter flat(LogLevel::Error, "'Flat' is left out: its scale is 0");
    Floor();

    const MeshID cube = Assets().Database().Find<Mesh>("engine/meshes/SM_Cube.obj");
    REQUIRE(cube);
    REQUIRE_FALSE(Assets().Find(cube));

    const Entity body = Crate("Body", { 0.0f, 3.0f, 0.0f });
    const Entity statue = Create("Statue", { 0.0f, -1.0f, 0.0f }, body);
    statue.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Type = ColliderShape::Mesh, .Mesh = cube } });
    const Entity flatBox = Box("Flat", { 0.0f, -2.0f, 0.0f }, glm::vec3(1.0f), body);
    SetScale(flatBox, { 1.0f, 0.0f, 1.0f });

    // The rest of the body is there, also while the others move in it
    for (int step = 0; step < 200; ++step)
    {
        Move(statue, { 0.0f, -1.0f, 0.001f * static_cast<float>(step) });
        Steps(1);
    }
    CHECK(IsAt(body, { 0.0f, 0.5f, 0.0f }, kRest));
    CHECK(missing.Count() == 1);
    CHECK(flat.Count() == 1);

    // In place once it is loaded
    Move(statue, { 0.0f, -1.0f, 0.0f });
    Physics().Teleport(body, { 0.0f, 3.0f, 0.0f });
    Assets().Load(AssetID(cube));
    Steps(200);
    CHECK(IsAt(body, { 0.0f, 1.5f, 0.0f }, kRest));
    CHECK(missing.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "A body that is gone again before the next step leaves nothing behind", "[physics]")
{
    Settings.Gravity = {};
    const Entity ball = Crate("Ball", { 0.0f, 0.0f, -5.0f });
    Physics().SetVelocity(ball, { 0.0f, 0.0f, 10.0f });

    SECTION("With its entity")
    {
        const Entity crate = Crate("Crate", {});
        Physics().SetVelocity(crate, { 0.0f, 0.0f, 0.1f });
        World.DestroyEntity(crate);

        Steps(64);
        CHECK(PositionOf(ball).z > 4.0f);
    }

    SECTION("Without it, and its collider stands still again")
    {
        const Entity group = Create("Group", {});
        const Entity box = Box("Box", {}, glm::vec3(1.0f), group);
        Steps(1);
        group.Emplace<RigidBodyComponent>();
        Physics().SetVelocity(group, { 5.0f, 0.0f, 0.0f });
        group.Remove<RigidBodyComponent>();

        Steps(64);
        CHECK(PositionOf(ball).z < -0.9f);
        CHECK(IsAt(box, {}));
    }

    SECTION("Without it, and its collider is a part of the body above again")
    {
        const Entity outer = Crate("Outer", { 0.0f, 5.0f, 0.0f }, { .Kinematic = true });
        const Entity group = Create("Group", { 0.0f, -5.0f, 0.0f }, outer);
        Box("Box", {}, glm::vec3(1.0f), group);
        Steps(1);
        group.Emplace<RigidBodyComponent>();
        Physics().SetVelocity(group, { 5.0f, 0.0f, 0.0f });
        group.Remove<RigidBodyComponent>();

        Steps(64);
        CHECK(PositionOf(ball).z < -0.9f);

        // And leaves the ball's way with the outer one
        Physics().Teleport(outer, { 0.0f, 50.0f, 0.0f }, glm::identity<glm::quat>());
        Physics().SetVelocity(ball, { 0.0f, 0.0f, 10.0f });
        Steps(64);
        CHECK(PositionOf(ball).z > 4.0f);
    }
}

TEST_CASE_METHOD(Fixture, "A moving body that becomes kinematic stops", "[physics]")
{
    Settings.Gravity = {};
    const Entity crate = Crate("Crate", {});
    const Entity ahead = Crate("Ahead", { 0.0f, 0.0f, 3.0f });
    Physics().SetVelocity(crate, { 0.0f, 0.0f, 4.0f });
    Physics().SetAngularVelocity(crate, { 0.0f, 1.0f, 0.0f });
    Steps(4);

    crate.Patch<RigidBodyComponent>([](RigidBodyComponent& body) { body.Kinematic = true; });
    Steps(1);
    const glm::vec3 position = PositionOf(crate);

    Steps(100);
    CHECK(IsExactly(PositionOf(crate), position));
    CHECK(IsAt(ahead, { 0.0f, 0.0f, 3.0f }));
    CHECK(IsExactly(Physics().GetVelocity(crate), glm::vec3(0.0f)));
    CHECK(IsExactly(Physics().GetAngularVelocity(crate), glm::vec3(0.0f)));
}

TEST_CASE_METHOD(Fixture, "Asking for a body whose kind changes doesn't change what it does", "[physics]")
{
    Settings.Gravity = {};
    const bool becomesKinematic = GENERATE(false, true);
    CAPTURE(becomesKinematic);

    const Entity asked = Crate("Asked", {}, { .Kinematic = !becomesKinematic });
    const Entity other = Crate("Other", { 50.0f, 0.0f, 0.0f }, { .Kinematic = !becomesKinematic });

    if (becomesKinematic)
    {
        for (const Entity crate : { asked, other })
            Physics().SetVelocity(crate, { 0.0f, 0.0f, 8.0f });
    }
    else
    {
        Code().Fixed = [&](ScenePart&, crimson::Physics&)
        {
            for (const Entity crate : { asked, other })
                Move(crate, crate.Get<TransformComponent>().Position + glm::vec3(0.0f, 0.0f, 0.125f));
        };
    }

    // Between two steps, where the drawn pose isn't the exact one
    Steps(8);
    Playing().RunFrame(kStep / 4.0);

    Code().Fixed = {};
    Code().Update = [&](ScenePart&, crimson::Physics& physics)
    {
        for (const Entity crate : { asked, other })
            crate.Patch<RigidBodyComponent>([&](RigidBodyComponent& body) { body.Kinematic = becomesKinematic; });

        // The change counts in the step
        CHECK(physics.GetVelocity(asked).z == Approx(8.0f).margin(0.1f));
    };
    Playing().RunFrame(kStep / 4.0);
    Code().Update = {};

    Steps(10);
    CHECK(PositionOf(asked).z == Approx(PositionOf(other).z).margin(kExact));
    CHECK(Physics().GetVelocity(asked).z == Approx(Physics().GetVelocity(other).z).margin(kExact));
    CHECK(Physics().GetVelocity(other).z == Approx(becomesKinematic ? 0.0f : 8.0f).margin(0.2f));
}

TEST_CASE_METHOD(Fixture, "A body under an uneven parent that is turned from outside has the shape it is seen with", "[physics]")
{
    Floor();
    const Entity parent = Create("Parent", { 0.0f, 3.2f, 0.0f });
    SetScale(parent, { 1.0f, 4.0f, 1.0f });
    const Entity block = Crate("Block", {}, {}, parent);
    block.Patch<ColliderComponent>([](ColliderComponent& collider) { collider.Shape.Size = { 1.5f, 1.0f, 1.5f }; });
    Steps(1);

    // From a height of 4 to one of 6
    const auto turn = [&, isTurned = false](ScenePart&, crimson::Physics&) mutable
    {
        if (!std::exchange(isTurned, true))
            Physics().SetRotation(block, glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f)));
    };
    Code().*GENERATE(&crimson::tests::GameCode::Update, &crimson::tests::GameCode::Fixed) = turn;

    Steps(100);
    CHECK(PositionOf(block).y == Approx(3.0f).margin(kRest));
}

TEST_CASE("The edges of a mesh's convex hull are those of what a moving body collides with", "[physics]")
{
    // A cube with a point inside, which the hull leaves out
    Mesh mesh;
    for (int corner = 0; corner < 8; ++corner)
        mesh.Vertices.push_back({ .Position = { corner & 1 ? 1.0f : -1.0f, corner & 2 ? 2.0f : -2.0f, corner & 4 ? 3.0f : -3.0f } });

    mesh.Vertices.push_back({ .Position = glm::vec3(0.0f) });

    const std::vector<HullEdge> edges = HullEdgesOf(mesh);
    REQUIRE(edges.size() == 12);

    for (const HullEdge& edge : edges)
    {
        const glm::vec3 way = glm::abs(edge.To - edge.From);
        CHECK(std::abs(edge.From.x) == Catch::Approx(1.0f));
        CHECK((way.x > 0.1f) + (way.y > 0.1f) + (way.z > 0.1f) == 1);
    }
}
