#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

#include <crimson/runtime/game.hpp>
#include <crimson/runtime/scene_part.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>

using namespace crimson;

namespace
{
    // What ran, in order
    struct Journal
    {
        std::vector<std::string> Lines;
        std::vector<Time> Times;
    };

    void Describe(TypeBuilder<Journal>& journal) { journal.Named("Journal"); }

    template <Stage When>
    void Note(const ScenePart& scene, const Time& time, Journal& journal)
    {
        static constexpr const char* kNames[] = { "PreUpdate", "PreFixed", "Fixed", "PostFixed", "Update", "PostUpdate" };

        const auto* name = scene.Top().TryGet<NameComponent>();
        journal.Lines.push_back(std::string(kNames[static_cast<size_t>(When)]) + (name ? " " + name->Name : ""));
        journal.Times.push_back(time);
    }

    const System kNotePreUpdate{ "NotePreUpdate", Stage::PreUpdate, Note<Stage::PreUpdate> };
    const System kNotePreFixed{ "NotePreFixed", Stage::PreFixed, Note<Stage::PreFixed> };
    const System kNoteFixed{ "NoteFixed", Stage::Fixed, Note<Stage::Fixed> };
    const System kNotePostFixed{ "NotePostFixed", Stage::PostFixed, Note<Stage::PostFixed> };
    const System kNoteUpdate{ "NoteUpdate", Stage::Update, Note<Stage::Update> };
    const System kNotePostUpdate{ "NotePostUpdate", Stage::PostUpdate, Note<Stage::PostUpdate> };

    // Runs before the others where it is on
    void NoteFirst(Journal& journal) { journal.Lines.push_back("First"); }

    const System kNoteFirst{ "NoteFirst", Stage::Update, NoteFirst };

    struct BulletComponent {};
    struct EnemyComponent {};

    void Describe(ComponentBuilder<BulletComponent>& bullet) { bullet.Named("bullet", "Bullet"); }
    void Describe(ComponentBuilder<EnemyComponent>& enemy) { enemy.Named("enemy", "Enemy"); }

    struct Shots
    {
        std::vector<entt::entity> Bullets; // each time one was gone through
        std::vector<Entity> Targets;       // destroyed one by one
    };

    void Describe(TypeBuilder<Shots>& shots) { shots.Named("Shots"); }

    // Each bullet makes another one, destroys a target, and then itself
    void Shoot(ScenePart& scene, Shots& shots)
    {
        for (const auto [bullet, transform] : scene.Each<BulletComponent, TransformComponent>())
        {
            shots.Bullets.push_back(bullet.GetRaw());
            scene.CreateEntity("Next", scene.Top()).Emplace<BulletComponent>();

            if (!shots.Targets.empty())
            {
                scene.DestroyEntity(shots.Targets.back());
                shots.Targets.pop_back();
            }

            scene.DestroyEntity(bullet);
        }
    }

    const System kShoot{ "Shoot", Stage::Update, Shoot };

    void FindEnemies(const ScenePart& scene, Shots& shots)
    {
        shots.Bullets.clear();
        for (const auto [enemy, transform] : scene.Each<EnemyComponent, TransformComponent>(entt::exclude<BulletComponent>))
            shots.Bullets.push_back(enemy.GetRaw());
    }

    const System kFindEnemies{ "FindEnemies", Stage::Update, FindEnemies };

    struct DeadComponent {};

    void Describe(ComponentBuilder<DeadComponent>& dead) { dead.Named("dead", "Dead"); }

    // The first enemy takes all others with it
    void Explode(const ScenePart& scene, Shots& shots)
    {
        for (const auto [enemy, transform] : scene.Each<EnemyComponent, TransformComponent>(entt::exclude<DeadComponent>))
        {
            shots.Bullets.push_back(enemy.GetRaw());
            for (const Entity target : shots.Targets)
            {
                if (target != enemy && !target.Has<DeadComponent>())
                    target.Emplace<DeadComponent>();
            }
        }
    }

    const System kExplode{ "Explode", Stage::Update, Explode };
}

TEST_CASE("The stages of a frame run in order, and in each the engine's scope before those under it", "[runtime]")
{
    Scene scene;
    const Entity level = scene.CreateEntity("Level");
    const Entity room = scene.CreateEntity("Room", level);

    Game game(scene, { .Step = 0.25, .LongestFrame = 1.0 });
    const Journal& journal = game.Engine().AddService<Journal>();

    // The deepest first, and the last stage first, which doesn't matter
    game.AddScope(room).AddSystem(kNoteUpdate);
    game.AddScope(level).AddSystem(kNoteFirst);
    game.ScopeOf(level).AddSystem(kNoteFixed);

    for (const System* system : { &kNotePostUpdate, &kNotePostFixed, &kNotePreFixed, &kNotePreUpdate })
        game.Engine().AddSystem(*system);

    game.RunFrame(0.5);
    CHECK(journal.Lines == std::vector<std::string>{ "PreUpdate", "PreFixed", "Fixed Level", "PostFixed", "PreFixed", "Fixed Level", "PostFixed",
        "First", "Update Room", "PostUpdate" });
}

TEST_CASE("The fixed stages run once for each step that is due", "[runtime]")
{
    Scene scene;
    Game game(scene, { .Step = 0.25, .LongestFrame = 1.0 });
    Journal& journal = game.Engine().AddService<Journal>();
    game.Engine().AddSystem(kNoteFixed);
    game.Engine().AddSystem(kNoteUpdate);

    const auto run = [&](double seconds)
    {
        journal = {};
        game.RunFrame(seconds);
        return journal.Times;
    };

    SECTION("What isn't a whole step is kept for the next frame")
    {
        const std::vector<Time> first = run(0.125);
        REQUIRE(first.size() == 1);
        CHECK(first[0].Delta == 0.125f);
        CHECK(first[0].StepFraction == 0.5f);

        const std::vector<Time> second = run(0.1875);
        REQUIRE(second.size() == 2);
        CHECK(second[0].Delta == 0.25f);
        CHECK(second[0].Elapsed == 0.0);
        CHECK(second[1].Delta == 0.1875f);
        CHECK(second[1].Elapsed == 0.125);
        CHECK(second[1].StepFraction == 0.25f);
    }

    SECTION("A long frame has more than one")
    {
        const std::vector<Time> times = run(0.75);
        REQUIRE(times.size() == 4);
        CHECK(times[2].Elapsed == 0.5);
    }

    SECTION("One that is too long counts as the longest")
    {
        const std::vector<Time> times = run(60.0);
        REQUIRE(times.size() == 5);
        CHECK(times[4].Delta == 1.0f);
    }
}

TEST_CASE("A step that isn't an exact number runs once for each frame as long as it", "[runtime]")
{
    Scene scene;
    Game game(scene, { .Step = 0.01 });
    const Journal& journal = game.Engine().AddService<Journal>();
    game.Engine().AddSystem(kNoteFixed);

    for (int i = 0; i < 1000; ++i)
        game.RunFrame(0.01);

    CHECK(journal.Lines.size() == 1000);
}

TEST_CASE("A loop creates and destroys any entity at once, and goes through none twice", "[runtime]")
{
    Scene scene;
    const Entity level = scene.CreateEntity("Level");

    Game game(scene);
    Shots& shots = game.Engine().AddService<Shots>();
    game.AddScope(level).AddSystem(kShoot);

    // With many bullets elsewhere the scope's own list is the shorter one, which targets are in too
    SECTION("Through the scope's entities")
    {
        for (int i = 0; i < 100; ++i)
            scene.CreateEntity("Elsewhere").Emplace<BulletComponent>();
    }

    SECTION("Through the ones that have the component")
    {
        for (int i = 0; i < 100; ++i)
            scene.CreateEntity("Rock", level);
    }

    std::vector<entt::entity> bullets;
    for (int i = 0; i < 6; ++i)
    {
        shots.Targets.push_back(scene.CreateEntity("Target", level));

        const Entity bullet = scene.CreateEntity("Bullet", level);
        bullet.Emplace<BulletComponent>();
        bullets.push_back(bullet.GetRaw());
    }

    // The first target is a bullet too, which is gone before its turn or after it
    const Entity shot = scene.GetEntity(bullets.back());
    shots.Targets.push_back(shot);
    game.RunFrame(0.0);

    std::ranges::sort(shots.Bullets);
    CHECK(std::ranges::adjacent_find(shots.Bullets) == shots.Bullets.end());
    CHECK(shots.Bullets.size() >= 5);
    CHECK(std::ranges::includes(bullets, shots.Bullets));
    CHECK_FALSE(shot);
}

TEST_CASE("A loop leaves out what got an excluded component in it, also the first time there is one", "[runtime]")
{
    Scene scene;
    Game game(scene);
    Shots& shots = game.Engine().AddService<Shots>();
    game.Engine().AddSystem(kExplode);

    for (int i = 0; i < 3; ++i)
    {
        shots.Targets.push_back(scene.CreateEntity("Enemy"));
        shots.Targets.back().Emplace<EnemyComponent>();
    }

    game.RunFrame(0.0);
    CHECK(shots.Bullets.size() == 1);
}

TEST_CASE("Each gives the same entities whether the scope or the component has fewer", "[runtime]")
{
    Scene scene;
    const Entity level = scene.CreateEntity("Level");
    const Entity room = scene.CreateEntity("Room", level);
    const Entity near = scene.CreateEntity("Near", level);
    const Entity far = scene.CreateEntity("Far", room);
    const Entity armed = scene.CreateEntity("Armed", room);

    for (const Entity enemy : { near, far, armed, scene.CreateEntity("Next door") })
        enemy.Emplace<EnemyComponent>();
    armed.Emplace<BulletComponent>();

    Game game(scene);
    Shots& shots = game.Engine().AddService<Shots>();
    game.AddScope(level).AddSystem(kFindEnemies);
    game.AddScope(room);

    const auto find = [&]
    {
        game.RunFrame(0.0);
        std::ranges::sort(shots.Bullets);
        return shots.Bullets;
    };

    std::vector<entt::entity> expected{ near.GetRaw(), far.GetRaw() };
    std::ranges::sort(expected);

    CHECK(find() == expected);

    for (int i = 0; i < 100; ++i)
        scene.CreateEntity("Enemy elsewhere").Emplace<EnemyComponent>();
    CHECK(find() == expected);
}
