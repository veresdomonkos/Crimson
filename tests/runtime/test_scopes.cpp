#include <catch2/catch_test_macros.hpp>

#include <string>
#include <utility>
#include <vector>

#include <crimson/runtime/game.hpp>
#include <crimson/runtime/scene_part.hpp>
#include <crimson/runtime/system_registry.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_id.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>

#include "support/log_counter.hpp"

using namespace crimson;
using crimson::tests::LogCounter;

namespace
{
    // How often a system went through the entity
    struct VisitsComponent
    {
        int Count = 0;
    };

    void Describe(ComponentBuilder<VisitsComponent>& visits) { visits.Named("visits", "Visits"); }

    void Visit(ScenePart& scene)
    {
        for (const auto [entity, visits] : scene.Each<VisitsComponent>())
            entity.Patch<VisitsComponent>([](VisitsComponent& value) { ++value.Count; });
    }

    const System kVisit{ "Visit", Stage::Update, Visit };

    // What came into and went from the part of the scene
    struct Traffic
    {
        int Came = 0;
        int Went = 0;
    };

    void Describe(TypeBuilder<Traffic>& traffic) { traffic.Named("Traffic"); }

    void CountTraffic(const Changes<VisitsComponent>& entities, Traffic& traffic)
    {
        for ([[maybe_unused]] const ConstEntity entity : entities.Added())
            ++traffic.Came;
        traffic.Went += static_cast<int>(entities.Removed().size());
    }

    const System kCountTraffic{ "CountTraffic", Stage::Update, CountTraffic };

    // Notes when it goes
    template <int Number>
    struct Goes
    {
        std::vector<int>* Gone;

        explicit Goes(std::vector<int>& gone) : Gone(&gone) {}
        Goes(const Goes&) = delete;
        ~Goes() { Gone->push_back(Number); }
    };

    template <int Number>
    void Describe(TypeBuilder<Goes<Number>>& goes) { goes.Named("Goes"); }

    struct Unloading
    {
        Entity Level;
        std::vector<int>* Gone = nullptr;
        size_t GoneAfterDestroying = 0;
    };

    void Describe(TypeBuilder<Unloading>& unloading) { unloading.Named("Unloading"); }

    void UnloadItself(ScenePart& scene, Unloading& unloading, [[maybe_unused]] const Goes<1>& service)
    {
        scene.DestroyEntity(unloading.Level);
        unloading.GoneAfterDestroying = unloading.Gone->size();

        CHECK_FALSE(scene.Top());
        CHECK(scene.Each<VisitsComponent>().empty());
    }

    const System kUnloadItself{ "UnloadItself", Stage::Update, UnloadItself };

    // Wants to hold another entity
    struct HandComponent
    {
        ComponentID<VisitsComponent> Wants;
    };

    void Describe(ComponentBuilder<HandComponent>& hand) { hand.Named("hand", "Hand"); }

    void PickUp(ScenePart& scene, const Changes<HandComponent>& hands)
    {
        for (const ConstEntity hand : hands.Added())
        {
            if (const Entity wanted = scene.FindEntity(hand.Get<HandComponent>().Wants))
                CHECK(scene.SetParent(wanted, hand));
            else
                scene.GetEntity(hand).Remove<HandComponent>();
        }
    }

    const System kPickUp{ "PickUp", Stage::Update, PickUp };

    void FollowTransforms(const Changes<TransformComponent>&, const Changes<IdComponent>&) {}

    const System kFollowTransforms{ "FollowTransforms", Stage::Update, FollowTransforms };

    // Both of its Changes are of one component, so both have the same entities
    void CountTwice(const Changes<VisitsComponent>& first, const Changes<VisitsComponent>& second, Traffic& traffic)
    {
        CountTraffic(first, traffic);
        CountTraffic(second, traffic);
    }

    const System kCountTwice{ "CountTwice", Stage::Update, CountTwice };

    struct Mover
    {
        Entity What;
        Entity To;
    };

    void Describe(TypeBuilder<Mover>& mover) { mover.Named("Mover"); }

    void Move(ScenePart& scene, const Mover& mover) { scene.SetParent(mover.What, mover.To); }

    const System kMove{ "Move", Stage::Update, Move };

    void CountMoved(Traffic&, const Mover&) {}

    const System kCountMoved{ "CountMoved", Stage::Update, CountMoved };

    // Two scenes next to each other
    struct Fixture
    {
        Scene World;
        Entity Left = Level("Left");
        Entity Right = Level("Right");
        Game Running{ World };

        // An entity with one under it, both of which count visits
        Entity Level(std::string name)
        {
            const Entity top = World.CreateEntity(std::move(name));
            top.Emplace<VisitsComponent>();
            World.CreateEntity("Under", top).Emplace<VisitsComponent>();
            return top;
        }

        // Of the entity and of what is under it, which are the same
        int Visits(Entity top) const
        {
            const int count = top.Get<VisitsComponent>().Count;
            for (const entt::entity child : top.Get<RelationshipComponent>().Children)
                CHECK(World.GetEntity(child).Get<VisitsComponent>().Count == count);
            return count;
        }
    };
}

TEST_CASE_METHOD(Fixture, "A system works on what is under its scope, and one of the engine on everything", "[runtime]")
{
    CHECK(Running.AddScope(Left).AddSystem(kVisit));
    Running.AddScope(Right);

    Running.RunFrame(0.0);
    CHECK(Visits(Left) == 1);
    CHECK(Visits(Right) == 0);

    // It covers the one in the left scene, so that doesn't run a second time
    CHECK(Running.Engine().AddSystem(kVisit));
    Running.RunFrame(0.0);
    CHECK(Visits(Left) == 2);
    CHECK(Visits(Right) == 1);
}

TEST_CASE_METHOD(Fixture, "A service is found in the nearest scope that has it, and not in one next to it", "[runtime]")
{
    Scope& left = Running.AddScope(Left);
    Scope& right = Running.AddScope(Right);
    CHECK(&Running.ScopeOf(World.GetEntity(Left.Get<RelationshipComponent>().Children[0])) == &left);

    Traffic& ofLeft = left.AddService<Traffic>();
    CHECK(left.FindService<Traffic>() == &ofLeft);
    CHECK(right.FindService<Traffic>() == nullptr);

    Traffic ofEngine;
    Running.Engine().LendService(ofEngine);
    CHECK(left.FindService<Traffic>() == &ofLeft);
    CHECK(right.FindService<Traffic>() == &ofEngine);
    CHECK(right.FindService<Game>() == &Running);

    const LogCounter errors(LogLevel::Error, "has a Traffic already");
    CHECK(&left.AddService<Traffic>() == &ofLeft);
    CHECK(errors.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "A system that misses a service isn't turned on, and the error says what is missing", "[runtime]")
{
    const LogCounter errors(LogLevel::Error, "CountTraffic can't run: it needs Traffic,");
    Scope& left = Running.AddScope(Left);
    CHECK_FALSE(left.AddSystem(kCountTraffic));
    CHECK(errors.Count() == 1);

    Running.RunFrame(0.0);
    CHECK(errors.Count() == 1);

    // All that are missing are named, not only the first
    const LogCounter first(LogLevel::Error, "CountMoved can't run: it needs Traffic,");
    const LogCounter second(LogLevel::Error, "CountMoved can't run: it needs Mover,");
    CHECK_FALSE(left.AddSystem(kCountMoved));
    CHECK(first.Count() == 1);
    CHECK(second.Count() == 1);

    const Traffic& traffic = Running.Engine().AddService<Traffic>();
    CHECK(left.AddSystem(kCountTraffic));
    Running.RunFrame(0.0);
    CHECK(traffic.Came == 2);
}

TEST_CASE_METHOD(Fixture, "A scope that is moved away from a service its system needs waits until it is found again", "[runtime]")
{
    const LogCounter errors(LogLevel::Error, "CountTraffic can't run");
    const Traffic& traffic = Running.AddScope(Left).AddService<Traffic>();

    const Entity room = World.CreateEntity("Room", Left);
    Running.AddScope(room).AddSystem(kCountTraffic);

    World.SetParent(room, Right);
    room.Emplace<VisitsComponent>();
    Running.RunFrame(0.0);
    Running.RunFrame(0.0);
    CHECK(errors.Count() == 1);
    CHECK(traffic.Came == 0);

    World.SetParent(room, Left);
    Running.RunFrame(0.0);
    CHECK(traffic.Came == 1);
    CHECK(errors.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "A system whose scope is moved away from a service in the same stage doesn't run in it", "[runtime]")
{
    const LogCounter errors(LogLevel::Error, "CountTraffic can't run");
    const Traffic& traffic = Running.AddScope(Left).AddService<Traffic>();

    const Entity room = World.CreateEntity("Room", Left);
    room.Emplace<VisitsComponent>();
    Running.AddScope(room).AddSystem(kCountTraffic);

    Running.Engine().AddService<Mover>(room, Right);
    Running.Engine().AddSystem(kMove);
    Running.RunFrame(0.0);
    CHECK(traffic.Came == 0);
    CHECK(errors.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "A scope inside another with the same system is covered while it is there", "[runtime]")
{
    const Entity room = World.CreateEntity("Room", Left);
    room.Emplace<VisitsComponent>(Left.Get<VisitsComponent>());

    const Traffic& ofRoom = Running.AddScope(room).AddService<Traffic>();
    Running.ScopeOf(room).AddSystem(kCountTraffic);
    Running.RunFrame(0.0);
    CHECK(ofRoom.Came == 1);

    // The scope is put between the engine's and the room's, and what it covers leaves the room's
    const Traffic& ofLeft = Running.AddScope(Left).AddService<Traffic>();
    Running.ScopeOf(Left).AddSystem(kCountTraffic);
    Running.RunFrame(0.0);
    CHECK(ofLeft.Came == 3);
    CHECK(ofRoom.Came == 1);

    World.SetParent(room, World.GetRoot());
    Running.RunFrame(0.0);
    CHECK(ofLeft.Went == 1);
    CHECK(ofRoom.Went == 1);
    CHECK(ofRoom.Came == 2);
}

TEST_CASE_METHOD(Fixture, "A system that asks for the same changes twice gets them twice", "[runtime]")
{
    const Traffic& traffic = Running.Engine().AddService<Traffic>();
    Running.Engine().AddSystem(kCountTwice);
    Running.RunFrame(0.0);
    CHECK(traffic.Came == 8);
}

TEST_CASE_METHOD(Fixture, "A system that is turned on in another scope later only hears of what is in that", "[runtime]")
{
    const Traffic& ofLeft = Running.AddScope(Left).AddService<Traffic>();
    Running.ScopeOf(Left).AddSystem(kCountTraffic);
    Running.RunFrame(0.0);

    const Traffic& ofRight = Running.AddScope(Right).AddService<Traffic>();
    Running.ScopeOf(Right).AddSystem(kCountTraffic);
    World.CreateEntity("More", Right).Emplace<VisitsComponent>();
    Running.RunFrame(0.0);

    CHECK(ofLeft.Came == 2);
    CHECK(ofLeft.Went == 0);
    CHECK(ofRight.Came == 3);
}

TEST_CASE_METHOD(Fixture, "A system that is turned on again after every scope with it went starts anew", "[runtime]")
{
    const Traffic& traffic = Running.Engine().AddService<Traffic>();
    Running.AddScope(Left).AddSystem(kCountTraffic);
    Running.RunFrame(0.0);
    CHECK(traffic.Came == 2);

    World.DestroyEntity(Left);
    Running.RunFrame(0.0);
    World.CreateEntity("Next", Right).Emplace<VisitsComponent>();

    Running.AddScope(Right).AddSystem(kCountTraffic);
    Running.RunFrame(0.0);
    CHECK(traffic.Came == 5);
    CHECK(traffic.Went == 0);
}

TEST_CASE_METHOD(Fixture, "A system finds what a component refers to in its part of the scene, and not next to it", "[runtime]")
{
    Running.AddScope(Left).AddSystem(kPickUp);
    const Entity near = World.CreateEntity("Near", Left);
    const Entity wanted = World.CreateEntity("Wanted", Left);
    wanted.Emplace<VisitsComponent>();
    near.Emplace<HandComponent>(ComponentID<VisitsComponent>(wanted.Get<IdComponent>().Id));

    const Entity far = World.CreateEntity("Far", Left);
    far.Emplace<HandComponent>(ComponentID<VisitsComponent>(Right.Get<IdComponent>().Id));

    Running.RunFrame(0.0);
    CHECK(wanted.Get<RelationshipComponent>().Parent == near.GetRaw());
    CHECK(Right.Get<RelationshipComponent>().Parent == World.GetRoot().GetRaw());
    CHECK_FALSE(far.Has<HandComponent>());
}

TEST_CASE("Services go the last added first, and the deepest scope's before those above it", "[runtime]")
{
    std::vector<int> gone;
    Scene scene;
    const Entity level = scene.CreateEntity("Level");
    const Entity room = scene.CreateEntity("Room", level);

    const auto addServices = [&](Game& game)
    {
        game.Engine().AddService<Goes<1>>(gone);
        game.AddScope(level).AddService<Goes<2>>(gone);
        game.ScopeOf(level).AddService<Goes<3>>(gone);
        game.AddScope(room).AddService<Goes<4>>(gone);
    };

    SECTION("When the game stops")
    {
        {
            Game game(scene);
            addServices(game);
        }
        CHECK(gone == std::vector{ 4, 3, 2, 1 });
        CHECK(level);
    }

    SECTION("When a scene is unloaded")
    {
        Game game(scene);
        addServices(game);
        scene.DestroyEntity(level);
        CHECK(gone == std::vector{ 4, 3, 2 });
        CHECK(game.Engine().FindService<Goes<1>>());
    }
}

TEST_CASE("A second service of a type isn't made at all", "[runtime]")
{
    std::vector<int> gone;
    std::vector<int> ofSecond;
    const LogCounter errors(LogLevel::Error, "has a Goes already");

    Scene scene;
    Game game(scene);
    const Goes<1>& first = game.Engine().AddService<Goes<1>>(gone);
    CHECK(&game.Engine().AddService<Goes<1>>(ofSecond) == &first);
    CHECK(ofSecond.empty());
    CHECK(errors.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "A system that destroys its own scene finishes with its services, and the others stop", "[runtime]")
{
    std::vector<int> gone;
    Unloading& unloading = Running.Engine().AddService<Unloading>(Left, &gone);

    Scope& left = Running.AddScope(Left);
    left.AddService<Goes<1>>(gone);
    left.AddSystem(kUnloadItself);
    left.AddSystem(kVisit);
    Running.AddScope(Right).AddSystem(kVisit);

    Running.RunFrame(0.0);
    CHECK_FALSE(Left);
    CHECK(unloading.GoneAfterDestroying == 0);
    CHECK(gone == std::vector{ 1 });
    CHECK(Visits(Right) == 1);
}

TEST_CASE_METHOD(Fixture, "A scene whose own system follows what every entity has is destroyed between two frames", "[runtime]")
{
    Running.AddScope(Left).AddSystem(kFollowTransforms);
    Running.RunFrame(0.0);

    World.DestroyEntity(Left);
    Running.RunFrame(0.0);
    CHECK_FALSE(Left);
    CHECK(Right);
}

TEST_CASE("A system is found by its name once it is registered", "[runtime]")
{
    SystemRegistry systems;
    CHECK(systems.Find("Visit") == nullptr);

    systems.Register(kVisit);
    systems.Register(kCountTraffic);
    CHECK(systems.Find("Visit") == &kVisit);

    const LogCounter errors(LogLevel::Error, "There is a system named Visit already");
    const System other{ "Visit", Stage::Fixed, Visit };
    systems.Register(other);
    CHECK(errors.Count() == 1);
    CHECK(systems.Find("Visit") == &kVisit);
}

// What a system can't ask for doesn't compile
static_assert(SystemParameter<ScenePart&> && SystemParameter<const Changes<VisitsComponent>&> && SystemParameter<Traffic&> && SystemParameter<const Traffic&>);
static_assert(!SystemParameter<Traffic>);                   // a copy of a service
static_assert(!SystemParameter<Changes<VisitsComponent>&>); // changes are only read
static_assert(!SystemParameter<const VisitsComponent&>);    // a component is an entity's
static_assert(!TrackedComponent<Traffic>);                  // only a component has changes
static_assert(!TrackedComponent<RelationshipComponent>);
static_assert(!SystemParameter<std::vector<Entity>&>);      // not described
