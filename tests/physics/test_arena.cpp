#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/physics/physics.hpp>
#include <crimson/physics/physics_components.hpp>
#include <crimson/game/all.hpp>
#include <crimson/game/behaviour.hpp>
#include <crimson/game/game.hpp>
#include <crimson/game/input.hpp>
#include <crimson/game/message.hpp>
#include <crimson/game/query.hpp>
#include <crimson/game/reactive.hpp>
#include <crimson/game/scope.hpp>
#include <crimson/game/spawner.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson/reflection/class_builder.hpp>

#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"
#include "support/test_game.hpp"

using namespace crimson;
using crimson::tests::FakePhysics;
using crimson::tests::TempFolder;
using crimson::tests::TestGame;

// A small game, as one would be written: arenas that work alone, each with turrets, a wave of enemies, a kill counter and a player's
// health. The guide's Game code explains its parts.
namespace
{
    // A message
    struct EnemyDied
    {
        int Reward = 10;
    };

    // Plain data, for what there are thousands of
    struct BulletComponent
    {
        glm::vec3 Speed{ 0.0f, 0.0f, -64.0f };
    };

    void Describe(ComponentBuilder<BulletComponent>& bullet) { bullet.Named("bullet", "Bullet").Export("speed", &BulletComponent::Speed); }

    // A model, which only itself writes
    class PlayerHealth
    {
    public:
        Reactive<int, PlayerHealth> Points{ 100 };
        Event<> Died;

        void Damage(int amount)
        {
            Points = Points - amount;
            if (Points <= 0)
                Died.Send();
        }
    };

    void Describe(TypeBuilder<PlayerHealth>& health) { health.Named("Player Health"); }

    // Shows the model
    class HealthBar : public Behaviour
    {
    public:
        int Shown = 0;
        bool IsRed = false;

        void OnConnected() override
        {
            m_health->Points.Subscribe(this, &HealthBar::Show);
            m_health->Died.Subscribe(this, &HealthBar::TurnRed);
        }
    private:
        PlayerHealth* m_health = nullptr;

        void Show(int points) { Shown = points; }
        void TurnRed() { IsRed = true; }

        friend void Describe(BehaviourBuilder<HealthBar>& bar) { bar.Named("healthBar", "Health Bar").Inject(&HealthBar::m_health); }
    };

    // Dies when something hits it hard enough, and hurts the player where it gets
    class Enemy : public Behaviour
    {
    public:
        float Strength = 5.0f;

        void OnConnected() override
        {
            m_physics->OnCollisionEnter(this, &Enemy::Hit);
            m_physics->OnTriggerEnter(this, &Enemy::Arrive);
        }
    private:
        Physics* m_physics = nullptr;
        Publisher<EnemyDied>* m_died = nullptr;
        PlayerHealth* m_health = nullptr;

        void Hit(const Collision& hit)
        {
            if (hit.Speed <= Strength)
                return;

            m_died->Publish({});
            Destroy();
        }

        void Arrive(const Trigger&)
        {
            m_health->Damage(60);
            Destroy();
        }

        friend void Describe(BehaviourBuilder<Enemy>& enemy)
        {
            enemy.Named("enemy", "Enemy").Export("strength", &Enemy::Strength).Inject(&Enemy::m_physics).Inject(&Enemy::m_died).Inject(&Enemy::m_health);
        }
    };

    // Fires at what is in front of it while the player holds the button
    class Turret : public Behaviour
    {
    public:
        float Range = 20.0f;
        InputButton Fire = default_actions::kJump;

        void BeforePhysics() override
        {
            const Entity self = GetEntity();
            if (!m_input->Held(Fire) || !m_physics->Raycast(Get(m_transform).Position, { 0.0f, 0.0f, -1.0f }, Range))
                return;

            SceneEntities& scene = *self.GetEntities();
            scene.Create(EntityID::Generate(), self).Emplace<BulletComponent>();
        }
    private:
        const Physics* m_physics = nullptr;
        const Input* m_input = nullptr;
        ComponentID<TransformComponent> m_transform;

        friend void Describe(BehaviourBuilder<Turret>& turret)
        {
            turret.Named("turret", "Turret").Export("range", &Turret::Range).Export("fire", &Turret::Fire)
                .Inject(&Turret::m_physics).Inject(&Turret::m_input).Require(&Turret::m_transform);
        }
    };

    // Rules over many things
    using FlyingBullets = Query<const BulletComponent, TransformComponent>;

    class BulletMover : public EntryPoint
    {
    public:
        void BeforePhysics() override
        {
            m_bullets->Each([this](Entity entity, const BulletComponent& bullet, TransformComponent& transform)
            {
                if (transform.Position.z < -4.0f)
                    entity.Destroy();
                else
                    transform.Position += bullet.Speed * m_time->Delta;
            });
        }
    private:
        FlyingBullets* m_bullets = nullptr;
        const Time* m_time = nullptr;

        friend void Describe(ClassBuilder<BulletMover>& mover)
        {
            mover.Named("Bullet Mover").Inject(&BulletMover::m_bullets).Inject(&BulletMover::m_time);
        }
    };

    class KillCounter : public EntryPoint
    {
    public:
        int Kills = 0;
        void OnConnected() override { m_died->Subscribe(this, &KillCounter::Count); }
    private:
        Subscriber<EnemyDied>* m_died = nullptr;
        void Count(const EnemyDied&) { ++Kills; }

        friend void Describe(ClassBuilder<KillCounter>& counter) { counter.Named("Kill Counter").Inject(&KillCounter::m_died); }
    };

    class WaveSpawner : public EntryPoint
    {
    public:
        explicit WaveSpawner(SceneID enemy) : m_enemy(enemy) {}

        void Update() override
        {
            if (m_enemies->Empty())
                m_spawner->Spawn(m_enemy, { 0.0f, 0.5f, -10.0f });
        }
    private:
        SceneID m_enemy;
        All<Enemy>* m_enemies = nullptr;
        Spawner* m_spawner = nullptr;

        friend void Describe(ClassBuilder<WaveSpawner>& waves)
        {
            waves.Named("Wave Spawner").Inject(&WaveSpawner::m_enemies).Inject(&WaveSpawner::m_spawner);
        }
    };

    class ArenaScope : public Scope
    {
    public:
        SceneID EnemyScene;

        // For the test to look at
        PlayerHealth* Health = nullptr;
        KillCounter* Counter = nullptr;

        void Configure(ScopeContents& contents) override
        {
            Health = &contents.Add<PlayerHealth>();
            Counter = &contents.Add<KillCounter>();
            contents.Add<WaveSpawner>(EnemyScene);
            contents.Add<BulletMover>();
            contents.Add<All<Enemy>>();
            contents.Add<FlyingBullets>();
            contents.AddMessage<EnemyDied>();
        }
    };

    void Describe(ScopeBuilder<ArenaScope>& arena) { arena.Named("arenaScope", "Arena").Export("enemy", &ArenaScope::EnemyScene); }

    struct ArenaFiles : TempFolder
    {
        ArenaFiles()
        {
            Write("enemy.scene", tests::SceneOf(R"({ "id": "00000000-0000-4000-8000-0000000000e0", "enemy": { "strength": 5.0 },
                "collider": {}, "rigidBody": {} })"));
            Write("arena.scene", tests::SceneOf(R"({ "id": "00000000-0000-4000-8000-0000000000a0", "arenaScope": { "enemy": "enemy.scene" }, "children": [
                { "name": "Turret", "turret": {} },
                { "name": "Bar", "healthBar": {} },
                { "name": "Floor", "position": [0, -0.5, 0], "collider": { "shape": { "size": [100, 1, 100] } } } ] })"));
        }
    };

    struct Fixture
    {
        ArenaFiles Files;
        ProjectRuntime Project{ GetEngineResources(), [](TypeRegistry& types)
        {
            RegisterEngineTypes(types);
            types.Register<BulletComponent>();
            types.Register<HealthBar>();
            types.Register<Enemy>();
            types.Register<Turret>();
            types.Register<ArenaScope>();
        }, Files.Path() };

        // As the editor places a scene in another
        Entity PlaceArena(Scene& scene)
        {
            AssetManager& assets = Project.Assets();
            return CreateSceneInstance(assets.Load<SceneAsset>("arena.scene"), scene.GetRoot(), assets, {});
        }

        static Entity Child(Entity parent, std::string_view name)
        {
            for (const entt::entity handle : parent.Get<RelationshipComponent>().Children)
            {
                const Entity child = parent.GetEntities()->GetEntity(handle);
                if (const auto* named = child.TryGet<NameComponent>(); named && named->Name == name)
                    return child;
            }

            return {};
        }

        static int BulletsIn(const Scene& scene)
        {
            int count = 0;
            for ([[maybe_unused]] const entt::entity bullet : scene.View<BulletComponent>())
                ++count;
            return count;
        }
    };
}

TEST_CASE_METHOD(Fixture, "Two arenas play next to each other, each with its own enemies, kills and health", "[physics][arena]")
{
    TestGame game;
    game.TopScope().Add(Project.Assets());
    game.UseInput();
    FakePhysics& physics = game.UseFakePhysics();

    const Entity left = PlaceArena(game.World);
    const Entity right = PlaceArena(game.World);
    game.Step();

    const auto killsIn = [](Entity arena) { return arena.Get<ArenaScope>().Counter->Kills; };

    // Each spawned its own first enemy
    const Entity leftEnemy = Child(left, "enemy");
    REQUIRE(leftEnemy);
    REQUIRE(Child(right, "enemy"));

    SECTION("A hard hit kills an enemy, which counts there, and the next one comes")
    {
        game.Step();
        physics.Collide(leftEnemy, 1.0f);
        CHECK(leftEnemy);
        physics.Collide(leftEnemy, 8.0f);
        CHECK_FALSE(leftEnemy);
        CHECK(killsIn(left) == 1);
        CHECK(killsIn(right) == 0);

        game.Step();
        CHECK(Child(left, "enemy"));
    }

    SECTION("What gets through hurts the player there, and the bar shows it")
    {
        const HealthBar& bar = Child(left, "Bar").Get<HealthBar>();
        CHECK(bar.Shown == 100);

        for (int enemy = 0; enemy < 2; ++enemy)
        {
            game.Step();
            physics.GoIn(left, Child(left, "enemy"));
            game.Step();
        }

        CHECK(bar.Shown == -20);
        CHECK(bar.IsRed);
        CHECK(Child(right, "Bar").Get<HealthBar>().Shown == 100);
        CHECK(killsIn(left) == 0);
    }

    SECTION("The turrets fire while the button is held and something is in range, and the bullets fly and end")
    {
        game.Press(KeyPosition::Space);
        game.Step();
        CHECK(BulletsIn(game.World) == 0);

        physics.Hit = PhysicsHit{ .Body = leftEnemy, .Collider = leftEnemy, .Point = {}, .Normal = {}, .Distance = 10.0f, .Material = {} };
        game.Step(2);
        CHECK(BulletsIn(game.World) == 4);

        game.Release(KeyPosition::Space);
        game.Step(10);
        CHECK(BulletsIn(game.World) == 0);
    }

    SECTION("One that is unloaded takes all of its own with it, and the other goes on")
    {
        left.Destroy();
        game.Step(3);
        CHECK_FALSE(leftEnemy);

        game.Physics().Collide(Child(right, "enemy"), 8.0f);
        CHECK(killsIn(right) == 1);
    }
}

TEST_CASE_METHOD(Fixture, "The arena plays with the real physics", "[physics][arena]")
{
    constexpr double kStep = GameTiming{}.Step;

    Scene world;
    const Entity arena = PlaceArena(world);
    const Entity rock = world.CreateEntity("Rock");
    rock.Patch<TransformComponent>([](TransformComponent& transform) { transform.Position = { 0.0f, 8.0f, -10.0f }; });
    rock.Emplace<ColliderComponent>();
    rock.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Mass = 20.0f });

    tests::FakeWindow window;
    const WindowInput devices;
    const std::unique_ptr<Game> game = MakeGame(world, { .Assets = Project.Assets(), .Input = devices, .Window = window,
                                                         .Actions = input_actions::Starter(), .Physics = physics_settings::Starter() });
    game->Start();

    // The enemy only stands on the floor, until the rock lands on it
    const KillCounter& counter = *arena.Get<ArenaScope>().Counter;
    for (int step = 0; step < 32; ++step)
        game->RunFrame(kStep);
    CHECK(counter.Kills == 0);

    for (int step = 0; step < 64; ++step)
        game->RunFrame(kStep);
    CHECK(counter.Kills >= 1); // and maybe on the next one too, which comes to the same place
}
