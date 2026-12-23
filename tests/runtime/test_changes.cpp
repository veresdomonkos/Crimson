#include <catch2/catch_test_macros.hpp>

#include <vector>

#include <glm/glm.hpp>

#include <crimson/runtime/changes.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>

using namespace crimson;

namespace
{
    struct BodyComponent
    {
        float Fall = 1.0f;
    };

    void Describe(ComponentBuilder<BodyComponent>& body)
    {
        body.Named("body", "Body").Field("fall", &BodyComponent::Fall);
    }

    using Handles = std::vector<entt::entity>;

    // Who asks for the changes of a component in a whole scene
    template <typename T>
    class Reader
    {
    public:
        explicit Reader(Scene& scene)
            : m_changes(scene.Entities()), m_tracker(scene.Entities(), kTrackedType<T>, [this](entt::entity) { return &m_changes; }) {}

        // What is new since the last call
        void Read()
        {
            m_tracker.Take(m_changes);

            Added = HandlesOf(m_changes.Added());
            Changed = HandlesOf(m_changes.Changed());
            Removed.assign(m_changes.Removed().begin(), m_changes.Removed().end());
        }

        Handles Added;
        Handles Changed;
        Handles Removed;
    private:
        static Handles HandlesOf(auto entities)
        {
            Handles handles;
            for (const ConstEntity entity : entities)
                handles.push_back(entity.GetRaw());
            return handles;
        }

        Changes<T> m_changes;
        ChangeTracker m_tracker;
    };
}

static void Fall(Entity body)
{
    body.Patch<BodyComponent>([](BodyComponent& value) { value.Fall += 1.0f; });
}

TEST_CASE("What happened to a component since the last time is told once, as one thing", "[runtime]")
{
    Scene scene;
    const Entity body = scene.CreateEntity("Body");
    body.Emplace<BodyComponent>();

    Reader<BodyComponent> bodies(scene);
    bodies.Read();

    // The first time, all that are there
    CHECK(bodies.Added == Handles{ body.GetRaw() });
    CHECK(bodies.Changed.empty());

    SECTION("Nothing")
    {
        bodies.Read();
        CHECK(bodies.Added.empty());
        CHECK(bodies.Changed.empty());
        CHECK(bodies.Removed.empty());
    }

    SECTION("Changed, however often")
    {
        Fall(body);
        Fall(body);
        bodies.Read();
        CHECK(bodies.Added.empty());
        CHECK(bodies.Changed == Handles{ body.GetRaw() });
    }

    SECTION("Added, then changed")
    {
        const Entity other = scene.CreateEntity("Other");
        other.Emplace<BodyComponent>();
        Fall(other);
        bodies.Read();
        CHECK(bodies.Added == Handles{ other.GetRaw() });
        CHECK(bodies.Changed.empty());
    }

    SECTION("Added, then removed")
    {
        const Entity other = scene.CreateEntity("Other");
        other.Emplace<BodyComponent>();
        scene.DestroyEntity(other);
        bodies.Read();
        CHECK(bodies.Added.empty());
        CHECK(bodies.Removed.empty());
    }

    SECTION("Changed, then removed")
    {
        Fall(body);
        body.Remove<BodyComponent>();
        bodies.Read();
        CHECK(bodies.Changed.empty());
        CHECK(bodies.Removed == Handles{ body.GetRaw() });
    }

    SECTION("Removed, then added again")
    {
        body.Remove<BodyComponent>();
        body.Emplace<BodyComponent>();
        bodies.Read();
        CHECK(bodies.Removed == Handles{ body.GetRaw() });
        CHECK(bodies.Added == Handles{ body.GetRaw() });
    }

    SECTION("Destroyed, with a new entity in its slot")
    {
        const entt::entity gone = body.GetRaw();
        scene.DestroyEntity(body);
        const Entity next = scene.CreateEntity("Next");
        next.Emplace<BodyComponent>();
        REQUIRE(entt::to_entity(next.GetRaw()) == entt::to_entity(gone));

        bodies.Read();
        CHECK(bodies.Removed == Handles{ gone });
        CHECK(bodies.Added == Handles{ next.GetRaw() });
    }
}

TEST_CASE("Each who asks for changes sees all of them, also after not asking for a while", "[runtime]")
{
    Scene scene;
    const Entity body = scene.CreateEntity("Body");
    body.Emplace<BodyComponent>();

    Reader<BodyComponent> often(scene);
    Reader<BodyComponent> rarely(scene);
    often.Read();
    rarely.Read();

    Fall(body);
    often.Read();
    often.Read();
    CHECK(often.Changed.empty());

    rarely.Read();
    CHECK(rarely.Changed == Handles{ body.GetRaw() });
}

TEST_CASE("The world transform of what is under a moved entity has changed too", "[runtime]")
{
    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity child = scene.CreateEntity("Child", parent);
    scene.CreateEntity("Elsewhere");

    Reader<WorldTransformComponent> worlds(scene);
    worlds.Read();

    parent.Patch<TransformComponent>([](TransformComponent& transform) { transform.Position.x = 3.0f; });
    worlds.Read();
    CHECK(worlds.Changed == Handles{ parent.GetRaw(), child.GetRaw() });
}
