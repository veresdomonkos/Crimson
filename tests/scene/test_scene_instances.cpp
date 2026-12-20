#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson/scene/scene_observer.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "support/log_counter.hpp"
#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::SaveScene;
using crimson::tests::TempFolder;
using crimson::tests::WrittenScene;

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
        return scene.GetEntity(parent.Get<RelationshipComponent>().Children.at(index));
    }

    // Counts what the scene tells it
    class CountingObserver final : public SceneObserver
    {
    public:
        void BeforeComponentWrite(Entity, const TypeInfo&) override { ++Told; }
        void BeforePlaceWrite(Entity) override { ++Told; }
        void AfterCreate(Entity) override { ++Told; }
        void BeforeDestroy(Entity) override { ++Told; }
        void BeforeSettingsWrite() override { ++Told; }

        int Told = 0;
    };

    struct Fixture
    {
        TempFolder Temp;

        // The open scene, which a scene file is opened into
        Scene Live;

        // A scene that is loaded and opened with its instances expanded, as the editor opens one
        Scene& Open(AssetManager& assets, std::string_view path)
        {
            const SceneID id = assets.Load<SceneAsset>(path);
            REQUIRE(id);

            Live.Open(assets.Get(id), assets, id);
            return Live;
        }
    };
}

TEST_CASE_METHOD(Fixture, "An instance's entities are copies of its scene's, which can't be changed", "[scene instances]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "name": "Lid", "position": [0, 1, 0], "children": [ { "name": "Knob" } ] }, { "name": "Base" })"));
    Temp.Write("level.scene", SceneWith(R"({ "name": "Here", "position": [5, 0, 0], "instance": "crate.scene" })"));
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    Scene& scene = Open(assets, "level.scene");

    // Loading the scene loaded what it uses
    CHECK(assets.Find(assets.Database().Find<SceneAsset>("crate.scene")));

    REQUIRE(scene.GetRoots().size() == 1);
    const Entity root = scene.GetEntity(scene.GetRoots()[0]);

    CHECK(root.Get<NameComponent>().Name == "Here");
    CHECK(root.Get<SceneInstanceComponent>().Scene == assets.Database().Find<SceneAsset>("crate.scene"));
    CHECK_FALSE(root.Has<InstancedComponent>());

    REQUIRE(root.Get<RelationshipComponent>().Children.size() == 2);

    const Entity lid = Child(scene, root, 0);
    CHECK(lid.Get<NameComponent>().Name == "Lid");
    CHECK(lid.Get<TransformComponent>().Position == glm::vec3(0.0f, 1.0f, 0.0f));
    CHECK(lid.Has<InstancedComponent>());
    CHECK(Child(scene, lid, 0).Has<InstancedComponent>());

    SECTION("Expanding again does nothing")
    {
        const size_t entities = std::ranges::distance(scene.View<IdComponent>());
        ExpandSceneInstances(scene, assets, assets.Database().Find<SceneAsset>("level.scene"));

        CHECK(std::ranges::distance(scene.View<IdComponent>()) == entities);
        CHECK(root.Get<RelationshipComponent>().Children.size() == 2);
    }

    SECTION("The source is only read, so it still has its own entities")
    {
        const SceneAsset* source = assets.Find(assets.Database().Find<SceneAsset>("crate.scene"));
        REQUIRE(source);
        CHECK(source->Entities.GetRoots().size() == 2);
    }

    SECTION("Emptying it leaves the entity with its reference")
    {
        EmptySceneInstance(root, scene);

        CHECK(root.Get<RelationshipComponent>().Children.empty());
        CHECK(root.Has<SceneInstanceComponent>());

        // And it fills again when the scene is expanded
        ExpandSceneInstances(scene, assets, assets.Database().Find<SceneAsset>("level.scene"));
        CHECK(root.Get<RelationshipComponent>().Children.size() == 2);
    }
}

TEST_CASE_METHOD(Fixture, "An instance inside an instance is expanded from its own source", "[scene instances]")
{
    Temp.Write("knob.scene", SceneWith(R"({ "name": "Knob" })"));
    Temp.Write("lid.scene", SceneWith(R"({ "name": "Lid" }, )" + InstanceOf("Handle", "knob.scene")));
    Temp.Write("level.scene", SceneWith(InstanceOf("Crate", "lid.scene")));
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    Scene& scene = Open(assets, "level.scene");

    const Entity crate = scene.GetEntity(scene.GetRoots()[0]);
    REQUIRE(crate.Get<RelationshipComponent>().Children.size() == 2);

    const Entity handle = Child(scene, crate, 1);
    CHECK(handle.Get<NameComponent>().Name == "Handle");
    CHECK(handle.Has<SceneInstanceComponent>());
    CHECK(handle.Has<InstancedComponent>());

    REQUIRE(handle.Get<RelationshipComponent>().Children.size() == 1);
    CHECK(Child(scene, handle, 0).Get<NameComponent>().Name == "Knob");
}

TEST_CASE_METHOD(Fixture, "A new instance is named after its file and placed under the parent", "[scene instances]")
{
    Temp.Write("props/crate.scene", SceneWith(R"({ "name": "Lid" })"));
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const SceneID crate = assets.Load<SceneAsset>("props/crate.scene");

    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity instance = CreateSceneInstance(crate, scene, parent, assets.Types(), assets, {});

    REQUIRE(instance);
    CHECK(instance.Get<NameComponent>().Name == "crate");
    CHECK(instance.Get<RelationshipComponent>().Parent == parent.GetRaw());
    CHECK(instance.Get<RelationshipComponent>().Children.size() == 1);

    CHECK_FALSE(CreateSceneInstance(SceneID{}, scene, {}, assets.Types(), assets, {}));
}

TEST_CASE_METHOD(Fixture, "A scene containing itself doesn't go on forever", "[scene instances]")
{
    Temp.Write("self.scene", SceneWith(InstanceOf("Me", "self.scene")));
    Temp.Write("a.scene", SceneWith(InstanceOf("B", "b.scene")));
    Temp.Write("b.scene", SceneWith(InstanceOf("A", "a.scene")));
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    SECTION("In itself")
    {
        const LogCounter errors(LogLevel::Error, "contains itself");
        Scene& scene = Open(assets, "self.scene");

        const Entity root = scene.GetEntity(scene.GetRoots()[0]);
        CHECK(root.Has<SceneInstanceComponent>());
        CHECK(root.Get<RelationshipComponent>().Children.empty());
        CHECK(errors.Count() == 1);
    }

    SECTION("Through another scene")
    {
        const LogCounter errors(LogLevel::Error, "contains itself");
        Scene& scene = Open(assets, "a.scene");

        const Entity b = scene.GetEntity(scene.GetRoots()[0]);
        REQUIRE(b.Get<RelationshipComponent>().Children.size() == 1);
        CHECK(Child(scene, b, 0).Get<RelationshipComponent>().Children.empty());
        CHECK(errors.Count() >= 1);
    }

    SECTION("It can't be dropped in to begin with")
    {
        Temp.Write("host.scene", SceneWith(""));
        Temp.Write("uses_host.scene", SceneWith(InstanceOf("Host", "host.scene")));
        assets.Refresh();

        const SceneID host = assets.Load<SceneAsset>("host.scene");
        const SceneID usesHost = assets.Load<SceneAsset>("uses_host.scene");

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
        ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();

        Scene& scene = Open(assets, "level.scene");

        REQUIRE(scene.GetRoots().size() == 1);
        const Entity root = scene.GetEntity(scene.GetRoots()[0]);
        CHECK(root.Get<SceneInstanceComponent>().Scene == assets.Database().Find<SceneAsset>("broken.scene"));
        CHECK(root.Get<RelationshipComponent>().Children.empty());
        CHECK(errors.Count() > 0);
    }

    SECTION("A missing file")
    {
        Temp.Write("level.scene", SceneWith(InstanceOf("Crate", "gone.scene")));
        ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();

        Scene& scene = Open(assets, "level.scene");

        REQUIRE(scene.GetRoots().size() == 1);
        const Entity root = scene.GetEntity(scene.GetRoots()[0]);
        CHECK(root.Get<NameComponent>().Name == "Crate");
        REQUIRE(root.Has<SceneInstanceComponent>());
        CHECK(assets.Database().IsMissing(root.Get<SceneInstanceComponent>().Scene));

        // Written by hand as a path, so it is written back that way
        CHECK(WrittenScene(assets, scene).find(R"("instance": "gone.scene")") != std::string::npos);
    }
}

TEST_CASE_METHOD(Fixture, "A changed source shows when the instance is expanded again", "[scene instances]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "name": "Lid" })"));
    Temp.Write("level.scene", SceneWith(InstanceOf("Here", "crate.scene")));
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    Scene& scene = Open(assets, "level.scene");
    const Entity root = scene.GetEntity(scene.GetRoots()[0]);
    REQUIRE(root.Get<RelationshipComponent>().Children.size() == 1);

    Temp.Write("crate.scene", SceneWith(R"({ "name": "Only" }, { "name": "Other" })"));
    REQUIRE(assets.Reimport(assets.Database().Find<SceneAsset>("crate.scene")));

    EmptySceneInstance(root, scene);
    ExpandSceneInstances(scene, assets, assets.Database().Find<SceneAsset>("level.scene"));

    REQUIRE(root.Get<RelationshipComponent>().Children.size() == 2);
    CHECK(Child(scene, root, 0).Get<NameComponent>().Name == "Only");
}

TEST_CASE_METHOD(Fixture, "Opening a scene copies its asset and expands its instances, and writing it back leaves them out", "[scene instances]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "name": "Lid", "children": [ { "name": "Knob" } ] }, { "name": "Base" })"));
    Temp.Write("level.scene", SceneWith(R"({ "name": "Here", "instance": "crate.scene" })"));
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    Scene& scene = Open(assets, "level.scene");
    const SceneAsset& asset = assets.Get(assets.Database().Find<SceneAsset>("level.scene"));

    // The asset has the instance and nothing under it, which is what the file holds
    CHECK(std::ranges::distance(asset.Entities.View<IdComponent>()) == 1);
    CHECK(std::ranges::distance(scene.View<IdComponent>()) == 4);

    SceneAsset written;
    scene.WriteTo(written, assets.Types());

    CHECK(std::ranges::distance(written.Entities.View<IdComponent>()) == 1);
    CHECK(assets.WriteAsset<SceneAsset>(written) == assets.WriteAsset<SceneAsset>(asset));
}

TEST_CASE_METHOD(Fixture, "What an open scene refers to is what writing it back refers to, without what its instances brought", "[scene instances]")
{
    Temp.Write("box.obj", "v -1 0 1\nv 1 0 1\nv 1 0 -1\nvn 0 1 0\nf 1//1 2//1 3//1\n");
    Temp.Write("crate.scene", SceneWith(R"({ "name": "Lid", "meshRenderer": { "mesh": "box.obj" } })"));
    Temp.Write("level.scene", SceneWith(InstanceOf("Here", "crate.scene")));
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const Scene& scene = Open(assets, "level.scene");

    std::vector<AssetID> walked;
    scene.ForEachReference(assets, [&](AssetID id) { walked.push_back(id); });

    SceneAsset written;
    scene.WriteTo(written, assets.Types());
    std::vector<AssetID> fromWritten;
    assets.ForEachReference(ConstAnyPtr(&written), [&](AssetID id) { fromWritten.push_back(id); });

    CHECK(walked == std::vector{ AssetID(assets.Database().Find<SceneAsset>("crate.scene")) });
    CHECK(walked == fromWritten);
}

TEST_CASE_METHOD(Fixture, "The asset of an open scene stays as it is while the scene is changed, until the scene is saved", "[scene instances]")
{
    Temp.Write("level.scene", SceneWith(R"({ "name": "Here" })"));
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    Scene& scene = Open(assets, "level.scene");
    const SceneID id = assets.Database().Find<SceneAsset>("level.scene");
    const std::string before = assets.WriteAsset<SceneAsset>(assets.Get(id));

    scene.CreateEntity("There");
    scene.PatchSettings([](SceneSettings& settings) { settings.PostProcessing.Exposure = 0.5f; });

    CHECK(assets.WriteAsset<SceneAsset>(assets.Get(id)) == before);
    CHECK_FALSE(assets.IsUnsaved(id));

    REQUIRE(SaveScene(assets, id, scene));

    CHECK(assets.WriteAsset<SceneAsset>(assets.Get(id)) == WrittenScene(assets, scene));
    CHECK(assets.Get(id).Entities.GetRoots().size() == 2);
    CHECK(assets.Get(id).Settings.PostProcessing.Exposure == 0.5f);
    CHECK_FALSE(assets.IsUnsaved(id));
}

TEST_CASE_METHOD(Fixture, "Opening a scene replaces what was open and tells its observer of nothing", "[scene instances]")
{
    Temp.Write("level.scene", SceneWith(R"({ "name": "Here" })"));
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const SceneID id = assets.Load<SceneAsset>("level.scene");
    REQUIRE(id);

    Scene scene;
    scene.CreateEntity("Old");
    scene.PatchSettings([](SceneSettings& settings) { settings.PostProcessing.Exposure = 0.5f; });

    CountingObserver observer;
    scene.SetObserver(&observer);

    scene.Open(assets.Get(id), assets, id);

    CHECK(observer.Told == 0);
    REQUIRE(scene.GetRoots().size() == 1);
    CHECK(scene.GetEntity(scene.GetRoots()[0]).Get<NameComponent>().Name == "Here");
    CHECK(scene.GetSettings() == SceneSettings{});

    // It is still told of what is written afterwards
    scene.CreateEntity("There");
    CHECK(observer.Told == 1);
}
