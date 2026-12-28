#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <functional>
#include <vector>

#include <crimson/runtime/next/all.hpp>
#include <crimson/runtime/next/behaviour.hpp>
#include <crimson/runtime/next/game.hpp>
#include <crimson/runtime/next/query.hpp>
#include <crimson/runtime/next/scope.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/types/class_builder.hpp>

using namespace crimson;
using namespace crimson::next;

namespace
{
    struct EnemyComponent
    {
        int Hits = 0;
    };

    struct FrozenComponent {};

    void Describe(ComponentBuilder<EnemyComponent>& enemy) { enemy.Named("enemy", "Enemy"); }
    void Describe(ComponentBuilder<FrozenComponent>& frozen) { frozen.Named("frozen", "Frozen"); }

    class Guard : public Behaviour {};

    void Describe(BehaviourBuilder<Guard>& guard) { guard.Named("guard", "Guard"); }

    using Enemies = Query<const EnemyComponent, TransformComponent, Without<FrozenComponent>>;

    // Does what the test says in Update, with what is in its scope
    class Commander : public EntryPoint
    {
    public:
        Enemies* Under = nullptr;
        All<Guard>* Guards = nullptr;
        std::function<void(Commander&)> OnUpdate;

        void Update() override
        {
            if (OnUpdate)
                OnUpdate(*this);
        }

        // The ones that it goes through, sorted
        [[nodiscard]] std::vector<entt::entity> Found() const
        {
            std::vector<entt::entity> found;
            Under->Each([&](Entity entity, const EnemyComponent&, TransformComponent&) { found.push_back(entity.GetRaw()); });
            std::ranges::sort(found);
            return found;
        }

        [[nodiscard]] std::vector<entt::entity> FoundGuards() const
        {
            std::vector<entt::entity> found;
            for (const Guard& guard : *Guards)
                found.push_back(guard.GetEntity().GetRaw());
            std::ranges::sort(found);
            return found;
        }
    };

    void Describe(ClassBuilder<Commander>& commander) { commander.Named("Commander").Inject(&Commander::Under).Inject(&Commander::Guards); }

    class CommandScope : public Scope
    {
    public:
        Commander* Made = nullptr;

        void Configure(Builder& builder) override
        {
            Made = &builder.Add<Commander>();
            builder.Add<Enemies>();
            builder.Add<All<Guard>>();
        }
    };

    void Describe(ScopeBuilder<CommandScope>& scope) { scope.Named("commandScope", "Command Scope"); }

    std::vector<entt::entity> Sorted(std::vector<Entity> entities)
    {
        std::vector<entt::entity> handles;
        for (const Entity entity : entities)
            handles.push_back(entity.GetRaw());
        std::ranges::sort(handles);
        return handles;
    }

    // Two levels next to each other, with a room in the left one. The left level, the room and the whole scene each have a commander.
    struct Fixture
    {
        Scene World;
        Entity Left = World.CreateEntity("Left");
        Entity Room = World.CreateEntity("Room", Left);
        Entity Right = World.CreateEntity("Right");
        CommandScope& OfAll = World.GetRoot().Emplace<CommandScope>();
        CommandScope& OfLeft = Left.Emplace<CommandScope>();
        CommandScope& OfRoom = Room.Emplace<CommandScope>();
        Game Running{ World };

        Entity Enemy(Entity parent)
        {
            const Entity enemy = World.CreateEntity("Enemy", parent);
            enemy.Emplace<EnemyComponent>();
            enemy.Emplace<Guard>();
            return enemy;
        }

        void Start()
        {
            Running.Start();
            Running.RunFrame(0.0);
        }
    };
}

TEST_CASE_METHOD(Fixture, "A query and an All have what is under their scope, wherever it was made and moves", "[runtime]")
{
    const Entity inLeft = Enemy(Left);
    const Entity inRoom = Enemy(Room);
    const Entity inRight = Enemy(Right);
    Start();

    const auto check = [&](const CommandScope& scope, const std::vector<Entity>& expected)
    {
        CHECK(scope.Made->Found() == Sorted(expected));
        CHECK(scope.Made->FoundGuards() == Sorted(expected));
    };

    check(OfAll, { inLeft, inRoom, inRight });
    check(OfLeft, { inLeft, inRoom });
    check(OfRoom, { inRoom });

    // Made later, alone and with what is under it
    const Entity later = Enemy(inRoom);
    World.SetParent(inRoom, Right);
    Running.RunFrame(0.0);
    check(OfAll, { inLeft, inRoom, inRight, later });
    check(OfLeft, { inLeft });
    check(OfRoom, {});

    // The room itself, with its own scope
    World.SetParent(inRoom, Room);
    World.SetParent(Room, World.GetRoot());
    Running.RunFrame(0.0);
    check(OfLeft, { inLeft });
    check(OfRoom, { inRoom, later });

    inRoom.Destroy();
    check(OfAll, { inLeft, inRight });
    check(OfRoom, {});
}

TEST_CASE_METHOD(Fixture, "A query leaves out what is off, has what it is without, or lacks a component", "[runtime]")
{
    const Entity enemy = Enemy(Left);
    const Entity off = Enemy(Left);
    const Entity frozen = Enemy(Left);
    World.CreateEntity("Rock", Left);
    off.Emplace<InactiveComponent>();
    frozen.Emplace<FrozenComponent>();
    Start();

    CHECK(OfLeft.Made->Found() == Sorted({ enemy }));
    CHECK(OfLeft.Made->FoundGuards() == Sorted({ enemy, frozen }));

    off.Remove<InactiveComponent>();
    Running.RunFrame(0.0);
    CHECK(OfLeft.Made->FoundGuards() == Sorted({ enemy, off, frozen }));
}

TEST_CASE_METHOD(Fixture, "What a query writes is announced, and what it only reads isn't", "[runtime]")
{
    const Entity enemy = Enemy(Left);
    const Entity gun = World.CreateEntity("Gun", enemy);
    Start();

    struct Follower
    {
        int Changes = 0;
        void OnAdded(entt::entity) {}
        void OnChanged(entt::entity) { ++Changes; }
        void OnRemoved(entt::entity) {}
    };

    Follower enemies;
    World.Entities().Follow<EnemyComponent>(enemies);

    OfLeft.Made->Under->Each([](Entity, const EnemyComponent&, TransformComponent& transform) { transform.Position.x = 5.0f; });
    CHECK(gun.Get<WorldTransformComponent>().Matrix[3].x == 5.0f);
    CHECK(enemies.Changes == 0);

    World.Entities().Unfollow<EnemyComponent>(enemies);
}

TEST_CASE_METHOD(Fixture, "A loop can make, destroy, freeze and take apart what it goes through", "[runtime]")
{
    std::vector<Entity> enemies;
    for (int i = 0; i < 8; ++i)
        enemies.push_back(Enemy(Left));
    Start();

    int visited = 0;
    int guards = 0;
    OfLeft.Made->OnUpdate = [&](Commander& self)
    {
        // The first one takes half of the others away, each in another way, and makes as many
        self.Under->Each([&](Entity entity, const EnemyComponent&, TransformComponent&)
        {
            if (visited++ > 0)
                return;

            std::vector<Entity> others = enemies;
            std::erase(others, entity);
            others[0].Destroy();
            others[1].Remove<EnemyComponent>();
            others[2].Emplace<FrozenComponent>();
            others[3].Destroy();
            for (int i = 0; i < 4; ++i)
                Enemy(Left);
        });

        for ([[maybe_unused]] const Guard& guard : *self.Guards)
            ++guards;
    };

    Running.RunFrame(0.0);
    OfLeft.Made->OnUpdate = {};
    CHECK(visited == 4);
    CHECK(guards == 6); // the new ones don't run yet

    CHECK(OfLeft.Made->Found().size() == 8);
    CHECK(OfLeft.Made->FoundGuards().size() == 10);
}

// What a query can't ask for doesn't compile
static_assert(QueryPart<TransformComponent> && QueryPart<const TransformComponent> && QueryPart<FrozenComponent> && QueryPart<Without<FrozenComponent>>);
static_assert(QueryPart<const WorldTransformComponent>);
static_assert(!QueryPart<WorldTransformComponent>); // which only the scene writes
static_assert(!QueryPart<Guard>);                   // which All is for
