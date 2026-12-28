#include <catch2/catch_test_macros.hpp>

#include <string>

#include <glm/glm.hpp>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/runtime/game.hpp>
#include <crimson/runtime/scene_part.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/scene_instances.hpp>

#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::SceneWith;
using crimson::tests::TempFolder;

// The small game of docs/architecture/running-a-game.md
namespace
{
    struct BulletComponent
    {
        glm::vec3 Speed{ 0.0f, 0.0f, -20.0f };
    };

    struct Score
    {
        int Gone = 0;
    };

    struct Levels
    {
        SceneID Next;
        Entity Current;
    };

    void Describe(ComponentBuilder<BulletComponent>& bullet) { bullet.Named("bullet", "Bullet").Export("speed", &BulletComponent::Speed); }
    void Describe(TypeBuilder<Score>& score) { score.Named("Score"); }
    void Describe(TypeBuilder<Levels>& levels) { levels.Named("Levels"); }

    void MoveBullets(ScenePart& scene, const Time& time)
    {
        for (const auto [bullet, flight, transform] : scene.Each<BulletComponent, TransformComponent>())
        {
            if (transform.Position.z < -100.0f)
                scene.DestroyEntity(bullet);
            else
                bullet.Patch<TransformComponent>([&](TransformComponent& value) { value.Position += flight.Speed * time.Delta; });
        }
    }

    void CountBullets(const Changes<BulletComponent>& bullets, Score& score)
    {
        score.Gone += static_cast<int>(bullets.Removed().size());
    }

    void StreamLevels(ScenePart& scene, AssetManager& assets, Levels& levels)
    {
        if (!levels.Next)
            return;

        if (levels.Current)
            scene.DestroyEntity(levels.Current);

        assets.Load(levels.Next);
        levels.Current = CreateSceneInstance(levels.Next, scene.Top(), assets, {});
        levels.Next = {};
    }

    const System kStreamLevels{ "StreamLevels", Stage::PreUpdate, StreamLevels };
    const System kMoveBullets{ "MoveBullets", Stage::Fixed, MoveBullets };
    const System kCountBullets{ "CountBullets", Stage::Update, CountBullets };

    // A scene file with that many bullets
    std::string Bullets(int count)
    {
        std::string bullets;
        for (int i = 0; i < count; ++i)
            bullets += std::string(i ? ", " : "") + R"({ "name": "Bullet", "bullet": {} })";
        return SceneWith(bullets);
    }

    int BulletsIn(const Scene& scene)
    {
        int count = 0;
        for ([[maybe_unused]] const entt::entity bullet : scene.View<BulletComponent>())
            ++count;
        return count;
    }
}

TEST_CASE("Levels are loaded and unloaded under a scene that keeps running", "[runtime]")
{
    TempFolder folder;
    folder.Write("gameplay.scene", Bullets(1));
    folder.Write("cave.scene", Bullets(3));
    folder.Write("forest.scene", Bullets(2));

    ProjectRuntime project{ GetEngineResources(), folder.Path(), {}, [](TypeRegistry& types) { types.Register<BulletComponent>(); } };
    AssetManager& assets = project.Assets();
    const SceneID cave = assets.Database().Find<SceneAsset>("cave.scene");
    const SceneID forest = assets.Database().Find<SceneAsset>("forest.scene");

    Scene scene;
    Game game(scene, { .Step = 0.25 });
    game.Engine().LendService(assets);
    game.Engine().AddSystem(kMoveBullets);

    const Entity gameplay = CreateSceneInstance(assets.Load<SceneAsset>("gameplay.scene"), scene.GetRoot(), assets, {});
    REQUIRE(gameplay);
    const ConstEntity player = scene.GetEntity(gameplay.Get<RelationshipComponent>().Children.at(0));

    Scope& scope = game.AddScope(gameplay);
    Score& score = scope.AddService<Score>();
    Levels& levels = scope.AddService<Levels>();
    REQUIRE(scope.AddSystem(kStreamLevels));
    REQUIRE(scope.AddSystem(kCountBullets));

    levels.Next = cave;
    game.RunFrame(0.25);
    CHECK(BulletsIn(scene) == 4);
    CHECK(score.Gone == 0);

    // A level can have a scope of its own, which goes with it
    const Entity loaded = levels.Current;
    game.AddScope(loaded).AddService<Score>();
    CHECK(game.ScopeOf(loaded).AddSystem(kMoveBullets)); // which the engine's covers
    game.RunFrame(0.25);

    levels.Next = forest;
    game.RunFrame(0.25);
    CHECK_FALSE(loaded);
    CHECK(BulletsIn(scene) == 3);
    CHECK(score.Gone == 3);

    // What is above ran all the time, and what was loaded since the last step only in that one
    CHECK(player.Get<TransformComponent>().Position.z == -15.0f);
    CHECK(scene.GetEntity(levels.Current.Get<RelationshipComponent>().Children.at(0)).Get<TransformComponent>().Position.z == -5.0f);

    scene.DestroyEntity(gameplay);
    game.RunFrame(0.25);
    CHECK(BulletsIn(scene) == 0);
}
