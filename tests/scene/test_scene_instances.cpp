#include <catch2/catch_test_macros.hpp>

#include <ranges>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/scene_fragment.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <nlohmann/json.hpp>

#include "support/health_components.hpp"
#include "support/log_counter.hpp"
#include "support/scene_files.hpp"
#include "support/script_types.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using crimson::tests::HealthComponent;
using crimson::tests::LogCounter;
using crimson::tests::OrdersComponent;
using crimson::tests::RegisterScriptComponent;
using crimson::tests::SaveScene;
using crimson::tests::SceneOf;
using crimson::tests::SceneWith;
using crimson::tests::ScriptValue;
using crimson::tests::TempFolder;
using crimson::tests::UnderRoot;
using crimson::tests::WrittenScene;

namespace
{
    std::string InstanceOf(std::string_view name, std::string_view path)
    {
        return R"({ "name": ")" + std::string(name) + R"(", "instance": ")" + std::string(path) + R"(" })";
    }

    Entity Child(Scene& scene, Entity parent, size_t index)
    {
        return scene.GetEntity(parent.Get<RelationshipComponent>().Children.at(index));
    }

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

    REQUIRE(UnderRoot(scene).size() == 1);
    const Entity root = scene.GetEntity(UnderRoot(scene)[0]);

    CHECK(root.Get<NameComponent>().Name == "Here");
    CHECK(root.Get<SceneInstanceComponent>().Scene == assets.Database().Find<SceneAsset>("crate.scene"));
    CHECK_FALSE(root.Has<InstancedComponent>());

    REQUIRE(root.Get<RelationshipComponent>().Children.size() == 2);

    const Entity lid = Child(scene, root, 0);
    CHECK(lid.Get<NameComponent>().Name == "Lid");
    CHECK(lid.Get<TransformComponent>().Position == glm::vec3(0.0f, 1.0f, 0.0f));
    CHECK(lid.Has<InstancedComponent>());
    CHECK(Child(scene, lid, 0).Has<InstancedComponent>());

    SECTION("They are where the instance is, and follow it")
    {
        CHECK(glm::vec3(lid.Get<WorldTransformComponent>().Matrix[3]) == glm::vec3(5.0f, 1.0f, 0.0f));

        root.Patch<TransformComponent>([](TransformComponent& c) { c.Position = glm::vec3(0.0f, 0.0f, 7.0f); });
        CHECK(glm::vec3(lid.Get<WorldTransformComponent>().Matrix[3]) == glm::vec3(0.0f, 1.0f, 7.0f));
    }

    SECTION("Expanding again does nothing")
    {
        const size_t entities = std::ranges::distance(scene.View<IdComponent>());
        ExpandSceneInstances(scene.GetRoot(), assets, assets.Database().Find<SceneAsset>("level.scene"));

        CHECK(std::ranges::distance(scene.View<IdComponent>()) == entities);
        CHECK(root.Get<RelationshipComponent>().Children.size() == 2);
    }

    SECTION("The source is only read, so it still has its own entities")
    {
        const SceneAsset* source = assets.Find(assets.Database().Find<SceneAsset>("crate.scene"));
        REQUIRE(source);
        CHECK(UnderRoot(source->Entities).size() == 2);
    }

    SECTION("Emptying it leaves the entity with its reference")
    {
        EmptySceneInstance(root, assets.Types());

        CHECK(root.Get<RelationshipComponent>().Children.empty());
        CHECK(root.Has<SceneInstanceComponent>());

        // And it fills again when the scene is expanded
        ExpandSceneInstances(scene.GetRoot(), assets, assets.Database().Find<SceneAsset>("level.scene"));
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

    const Entity crate = scene.GetEntity(UnderRoot(scene)[0]);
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
    const Entity instance = CreateSceneInstance(crate, scene, parent, assets, {});

    REQUIRE(instance);
    CHECK(instance.Get<NameComponent>().Name == "crate");
    CHECK(instance.Get<RelationshipComponent>().Parent == parent.GetRaw());
    CHECK(instance.Get<RelationshipComponent>().Children.size() == 1);

    CHECK_FALSE(CreateSceneInstance(SceneID{}, scene, scene.GetRoot(), assets, {}));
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

        const Entity root = scene.GetEntity(UnderRoot(scene)[0]);
        CHECK(root.Has<SceneInstanceComponent>());
        CHECK(root.Get<RelationshipComponent>().Children.empty());
        CHECK(errors.Count() == 1);
    }

    SECTION("Through another scene")
    {
        const LogCounter errors(LogLevel::Error, "contains itself");
        Scene& scene = Open(assets, "a.scene");

        const Entity b = scene.GetEntity(UnderRoot(scene)[0]);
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
        CHECK_FALSE(CreateSceneInstance(host, scene, scene.GetRoot(), assets, host));
        CHECK_FALSE(CreateSceneInstance(usesHost, scene, scene.GetRoot(), assets, host));
        CHECK(CreateSceneInstance(host, scene, scene.GetRoot(), assets, usesHost));
        CHECK(UnderRoot(scene).size() == 1);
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

        REQUIRE(UnderRoot(scene).size() == 1);
        const Entity root = scene.GetEntity(UnderRoot(scene)[0]);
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

        REQUIRE(UnderRoot(scene).size() == 1);
        const Entity root = scene.GetEntity(UnderRoot(scene)[0]);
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
    const Entity root = scene.GetEntity(UnderRoot(scene)[0]);
    REQUIRE(root.Get<RelationshipComponent>().Children.size() == 1);

    Temp.Write("crate.scene", SceneWith(R"({ "name": "Only" }, { "name": "Other" })"));
    REQUIRE(assets.Reimport(assets.Database().Find<SceneAsset>("crate.scene")));

    EmptySceneInstance(root, assets.Types());
    ExpandSceneInstances(scene.GetRoot(), assets, assets.Database().Find<SceneAsset>("level.scene"));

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

    // The asset has its root and the instance, and nothing under that, which is what the file holds
    CHECK(std::ranges::distance(asset.Entities.View<IdComponent>()) == 2);
    CHECK(std::ranges::distance(scene.View<IdComponent>()) == 5);

    SceneAsset written;
    scene.WriteTo(written, assets.Types());

    CHECK(std::ranges::distance(written.Entities.View<IdComponent>()) == 2);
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
    scene.SetSettings({ .Environment = { .Exposure = 0.5f } });

    CHECK(assets.WriteAsset<SceneAsset>(assets.Get(id)) == before);

    REQUIRE(SaveScene(assets, id, scene));

    CHECK(assets.WriteAsset<SceneAsset>(assets.Get(id)) == WrittenScene(assets, scene));
    CHECK(UnderRoot(assets.Get(id).Entities).size() == 2);
    CHECK(assets.Get(id).Environment.Exposure == 0.5f);
}

TEST_CASE_METHOD(Fixture, "Opening a scene replaces what was open", "[scene instances]")
{
    Temp.Write("level.scene", SceneWith(R"({ "name": "Here" })"));
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const SceneID id = assets.Load<SceneAsset>("level.scene");
    REQUIRE(id);

    Scene scene;
    scene.CreateEntity("Old");
    scene.SetSettings({ .Environment = { .Exposure = 0.5f } });

    scene.Open(assets.Get(id), assets, id);

    REQUIRE(UnderRoot(scene).size() == 1);
    CHECK(scene.GetEntity(UnderRoot(scene)[0]).Get<NameComponent>().Name == "Here");
    CHECK(scene.GetSettings() == SceneSettings{});
}

namespace
{
    // A crate with a lid, and a knob in an instance of its own. The lid comes first and names what `target` says.
    struct Crates : Fixture
    {
        static constexpr std::string_view kKnob = "d7e11b1b-7aa6-440d-8800-7596a28f5b37";
        static constexpr std::string_view kLid = "c9d4d020-3c6e-4096-870d-6796814d31e8";
        static constexpr std::string_view kHandle = "eeca8c28-5efc-4a76-839d-74ed00d0722d";
        static constexpr std::string_view kFirst = "25199d60-11bb-45f8-ad9d-eeee95da5109";
        static constexpr std::string_view kSecond = "ebe718df-3b74-49fb-8056-855fcb33444b";
        static constexpr std::string_view kSceneRoot = "00000000-0000-4000-8000-00000000f00d"; // the one SceneWith writes

        ProjectRuntime Runtime{ GetEngineResources(), Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        const TypeInfo* Follower = RegisterScriptComponent(Runtime.Types(), "follower", "Follower", { { "target", "Target", EntityID{} } });

        static EntityID Id(std::string_view text) { return EntityID::FromString(text); }
        static EntityID IdOf(ConstEntity entity) { return entity.Get<IdComponent>().Id; }

        static std::string Node(std::string_view id, std::string_view name, const std::string& more = {})
        {
            return R"({ "id": ")" + std::string(id) + R"(", "name": ")" + std::string(name) + '"' + more + " }";
        }

        static std::string Naming(const std::string& target) { return R"(, "follower": { "target": ")" + target + R"(" })"; }

        // Opens the level with the entities, where a crate's lid names the target
        Scene& OpenLevel(const std::string& entities, const std::string& target)
        {
            Temp.Write("knob.scene", SceneWith(Node(kKnob, "Knob")));
            Temp.Write("crate.scene", SceneWith(Node(kLid, "Lid", Naming(target)) + ", " + Node(kHandle, "Handle", R"(, "instance": "knob.scene")")));
            Temp.Write("level.scene", SceneWith(entities));
            Assets.Refresh();
            return Open(Assets, "level.scene");
        }

        static std::string TwoCrates()
        {
            return Node(kFirst, "First", R"(, "instance": "crate.scene")") + ", " + Node(kSecond, "Second", R"(, "instance": "crate.scene")");
        }

        EntityID Target(Entity entity) const { return ScriptValue<EntityID>(entity, *Follower, "target"); }

        Entity Crate(size_t index) { return Live.GetEntity(UnderRoot(Live)[index]); }
        Entity Lid(Entity crate) { return Child(Live, crate, 0); }
        Entity Handle(Entity crate) { return Child(Live, crate, 1); }
        Entity Knob(Entity crate) { return Child(Live, Handle(crate), 0); }
    };
}

TEST_CASE_METHOD(Crates, "Each entity of an instance has an id of its own in the scene, the same each time it is opened", "[scene instances]")
{
    Scene& scene = OpenLevel(TwoCrates(), std::string(kHandle));

    const auto ids = [&]
    {
        return std::vector{ IdOf(Lid(Crate(0))), IdOf(Handle(Crate(0))), IdOf(Knob(Crate(0))), IdOf(Lid(Crate(1))), IdOf(Handle(Crate(1))), IdOf(Knob(Crate(1))) };
    };

    const std::vector<EntityID> first = ids();
    CHECK(std::unordered_set<EntityID>(first.begin(), first.end()).size() == first.size());

    CHECK(scene.FindEntity(first[0]) == Lid(Crate(0)));
    CHECK(scene.FindEntity(first[2]) == Knob(Crate(0)));
    CHECK(scene.FindEntity(first[3]) == Lid(Crate(1)));
    CHECK(scene.FindEntity(first[5]) == Knob(Crate(1)));

    // The ids in the crate's own file are nobody's here
    CHECK_FALSE(scene.FindEntity(Id(kLid)));
    CHECK_FALSE(scene.FindEntity(Id(kKnob)));

    // Worked out by another program, as references are saved with these: they may never change
    CHECK(first[0].ToString() == "eccd4d40-2dd5-456e-aa90-8978149790ec");
    CHECK(first[1].ToString() == "cbd31148-4f47-4f8e-ae00-9a03950ad329");
    CHECK(first[2].ToString() == "1c320a53-35e1-4b83-a600-ef9537857813");

    Open(Assets, "level.scene");
    CHECK(ids() == first);
}

TEST_CASE("The id of an entity in an instance can be turned back into the one it has in its own scene", "[scene instances]")
{
    const EntityID instance = EntityID::Generate();
    const EntityID root = EntityID::Generate();
    const EntityID source = EntityID::Generate();

    const EntityID here = InstancedEntityId(instance, root, source);
    CHECK(here != source);
    CHECK(InstancedEntityId(instance, root, here) == source);

    // The root of the scene is the instance
    CHECK(InstancedEntityId(instance, root, root) == instance);
}

TEST_CASE_METHOD(Crates, "Ids that two entities of instances would share are warned about", "[scene instances]")
{
    const LogCounter warnings(LogLevel::Warn, "have the same id");

    SECTION("Random ones don't")
    {
        OpenLevel(TwoCrates(), std::string(kHandle));
        CHECK(warnings.Count() == 0);
    }

    SECTION("Ones numbered by hand can")
    {
        const auto numbered = [](int number) { return "00000000-0000-4000-8000-00000000000" + std::to_string(number); };

        // First and Second are as far apart as Lid and Handle, so each entity of the one meets one of the other
        Temp.Write("pair.scene", SceneWith(Node(numbered(2), "Lid") + ", " + Node(numbered(3), "Handle")));
        Temp.Write("level.scene", SceneWith(Node(numbered(4), "First", R"(, "instance": "pair.scene")") + ", " + Node(numbered(5), "Second", R"(, "instance": "pair.scene")")));
        Assets.Refresh();

        const LogCounter handle(LogLevel::Warn, "Handle in First and Lid in Second have the same id");
        const LogCounter lid(LogLevel::Warn, "Lid in First and Handle in Second have the same id");
        Open(Assets, "level.scene");

        CHECK(warnings.Count() == 2);
        CHECK(handle.Count() == 1);
        CHECK(lid.Count() == 1);
    }
}

TEST_CASE_METHOD(Crates, "A reference inside an instance names the entity of the same instance", "[scene instances]")
{
    SECTION("To an entity that comes after it")
    {
        Scene& scene = OpenLevel(TwoCrates(), std::string(kHandle));

        CHECK(scene.FindEntity(Target(Lid(Crate(0)))) == Handle(Crate(0)));
        CHECK(scene.FindEntity(Target(Lid(Crate(1)))) == Handle(Crate(1)));

        // The crate's own scene still says what its file does
        const SceneAsset& crate = Assets.Get(Assets.Database().Find<SceneAsset>("crate.scene"));
        CHECK(ScriptValue<EntityID>(const_cast<SceneAsset&>(crate).Entities.GetEntity(UnderRoot(crate.Entities)[0]), *Follower, "target") == Id(kHandle));
    }

    SECTION("Into an instance that is in it")
    {
        // What the knob is called while the crate itself is open
        Scene& scene = OpenLevel(TwoCrates(), InstancedEntityId(Id(kHandle), Id(kSceneRoot), Id(kKnob)).ToString());

        CHECK(scene.FindEntity(Target(Lid(Crate(0)))) == Knob(Crate(0)));
        CHECK(scene.FindEntity(Target(Lid(Crate(1)))) == Knob(Crate(1)));
    }

    SECTION("Two instances deep")
    {
        Temp.Write("room.scene", SceneWith(TwoCrates()));
        Scene& scene = OpenLevel(Node("6fd5ca04-0ad6-4e72-b1a4-a4f93b91e572", "Room", R"(, "instance": "room.scene")"), InstancedEntityId(Id(kHandle), Id(kSceneRoot), Id(kKnob)).ToString());

        const Entity second = Child(scene, Crate(0), 1);
        CHECK(scene.FindEntity(Target(Lid(second))) == Knob(second));
    }
}

TEST_CASE_METHOD(Crates, "A reference in an instance that names nothing in its scene names nothing in the level", "[scene instances]")
{
    // The level has an entity with the id that the crate has none for
    const std::string stray = "711c718a-9daa-4919-a822-04bbe0029715";
    Scene& scene = OpenLevel(TwoCrates() + ", " + Node(stray, "Stray"), stray);

    REQUIRE(scene.FindEntity(Id(stray)));
    CHECK(Target(Lid(Crate(0))));
    CHECK_FALSE(scene.FindEntity(Target(Lid(Crate(0)))));
}

TEST_CASE_METHOD(Crates, "What is in a nested instance keeps its id when the instance around it is unpacked", "[scene instances]")
{
    OpenLevel(TwoCrates(), std::string(kHandle));
    const EntityID handle = IdOf(Handle(Crate(0)));
    const EntityID knob = IdOf(Knob(Crate(0)));

    // As unpacking leaves the crate: its handle is an instance of the level itself, with the id it had
    Scene& scene = OpenLevel(Node(kFirst, "First", R"(, "children": [ )" + Node(handle.ToString(), "Handle", R"(, "instance": "knob.scene")") + " ]"), std::string(kHandle));

    REQUIRE(scene.FindEntity(knob));
    CHECK(scene.FindEntity(knob).Get<NameComponent>().Name == "Knob");
}

namespace
{
    // Scenes whose root has something itself
    struct Placed : Crates
    {
        static std::string RootWith(std::string_view id, const std::string& more) { return SceneOf(R"({ "id": ")" + std::string(id) + '"' + more + " }"); }
        static std::string Under(const std::string& entities) { return R"(, "children": [ )" + entities + " ]"; }
        static std::string Placing(std::string_view path) { return R"(, "instance": ")" + std::string(path) + '"'; }

        SceneID SceneAt(std::string_view path) const { return Assets.Database().Find<SceneAsset>(path); }

        Scene& OpenFiles(std::string_view path)
        {
            Assets.Refresh();
            return Open(Assets, path);
        }

        size_t EntityCount() const { return static_cast<size_t>(std::ranges::distance(Live.View<IdComponent>())); }
    };

    constexpr std::string_view kRoot = "6b0404f2-b094-40b8-ab01-a1c12a3a2107";
}

TEST_CASE_METHOD(Placed, "An instance has the components of its scene's root, and its own name, transform and active flag", "[scene instances]")
{
    Temp.Write("lamp.scene", RootWith(kRoot, R"(, "name": "Lamp", "position": [7, 7, 7], "active": false, "light": { "intensity": 4.0 }, "lock": { "code": 1 })" + Under(Node(kKnob, "Bulb"))));
    Temp.Write("level.scene", SceneWith(Node(kFirst, "Here", R"(, "position": [5, 0, 0])" + Placing("lamp.scene"))));
    Scene& scene = OpenFiles("level.scene");

    const Entity here = Crate(0);
    REQUIRE(here.Has<LightComponent>());
    CHECK(here.Get<LightComponent>().Intensity == 4.0f);
    REQUIRE(here.Has<UnknownComponents>());
    CHECK(here.Get<UnknownComponents>().Components.at(0).TypeId == "lock");

    CHECK(here.Get<NameComponent>().Name == "Here");
    CHECK(here.Get<TransformComponent>().Position == glm::vec3(5.0f, 0.0f, 0.0f));
    CHECK_FALSE(here.Has<InactiveComponent>());
    CHECK(IdOf(here) == Id(kFirst));

    // It is the root of its scene, so what is under that is right under it
    REQUIRE(here.Get<RelationshipComponent>().Children.size() == 1);
    CHECK(Child(scene, here, 0).Get<NameComponent>().Name == "Bulb");
    CHECK(EntityCount() == 3);

    SECTION("Saving writes only what is its own")
    {
        const nlohmann::json saved = nlohmann::json::parse(WrittenScene(Assets, scene)).at("root").at("children").at(0);
        CHECK(saved.size() == 6);

        for (const char* key : { "id", "name", "position", "rotation", "scale", "instance" })
            CHECK(saved.contains(key));
    }

    SECTION("Expanding again gives the same")
    {
        for (int round = 0; round < 2; ++round)
        {
            ExpandSceneInstances(scene.GetRoot(), Assets, SceneAt("level.scene"));
            CHECK(EntityCount() == 3);
            CHECK(here.Get<LightComponent>().Intensity == 4.0f);
            CHECK(here.Get<UnknownComponents>().Components.size() == 1);
        }
    }

    SECTION("Without its scene it keeps what is its own")
    {
        EmptySceneInstance(here, Assets.Types());

        CHECK(EntityCount() == 2);
        CHECK_FALSE(here.Has<LightComponent>());
        CHECK_FALSE(here.Has<UnknownComponents>());
        CHECK(here.Get<NameComponent>().Name == "Here");
        CHECK(here.Get<TransformComponent>().Position == glm::vec3(5.0f, 0.0f, 0.0f));
        CHECK(here.Has<SceneInstanceComponent>());
    }

    SECTION("A new one starts with the root's transform and active flag, and the name of the file")
    {
        const Entity made = CreateSceneInstance(SceneAt("lamp.scene"), scene, here.GetEntities()->GetRoot(), Assets, {});
        REQUIRE(made);
        CHECK(made.Get<NameComponent>().Name == "lamp");
        CHECK(made.Get<TransformComponent>().Position == glm::vec3(7.0f));
        CHECK(made.Has<InactiveComponent>());
        CHECK(made.Get<LightComponent>().Intensity == 4.0f);
    }
}

TEST_CASE_METHOD(Placed, "A scene of only its root is placed as one entity", "[scene instances]")
{
    Temp.Write("lamp.scene", RootWith(kRoot, R"(, "light": { "intensity": 4.0 })"));
    Temp.Write("level.scene", SceneWith(Node(kFirst, "Here", Placing("lamp.scene"))));
    Scene& scene = OpenFiles("level.scene");

    ExpandSceneInstances(scene.GetRoot(), Assets, SceneAt("level.scene"));
    CHECK(EntityCount() == 2);
    CHECK(Crate(0).Get<LightComponent>().Intensity == 4.0f);
}

TEST_CASE_METHOD(Placed, "What a file says of an instance besides its own values is left out", "[scene instances]")
{
    Temp.Write("lamp.scene", RootWith(kRoot, R"(, "light": { "intensity": 4.0 })"));
    Temp.Write("level.scene", SceneWith(Node(kFirst, "Here", R"(, "light": { "intensity": 9.0 })" + Placing("lamp.scene") + Under(Node(kSecond, "Lost")))));

    const LogCounter warnings(LogLevel::Warn, "is left out, as it comes from its scene");
    Scene& scene = OpenFiles("level.scene");

    CHECK(warnings.Count() == 2);
    CHECK(Crate(0).Get<LightComponent>().Intensity == 4.0f);
    CHECK_FALSE(scene.FindEntity(Id(kSecond)));
}

TEST_CASE_METHOD(Placed, "What names the root inside a scene names each instance of it", "[scene instances]")
{
    Temp.Write("crate.scene", RootWith(kRoot, Naming(std::string(kLid)) + Under(Node(kLid, "Lid", Naming(std::string(kRoot))))));
    Temp.Write("level.scene", SceneWith(TwoCrates()));
    OpenFiles("level.scene");

    for (const size_t index : { 0, 1 })
    {
        CHECK(Target(Lid(Crate(index))) == IdOf(Crate(index)));
        CHECK(Target(Crate(index)) == IdOf(Lid(Crate(index))));
    }
}

TEST_CASE_METHOD(Placed, "What a nested instance's root names is followed once, in its own scene", "[scene instances]")
{
    // The knob's root names what is under it, and the crate has an entity with the same id
    Temp.Write("knob.scene", RootWith(kRoot, Naming(std::string(kKnob)) + Under(Node(kKnob, "Screw"))));
    Temp.Write("crate.scene", SceneWith(Node(kHandle, "Handle", Placing("knob.scene")) + ", " + Node(kKnob, "Other")));
    Temp.Write("level.scene", SceneWith(TwoCrates()));
    Scene& scene = OpenFiles("level.scene");

    for (const size_t index : { 0, 1 })
    {
        const Entity handle = Child(scene, Crate(index), 0);
        CHECK(Target(handle) == IdOf(Child(scene, handle, 0)));
    }
}

TEST_CASE_METHOD(Placed, "A nested instance whose scene is gone keeps its name and place", "[scene instances]")
{
    Temp.Write("knob.scene", RootWith(kRoot, R"(, "light": {})" + Under(Node(kKnob, "Screw"))));
    Temp.Write("crate.scene", SceneWith(Node(kHandle, "Handle", R"(, "position": [1, 2, 3], "active": false)" + Placing("knob.scene"))));
    Temp.Write("level.scene", SceneWith(TwoCrates()));
    Scene& scene = OpenFiles("level.scene");

    const Entity handle = Child(scene, Crate(0), 0);
    REQUIRE(handle.Has<LightComponent>());
    REQUIRE(handle.Get<RelationshipComponent>().Children.size() == 1);

    const std::vector<AssetID> removed{ SceneAt("knob.scene") };
    EmptySceneInstancesOf(scene, removed, Assets);

    REQUIRE(handle);
    CHECK_FALSE(handle.Has<LightComponent>());
    CHECK(handle.Get<RelationshipComponent>().Children.empty());
    CHECK(handle.Get<NameComponent>().Name == "Handle");
    CHECK(handle.Get<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK(handle.Has<InactiveComponent>());

    // The crates themselves are of a scene that is still there
    CHECK(Crate(1).Get<RelationshipComponent>().Children.size() == 1);
}

TEST_CASE_METHOD(Placed, "A scene whose root is an instance is placed as one entity, with what the last of them has", "[scene instances]")
{
    constexpr std::string_view kEye = "c54cb0e4-bd1a-43f1-bed0-c435ff602bda";
    constexpr std::string_view kBoss = "6fd5ca04-0ad6-4e72-b1a4-a4f93b91e572";

    Temp.Write("creature.scene", RootWith(kRoot, R"(, "light": { "intensity": 6.0 })" + Naming(std::string(kEye)) + Under(Node(kEye, "Eye", Naming(std::string(kRoot))))));
    Temp.Write("enemy.scene", RootWith("79827b7a-caea-4518-bd5e-5ee3374cb756", Placing("creature.scene")));
    Temp.Write("boss.scene", RootWith("2eff2f12-8330-450f-b695-42b8cecf8a17", Placing("enemy.scene")));
    Temp.Write("level.scene", SceneWith(Node(kBoss, "Boss", Placing("boss.scene"))));
    Scene& scene = OpenFiles("level.scene");

    const Entity boss = Crate(0);
    CHECK(EntityCount() == 3);
    CHECK(boss.Get<LightComponent>().Intensity == 6.0f);

    // As if the creature was placed itself, so one scene more or less between them changes no id. Worked out by another
    // program, as references are saved with these.
    const Entity eye = Child(scene, boss, 0);
    CHECK(IdOf(eye).ToString() == "c19d7e12-0758-4d3b-a475-c10deecbefaf");
    CHECK(IdOf(eye) == InstancedEntityId(Id(kBoss), Id(kRoot), Id(kEye)));

    CHECK(Target(boss) == IdOf(eye));
    CHECK(Target(eye) == IdOf(boss));

    SECTION("The same when it is saved and opened again, and with a scene less between them")
    {
        REQUIRE(SaveScene(Assets, SceneAt("level.scene"), scene));
        Open(Assets, "level.scene");
        CHECK(IdOf(Child(scene, Crate(0), 0)).ToString() == "c19d7e12-0758-4d3b-a475-c10deecbefaf");

        Temp.Write("less.scene", SceneWith(Node(kBoss, "Boss", Placing("enemy.scene"))));
        OpenFiles("less.scene");
        CHECK(IdOf(Child(scene, Crate(0), 0)).ToString() == "c19d7e12-0758-4d3b-a475-c10deecbefaf");
    }

    SECTION("A scene in the middle that goes away takes what came through it")
    {
        const std::vector<AssetID> removed{ SceneAt("enemy.scene") };
        EmptySceneInstancesOf(scene, removed, Assets);

        CHECK(boss.Get<NameComponent>().Name == "Boss");
        CHECK_FALSE(boss.Has<LightComponent>());
        CHECK(EntityCount() == 2);
    }

    SECTION("One of them open itself has it on its root, and saves only the instance")
    {
        Open(Assets, "enemy.scene");
        CHECK(scene.GetRoot().Get<LightComponent>().Intensity == 6.0f);
        CHECK(EntityCount() == 2);

        const nlohmann::json saved = nlohmann::json::parse(WrittenScene(Assets, scene)).at("root");
        CHECK(saved.contains("instance"));
        CHECK_FALSE(saved.contains("light"));
        CHECK_FALSE(saved.contains("children"));
    }
}

TEST_CASE_METHOD(Placed, "A scene whose root is the scene itself stays empty", "[scene instances]")
{
    Temp.Write("self.scene", RootWith(kRoot, Placing("self.scene")));

    const LogCounter errors(LogLevel::Error, "contains itself");
    OpenFiles("self.scene");

    CHECK(errors.Count() == 1);
    CHECK(EntityCount() == 1);

    // Nor does looking for where its instances come from go on forever
    const std::vector<AssetID> removed{ AssetID::Generate() };
    EmptySceneInstancesOf(Live, removed, Assets);
    CHECK(EntityCount() == 1);
}

namespace
{
    // Placed scenes with orders of their own, which name entities. A knob and a rock can be guarded.
    struct Orders : Placed
    {
        static constexpr std::string_view kRock = "6fd5ca04-0ad6-4e72-b1a4-a4f93b91e572";

        Orders()
        {
            Runtime.Types().Register<HealthComponent>();
            Runtime.Types().Register<OrdersComponent>();
            Temp.Write("knob.scene", SceneWith(Node(kKnob, "Knob", R"(, "health": {})")));
        }

        static std::string Ordered(const EntityID& named)
        {
            return R"(, "follows": ")" + named.ToString() + R"(", "guards": ")" + named.ToString() + '"';
        }

        static std::string Rock() { return Node(kRock, "Rock", R"(, "health": {})"); }

        // The entity that both of the orders name in the scene it is in
        static ConstEntity Named(ConstEntity entity)
        {
            const auto& orders = entity.Get<OrdersComponent>();
            const ConstEntity followed = entity.GetEntities()->FindEntity(orders.Follows);
            CHECK(entity.GetEntities()->FindEntity(orders.Guards) == followed);
            return followed;
        }
    };
}

TEST_CASE_METHOD(Orders, "What a placed scene names itself is an entity of the scene it is placed in", "[scene instances]")
{
    // The first names one next to it, and the second one that is in the first
    const EntityID knob = InstancedEntityId(Id(kFirst), Id(kSceneRoot), Id(kKnob));
    Temp.Write("level.scene", SceneWith(Node(kFirst, "First", Placing("knob.scene") + Ordered(Id(kRock))) + ", " +
        Node(kSecond, "Second", Placing("knob.scene") + Ordered(knob)) + ", " + Rock()));
    Scene& scene = OpenFiles("level.scene");

    const auto check = [&]
    {
        CHECK(Named(Crate(0)) == Crate(2));
        CHECK(Named(Crate(1)) == Child(scene, Crate(0), 0));

        const nlohmann::json saved = nlohmann::json::parse(WrittenScene(Assets, scene)).at("root").at("children");
        for (const char* key : { "follows", "guards" })
        {
            CHECK(saved.at(0).at(key) == kRock);
            CHECK(saved.at(1).at(key) == knob.ToString());
        }
    };

    check();

    SECTION("Saved and opened again")
    {
        for (int round = 0; round < 2; ++round)
        {
            REQUIRE(SaveScene(Assets, SceneAt("level.scene"), scene));
            Open(Assets, "level.scene");
            check();
        }
    }

    SECTION("Expanded again, as when its scene was changed")
    {
        ExpandSceneInstances(scene.GetRoot(), Assets, SceneAt("level.scene"));
        check();
    }
}

TEST_CASE_METHOD(Orders, "What a nested placed scene names itself is an entity of the scene around it", "[scene instances]")
{
    const std::string rock = Rock();
    Temp.Write("crate.scene", SceneWith(Node(kHandle, "Handle", Placing("knob.scene") + Ordered(Id(kRock))) + ", " + rock));
    Temp.Write("room.scene", SceneWith(TwoCrates()));
    Temp.Write("level.scene", SceneWith(TwoCrates() + ", " + Node(kLid, "Room", Placing("room.scene")) + ", " + rock));
    Scene& scene = OpenFiles("level.scene");

    for (int round = 0; round < 2; ++round)
    {
        for (const Entity crate : { Crate(0), Crate(1), Child(scene, Crate(2), 0), Child(scene, Crate(2), 1) })
            CHECK(Named(Child(scene, crate, 0)) == Child(scene, crate, 1));

        REQUIRE(SaveScene(Assets, SceneAt("level.scene"), scene));
        Open(Assets, "level.scene");
    }
}

TEST_CASE_METHOD(Orders, "What a placed scene names itself is followed to what is copied with it", "[scene instances]")
{
    Temp.Write("crate.scene", SceneWith(Node(kHandle, "Handle", Placing("knob.scene") + Ordered(Id(kRock))) + ", " + Rock()));
    Temp.Write("level.scene", SceneWith(Node(kFirst, "First", Placing("knob.scene") + Ordered(Id(kRock))) + ", " + Rock() + ", " +
        Node(kSecond, "Second", Placing("crate.scene") + Ordered(InstancedEntityId(Id(kFirst), Id(kSceneRoot), Id(kKnob))))));
    Scene& scene = OpenFiles("level.scene");
    const Entity first = Crate(0);
    const Entity rock = Crate(1);
    const Entity second = Crate(2);

    const auto checkCopies = [](const std::vector<Entity>& made)
    {
        const auto inside = [](Entity parent, size_t index) { return parent.GetEntities()->GetEntity(parent.Get<RelationshipComponent>().Children.at(index)); };

        REQUIRE(made.size() == 3);
        CHECK(Named(made[0]) == made[1]);
        CHECK(Named(made[2]) == inside(made[0], 0));

        // And what is nested in one still names its neighbour there
        CHECK(Named(inside(made[2], 0)) == inside(made[2], 1));
    };

    const std::vector<ConstEntity> all{ first, rock, second };

    SECTION("Duplicated")
    {
        checkCopies(scene_fragments::Duplicate(scene, all, Assets, {}));
        CHECK(Named(first) == rock);
        CHECK(Named(second) == Child(scene, first, 0));
    }

    SECTION("Pasted in another scene")
    {
        Scene other;
        checkCopies(scene_fragments::Paste(scene_fragments::Write(all, Assets), other, other.GetRoot(), 0, Assets, {}));
    }

    SECTION("On its own it names what it did, where that is")
    {
        const std::vector<ConstEntity> alone{ first };
        const std::vector<Entity> made = scene_fragments::Duplicate(scene, alone, Assets, {});
        REQUIRE(made.size() == 1);
        CHECK(Named(made[0]) == rock);

        Scene other;
        const std::vector<Entity> lost = scene_fragments::Paste(scene_fragments::Write(alone, Assets), other, other.GetRoot(), 0, Assets, {});
        REQUIRE(lost.size() == 1);
        CHECK_FALSE(lost[0].Get<OrdersComponent>().Follows);
        CHECK_FALSE(lost[0].Get<OrdersComponent>().Guards);
    }
}

TEST_CASE_METHOD(Orders, "What a new instance starts with names the entity in it that its scene's root does", "[scene instances]")
{
    constexpr std::string_view kBoss = "c54cb0e4-bd1a-43f1-bed0-c435ff602bda";
    Temp.Write("guard.scene", RootWith(kRoot, Ordered(Id(kRock)) + Under(Rock())));

    // Whose root is an instance itself, in which the rock has another id
    Temp.Write("boss.scene", RootWith(kBoss, Placing("guard.scene") + Ordered(InstancedEntityId(Id(kBoss), Id(kRoot), Id(kRock)))));
    Temp.Write("level.scene", SceneWith(""));
    Scene& scene = OpenFiles("level.scene");

    for (const char* path : { "guard.scene", "boss.scene" })
    {
        INFO(path);
        const SceneID source = Assets.Load<SceneAsset>(path);
        const Entity made = CreateSceneInstance(source, scene, scene.GetRoot(), Assets, SceneAt("level.scene"));
        REQUIRE(made);
        CHECK(Named(made) == Child(scene, made, 0));
    }

    // They are the level's own from then on
    REQUIRE(SaveScene(Assets, SceneAt("level.scene"), scene));
    Open(Assets, "level.scene");

    for (const size_t index : { 0, 1 })
        CHECK(Named(Crate(index)) == Child(scene, Crate(index), 0));
}

TEST_CASE_METHOD(Crates, "An unpacked instance is ordinary entities with the ids they had, and what is nested stays an instance", "[scene instances]")
{
    Scene& scene = OpenLevel(TwoCrates(), std::string(kHandle));
    const Entity crate = Crate(0);
    const Entity lid = Lid(crate);
    const Entity handle = Handle(crate);
    const Entity knob = Knob(crate);
    const std::vector<EntityID> ids{ IdOf(crate), IdOf(lid), IdOf(handle), IdOf(knob) };

    UnpackSceneInstance(crate, Assets);

    CHECK_FALSE(crate.Has<SceneInstanceComponent>());
    CHECK(CanAddTo(crate));
    CHECK(CanAddTo(lid));
    CHECK_FALSE(lid.Has<InstancedComponent>());
    CHECK_FALSE(handle.Has<InstancedComponent>());
    CHECK(handle.Has<SceneInstanceComponent>());
    CHECK(knob.Has<InstancedComponent>());
    CHECK(std::vector{ IdOf(crate), IdOf(lid), IdOf(handle), IdOf(knob) } == ids);
    CHECK(scene.FindEntity(Target(lid)) == handle);

    // And the other crate is as it was
    CHECK(Lid(Crate(1)).Has<InstancedComponent>());
}

TEST_CASE_METHOD(Placed, "Unpacking an instance of a scene whose root is an instance leaves an instance of that one", "[scene instances]")
{
    Temp.Write("lamp.scene", RootWith(kRoot, R"(, "light": { "intensity": 4.0 })" + Under(Node(kKnob, "Bulb"))));
    Temp.Write("post.scene", RootWith(kHandle, Placing("lamp.scene")));
    Temp.Write("level.scene", SceneWith(Node(kFirst, "Here", Placing("post.scene"))));
    Scene& scene = OpenFiles("level.scene");

    const Entity here = Crate(0);
    const EntityID bulb = IdOf(Child(scene, here, 0));

    UnpackSceneInstance(here, Assets);

    REQUIRE(here.Has<SceneInstanceComponent>());
    CHECK(here.Get<SceneInstanceComponent>().Scene == SceneAt("lamp.scene"));
    CHECK(Child(scene, here, 0).Has<InstancedComponent>());

    ExpandSceneInstances(scene.GetRoot(), Assets, SceneAt("level.scene"));
    CHECK(IdOf(Child(scene, here, 0)) == bulb);
}

TEST_CASE_METHOD(Placed, "Making an entity an instance of a scene and unpacking it are opposites", "[scene instances]")
{
    Temp.Write("lamp.scene", RootWith(kRoot, R"(, "light": { "intensity": 4.0 })" + Under(Node(kKnob, "Bulb"))));
    Temp.Write("level.scene", SceneWith(Node(kFirst, "Here", R"(, "position": [5, 0, 0], "lock": { "code": 1 })" + Under(Node(kSecond, "Lost")))));
    Scene& scene = OpenFiles("level.scene");
    Assets.Load<SceneAsset>("lamp.scene");

    const Entity here = Crate(0);

    MakeSceneInstance(here, SceneAt("lamp.scene"), Assets, SceneAt("level.scene"));

    // What it had is replaced by what the scene has, and it keeps what is its own
    CHECK(here.Get<NameComponent>().Name == "Here");
    CHECK(here.Get<TransformComponent>().Position == glm::vec3(5.0f, 0.0f, 0.0f));
    CHECK(here.Get<LightComponent>().Intensity == 4.0f);
    CHECK_FALSE(here.Has<UnknownComponents>());
    CHECK_FALSE(scene.FindEntity(Id(kSecond)));
    REQUIRE(here.Get<RelationshipComponent>().Children.size() == 1);
    const EntityID bulb = IdOf(Child(scene, here, 0));

    SECTION("Unpacking it")
    {
        UnpackSceneInstance(here, Assets);

        CHECK_FALSE(here.Has<SceneInstanceComponent>());
        CHECK(here.Get<LightComponent>().Intensity == 4.0f);
        CHECK_FALSE(Child(scene, here, 0).Has<InstancedComponent>());
        CHECK(IdOf(Child(scene, here, 0)) == bulb);
    }

    SECTION("Putting back what it had")
    {
        SceneAsset before;
        CopyAsRoot(Assets.Get(SceneAt("level.scene")).Entities.GetEntity(UnderRoot(Assets.Get(SceneAt("level.scene")).Entities)[0]), before.Entities, Assets.Types());

        ReplaceContent(here, before.Entities.GetRoot(), Assets, SceneAt("level.scene"));

        CHECK_FALSE(here.Has<SceneInstanceComponent>());
        CHECK_FALSE(here.Has<LightComponent>());
        CHECK(here.Has<UnknownComponents>());
        REQUIRE(here.Get<RelationshipComponent>().Children.size() == 1);
        CHECK(IdOf(Child(scene, here, 0)) == Id(kSecond));
    }
}
