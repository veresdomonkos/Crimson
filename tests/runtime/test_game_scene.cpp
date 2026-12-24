#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>
#include <utility>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/runtime/game.hpp>
#include <crimson/runtime/game_scene.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene_asset.hpp>

#include "support/health_components.hpp"
#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::HealthBarComponent;
using crimson::tests::HealthComponent;
using crimson::tests::SceneWith;
using crimson::tests::TempFolder;
using crimson::tests::WrittenScene;

namespace
{
    Entity Child(Scene& scene, ConstEntity parent, size_t index)
    {
        return scene.GetEntity(parent.Get<RelationshipComponent>().Children.at(index));
    }

    StartScene StartOf(const Scene& scene, SceneID asset)
    {
        return { scene.GetRoot(), scene.GetSettings(), asset };
    }
}

TEST_CASE("A started scene is a copy of the open one under an empty root", "[game scene]")
{
    TempFolder temp;
    temp.Write("crate.scene", SceneWith(R"({ "name": "Lid" })"));
    temp.Write("level.scene", SceneWith(R"({ "name": "Crate", "instance": "crate.scene" })"));
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    assetsRuntime.Types().Register<HealthComponent>();
    assetsRuntime.Types().Register<HealthBarComponent>();
    AssetManager& assets = assetsRuntime.Assets();

    const SceneID id = assets.Load<SceneAsset>("level.scene");
    Scene open;
    open.Open(assets.Get(id), assets, id);

    // Edits that no file has yet
    const Entity camera = open.CreateEntity("Camera");
    camera.Emplace<CameraComponent>();
    SceneSettings settings = open.GetSettings();
    settings.MainCamera = CameraID(camera.Get<IdComponent>().Id);
    open.SetSettings(settings);

    const Entity bar = open.CreateEntity("Bar");
    const Entity player = open.CreateEntity("Player");
    player.Emplace<HealthComponent>(3, ComponentID<HealthBarComponent>(bar.Get<IdComponent>().Id));
    bar.Emplace<HealthBarComponent>(ComponentID<HealthComponent>(player.Get<IdComponent>().Id));

    const std::string before = WrittenScene(assets, open);

    Scene game;
    const std::array scenes{ StartOf(open, id) };
    OpenGameScene(game, scenes, assets);

    REQUIRE(game.GetRoot().Get<RelationshipComponent>().Children.size() == 1);
    const Entity top = Child(game, game.GetRoot(), 0);
    CHECK(top.Get<IdComponent>().Id == open.GetRoot().Get<IdComponent>().Id);
    CHECK(game.GetRoot().Get<IdComponent>().Id != top.Get<IdComponent>().Id);

    const Entity crate = Child(game, top, 0);
    REQUIRE(crate.Get<RelationshipComponent>().Children.size() == 1);
    CHECK(Child(game, crate, 0).Get<NameComponent>().Name == "Lid");

    CHECK(game.GetSettings() == open.GetSettings());
    CHECK(game.FindEntity(game.GetSettings().MainCamera));

    const Entity copy = game.FindEntity(player.Get<IdComponent>().Id);
    REQUIRE(copy);
    CHECK(game.FindEntity(copy.Get<HealthComponent>().ShownBy).Get<NameComponent>().Name == "Bar");

    CHECK(WrittenScene(assets, open) == before);
}

TEST_CASE("Each scene a game starts with is under the one before, and can have a scope of its own", "[game scene]")
{
    TempFolder temp;
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    Scene root;
    root.CreateEntity("Manager");
    Scene level;
    level.CreateEntity("Rock");

    SceneSettings settings = level.GetSettings();
    settings.Environment.Exposure = 7.0f;
    level.SetSettings(settings);

    Scene scene;
    const std::array scenes{ StartOf(root, {}), StartOf(level, {}) };
    OpenGameScene(scene, scenes, assets);

    const Entity first = Child(scene, scene.GetRoot(), 0);
    REQUIRE(first.Get<RelationshipComponent>().Children.size() == 2);
    const Entity second = Child(scene, first, 1);
    CHECK(first.Get<IdComponent>().Id == std::as_const(root).GetRoot().Get<IdComponent>().Id);
    CHECK(second.Get<IdComponent>().Id == std::as_const(level).GetRoot().Get<IdComponent>().Id);
    CHECK(scene.GetSettings() == settings);

    Game game(scene);
    Scope& above = game.AddScope(first);
    Scope& below = game.AddScope(second);
    CHECK(&above != &game.Engine());
    CHECK(&below != &above);
}
