#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/project/project_runtime.hpp>
#include <crimson/asset_manager/assets/scene.hpp>
#include <crimson/scene/scene_instances.hpp>

#include "support/engine_resources.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace
{
    std::string SceneWith(std::string_view entities)
    {
        return R"({ "version": 1, "entities": [ )" + std::string(entities) + " ] }";
    }

    std::string InstanceOf(std::string_view name, std::string_view path)
    {
        return R"({ "name": ")" + std::string(name) + R"(", "instance": ")" + std::string(path) + R"(" })";
    }

    Entity Child(Scene& scene, Entity parent, size_t index)
    {
        return scene.GetEntity(parent.GetComponent<RelationshipComponent>().Children.at(index));
    }

    struct Fixture
    {
        TempFolder Temp;

        // A scene that is loaded and expanded, as the editor opens one
        Scene& Open(AssetManager& assets, std::string_view path) const
        {
            const SceneID id = assets.Load<Scene>(path);
            REQUIRE(id);

            Scene& scene = assets.Edit(id);
            ExpandSceneInstances(scene, assets, id);
            return scene;
        }
    };
}

TEST_CASE_METHOD(Fixture, "An instance's entities are copies of its scene's, which can't be changed", "[scene instances]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "name": "Lid", "position": [0, 1, 0], "children": [ { "name": "Knob" } ] }, { "name": "Base" })"));
    Temp.Write("level.scene", SceneWith(R"({ "name": "Here", "position": [5, 0, 0], "instance": "crate.scene" })"));
    ProjectRuntime assetsRuntime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    Scene& scene = Open(assets, "level.scene");

    // Loading the scene loaded what it uses
    CHECK(assets.Find(assets.Database().Find<Scene>("crate.scene")));

    REQUIRE(scene.GetRoots().size() == 1);
    const Entity root = scene.GetEntity(scene.GetRoots()[0]);

    CHECK(root.GetComponent<NameComponent>().Name == "Here");
    CHECK(root.GetComponent<SceneInstanceComponent>().Scene == assets.Database().Find<Scene>("crate.scene"));
    CHECK_FALSE(root.HasComponent<InstancedComponent>());

    REQUIRE(root.GetComponent<RelationshipComponent>().Children.size() == 2);

    const Entity lid = Child(scene, root, 0);
    CHECK(lid.GetComponent<NameComponent>().Name == "Lid");
    CHECK(lid.GetComponent<TransformComponent>().Position == glm::vec3(0.0f, 1.0f, 0.0f));
    CHECK(lid.HasComponent<InstancedComponent>());
    CHECK(Child(scene, lid, 0).HasComponent<InstancedComponent>());

    SECTION("Expanding again does nothing")
    {
        const size_t entities = scene.GetRegistry().storage<entt::entity>().size();
        ExpandSceneInstances(scene, assets, assets.Database().Find<Scene>("level.scene"));

        CHECK(scene.GetRegistry().storage<entt::entity>().size() == entities);
        CHECK(root.GetComponent<RelationshipComponent>().Children.size() == 2);
    }

    SECTION("The source is only read, so it still has its own entities")
    {
        const Scene* source = assets.Find(assets.Database().Find<Scene>("crate.scene"));
        REQUIRE(source);
        CHECK(source->GetRoots().size() == 2);
    }

    SECTION("Emptying it leaves the entity with its reference")
    {
        EmptySceneInstance(root, scene);

        CHECK(root.GetComponent<RelationshipComponent>().Children.empty());
        CHECK(root.HasComponent<SceneInstanceComponent>());

        // And it fills again when the scene is expanded
        ExpandSceneInstances(scene, assets, assets.Database().Find<Scene>("level.scene"));
        CHECK(root.GetComponent<RelationshipComponent>().Children.size() == 2);
    }
}

TEST_CASE_METHOD(Fixture, "An instance inside an instance is expanded from its own source", "[scene instances]")
{
    Temp.Write("knob.scene", SceneWith(R"({ "name": "Knob" })"));
    Temp.Write("lid.scene", SceneWith(R"({ "name": "Lid" }, )" + InstanceOf("Handle", "knob.scene")));
    Temp.Write("level.scene", SceneWith(InstanceOf("Crate", "lid.scene")));
    ProjectRuntime assetsRuntime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    Scene& scene = Open(assets, "level.scene");

    const Entity crate = scene.GetEntity(scene.GetRoots()[0]);
    REQUIRE(crate.GetComponent<RelationshipComponent>().Children.size() == 2);

    const Entity handle = Child(scene, crate, 1);
    CHECK(handle.GetComponent<NameComponent>().Name == "Handle");
    CHECK(handle.HasComponent<SceneInstanceComponent>());
    CHECK(handle.HasComponent<InstancedComponent>());

    REQUIRE(handle.GetComponent<RelationshipComponent>().Children.size() == 1);
    CHECK(Child(scene, handle, 0).GetComponent<NameComponent>().Name == "Knob");
}

TEST_CASE_METHOD(Fixture, "A new instance is named after its file and placed under the parent", "[scene instances]")
{
    Temp.Write("props/crate.scene", SceneWith(R"({ "name": "Lid" })"));
    ProjectRuntime assetsRuntime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const SceneID crate = assets.Load<Scene>("props/crate.scene");

    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity instance = CreateSceneInstance(crate, scene, parent, assets.Types(), assets, {});

    REQUIRE(instance);
    CHECK(instance.GetComponent<NameComponent>().Name == "crate");
    CHECK(instance.GetComponent<RelationshipComponent>().Parent == parent.GetHandle());
    CHECK(instance.GetComponent<RelationshipComponent>().Children.size() == 1);

    CHECK_FALSE(CreateSceneInstance(SceneID{}, scene, {}, assets.Types(), assets, {}));
}

TEST_CASE_METHOD(Fixture, "A scene containing itself doesn't go on forever", "[scene instances]")
{
    Temp.Write("self.scene", SceneWith(InstanceOf("Me", "self.scene")));
    Temp.Write("a.scene", SceneWith(InstanceOf("B", "b.scene")));
    Temp.Write("b.scene", SceneWith(InstanceOf("A", "a.scene")));
    ProjectRuntime assetsRuntime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    SECTION("In itself")
    {
        const LogCounter errors(LogLevel::Error, "contains itself");
        Scene& scene = Open(assets, "self.scene");

        const Entity root = scene.GetEntity(scene.GetRoots()[0]);
        CHECK(root.HasComponent<SceneInstanceComponent>());
        CHECK(root.GetComponent<RelationshipComponent>().Children.empty());
        CHECK(errors.Count() == 1);
    }

    SECTION("Through another scene")
    {
        const LogCounter errors(LogLevel::Error, "contains itself");
        Scene& scene = Open(assets, "a.scene");

        const Entity b = scene.GetEntity(scene.GetRoots()[0]);
        REQUIRE(b.GetComponent<RelationshipComponent>().Children.size() == 1);
        CHECK(Child(scene, b, 0).GetComponent<RelationshipComponent>().Children.empty());
        CHECK(errors.Count() >= 1);
    }

    SECTION("It can't be dropped in to begin with")
    {
        Temp.Write("host.scene", SceneWith(""));
        Temp.Write("uses_host.scene", SceneWith(InstanceOf("Host", "host.scene")));
        assets.Refresh();

        const SceneID host = assets.Load<Scene>("host.scene");
        const SceneID usesHost = assets.Load<Scene>("uses_host.scene");

        CHECK(SceneUses(usesHost, host, assets));
        CHECK_FALSE(SceneUses(host, usesHost, assets));

        Scene scene;
        const LogCounter errors(LogLevel::Error, "contain itself");
        CHECK_FALSE(CreateSceneInstance(host, scene, {}, assets.Types(), assets, host));
        CHECK_FALSE(CreateSceneInstance(usesHost, scene, {}, assets.Types(), assets, host));
        CHECK(CreateSceneInstance(host, scene, {}, assets.Types(), assets, usesHost));
        CHECK(scene.GetRoots().size() == 1);
        CHECK(errors.Count() == 2);
    }
}

TEST_CASE_METHOD(Fixture, "An instance whose source can't be used stays an entity with its reference", "[scene instances]")
{
    SECTION("A broken file")
    {
        Temp.Write("broken.scene", "{ not json");
        Temp.Write("level.scene", SceneWith(InstanceOf("Crate", "broken.scene")));

        const LogCounter errors(LogLevel::Error, "");
        ProjectRuntime assetsRuntime(tests::GetEngineResources(), Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();

        Scene& scene = Open(assets, "level.scene");

        REQUIRE(scene.GetRoots().size() == 1);
        const Entity root = scene.GetEntity(scene.GetRoots()[0]);
        CHECK(root.GetComponent<SceneInstanceComponent>().Scene == assets.Database().Find<Scene>("broken.scene"));
        CHECK(root.GetComponent<RelationshipComponent>().Children.empty());
        CHECK(errors.Count() > 0);
    }

    SECTION("A missing file")
    {
        Temp.Write("level.scene", SceneWith(InstanceOf("Crate", "gone.scene")));
        ProjectRuntime assetsRuntime(tests::GetEngineResources(), Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();

        Scene& scene = Open(assets, "level.scene");

        REQUIRE(scene.GetRoots().size() == 1);
        const Entity root = scene.GetEntity(scene.GetRoots()[0]);
        CHECK(root.GetComponent<NameComponent>().Name == "Crate");
        REQUIRE(root.HasComponent<SceneInstanceComponent>());
        CHECK(assets.Database().IsMissing(root.GetComponent<SceneInstanceComponent>().Scene));

        // Written by hand as a path, so it is written back that way
        CHECK(assets.WriteAsset<Scene>(scene).find(R"("instance": "gone.scene")") != std::string::npos);
    }
}

TEST_CASE_METHOD(Fixture, "A changed source shows when the instance is expanded again", "[scene instances]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "name": "Lid" })"));
    Temp.Write("level.scene", SceneWith(InstanceOf("Here", "crate.scene")));
    ProjectRuntime assetsRuntime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    Scene& scene = Open(assets, "level.scene");
    const Entity root = scene.GetEntity(scene.GetRoots()[0]);
    REQUIRE(root.GetComponent<RelationshipComponent>().Children.size() == 1);

    Temp.Write("crate.scene", SceneWith(R"({ "name": "Only" }, { "name": "Other" })"));
    REQUIRE(assets.Reimport(assets.Database().Find<Scene>("crate.scene")));

    EmptySceneInstance(root, scene);
    ExpandSceneInstances(scene, assets, assets.Database().Find<Scene>("level.scene"));

    REQUIRE(root.GetComponent<RelationshipComponent>().Children.size() == 2);
    CHECK(Child(scene, root, 0).GetComponent<NameComponent>().Name == "Only");
}
