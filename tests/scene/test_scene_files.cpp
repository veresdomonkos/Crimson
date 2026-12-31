#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/assets/asset_references.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/meta_file.hpp>
#include <crimson/reflection/type_builder.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/physics/physics_components.hpp>

#include "support/asset_loading.hpp"
#include "support/log_counter.hpp"
#include "support/script_types.hpp"
#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using crimson::tests::LoadAll;
using crimson::tests::LogCounter;
using crimson::tests::RegisterScriptComponent;
using crimson::tests::ScriptValue;
using crimson::tests::SetScriptValue;
using crimson::tests::SaveScene;
using crimson::tests::SceneWith;
using crimson::tests::TempFolder;
using crimson::tests::UnderRoot;
using crimson::tests::WrittenScene;

namespace fs = std::filesystem;

namespace
{
    constexpr std::string_view kTriangleObj = "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n";
    constexpr std::string_view kMaterial = R"({ "shader": "engine/shaders/S_Lit.hlsl" })";

    std::string ReadText(const fs::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }

    // Parse wants ids, which hand-written text in a test leaves out. Filling them looks at no file.
    std::string WithIds(std::string text)
    {
        TypeRegistry types;
        RegisterEngineTypes(types);

        const AssetDatabase database(types, ".");

        return asset_references::FillMissing(TypeOf<SceneAsset>(), text, database, "test").value_or(text);
    }

    std::string InstanceOf(std::string_view name, std::string_view path)
    {
        return R"({ "name": ")" + std::string(name) + R"(", "instance": ")" + std::string(path) + R"(" })";
    }

    Entity Root(Scene& scene, size_t index)
    {
        return scene.GetEntity(UnderRoot(scene)[index]);
    }

    Entity Root(SceneAsset& scene, size_t index)
    {
        return scene.Entities.GetEntity(UnderRoot(scene.Entities)[index]);
    }

    // An entity of the scene file's own entities, with an id of its own
    Entity Add(SceneAsset& scene, std::string name, Entity parent = {})
    {
        return scene.Entities.Create(std::move(name), EntityID::Generate(), parent ? parent : scene.Entities.GetRoot());
    }

    struct Fixture
    {
        TempFolder Temp;

        // The open scene, which the scene of a file is opened into
        Scene Live;

        // The scene of a file, loaded and opened as the editor does, with its instances expanded
        Scene& Open(AssetManager& assets, std::string_view path)
        {
            const SceneID id = assets.Load<SceneAsset>(path);
            REQUIRE(id);
            REQUIRE(assets.Find(id));

            Live.Open(assets.Get(id), assets, id);
            return Live;
        }
    };
}

TEST_CASE_METHOD(Fixture, "A scene survives being saved and loaded", "[scene files]")
{
    Temp.Write("meshes/thing.obj", kTriangleObj);
    Temp.Write("materials/thing.mat", kMaterial);
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    SceneAsset scene;
    const Entity parent = Add(scene, "Parent");
    parent.Emplace<InactiveComponent>();

    parent.Patch<TransformComponent>([&](TransformComponent& transform)
    {
        transform.Position = glm::vec3(1.5f, -2.25f, 3.1f);
        transform.Rotation = glm::quat(glm::radians(glm::vec3(190.0f, -45.5f, 370.0f)));
        transform.Scale = glm::vec3(0.1f, 2.0f, 3.0f);
    });

    const Entity light = Add(scene, "Light", parent);
    light.Emplace<LightComponent>(LightComponent{ .Type = LightType::Spot, .Color = Color{ glm::vec3(0.1f, 0.2f, 0.3f) }, .Intensity = 7.5f, .Range = 3.0f, .InnerConeDegrees = 5.0f, .OuterConeDegrees = 6.0f, .CastsShadow = true });

    const Entity mesh = Add(scene, "Mesh");
    mesh.Emplace<MeshRendererComponent>();
    mesh.Patch<MeshRendererComponent>([&](MeshRendererComponent& renderer)
    {
        renderer.MeshAsset = assets.Database().Find<Mesh>("meshes/thing.obj");
        renderer.MaterialAssets = { assets.Database().Find<Material>("materials/thing.mat") };
        renderer.CastsShadows = false;
    });

    const Entity camera = Add(scene, "Camera");
    camera.Emplace<CameraComponent>(CameraComponent{ .FieldOfViewDegrees = 45.0f, .NearClip = 0.3f, .FarClip = 250.0f });

    scene.Environment = { .Ambient = Color{ glm::vec3(0.2f) }, .Exposure = 2.5f, .ToneMapper = ToneMapper::None };
    scene.MainCamera = CameraID(camera.Get<IdComponent>().Id);
    const std::string text = assets.WriteAsset<SceneAsset>(scene);

    auto loaded = assets.ParseAsset<SceneAsset>(text, "test");
    REQUIRE(loaded);

    CHECK(loaded->Environment == scene.Environment);
    CHECK(loaded->MainCamera == scene.MainCamera);
    CHECK(assets.WriteAsset<SceneAsset>(*loaded) == text);

    REQUIRE(UnderRoot(loaded->Entities).size() == 3);
    const Entity loadedMesh = Root(*loaded, 1);
    CHECK(loadedMesh.Get<IdComponent>().Id == mesh.Get<IdComponent>().Id);
    CHECK(loadedMesh.Get<MeshRendererComponent>().MeshAsset == mesh.Get<MeshRendererComponent>().MeshAsset);

    const Entity loadedParent = Root(*loaded, 0);
    CHECK(loadedParent.Has<InactiveComponent>());
    CHECK(loadedParent.Get<TransformComponent>() == parent.Get<TransformComponent>());
    REQUIRE(loadedParent.Get<RelationshipComponent>().Children.size() == 1);
    CHECK(loaded->Entities.GetEntity(loadedParent.Get<RelationshipComponent>().Children[0]).Get<LightComponent>() == light.Get<LightComponent>());
}

TEST_CASE_METHOD(Fixture, "A collider and a rigid body survive being saved and loaded", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    // A layer that no project has is kept as it is
    SceneAsset scene;
    const Entity crate = Add(scene, "Crate");
    crate.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Size = glm::vec3(1.0f, 2.0f, 3.0f), .Center = glm::vec3(0.0f, 1.0f, 0.5f) }, .Layer = CollisionLayerID::Generate() });
    crate.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Mass = 12.5f, .Kinematic = true, .Fast = true });

    const Entity pill = Add(scene, "Pill");
    pill.Emplace<ColliderComponent>(ColliderComponent{ .Shape = { .Type = ColliderShape::Capsule, .Radius = 0.25f, .Height = 1.5f } });
    pill.Emplace<TriggerComponent>(TriggerComponent{ .Shape = { .Type = ColliderShape::Sphere, .Radius = 3.0f }, .Layer = CollisionLayerID::Generate() });

    const std::string text = assets.WriteAsset<SceneAsset>(scene);
    auto loaded = assets.ParseAsset<SceneAsset>(text, "test");
    REQUIRE(loaded);

    CHECK(Root(*loaded, 0).Get<ColliderComponent>() == crate.Get<ColliderComponent>());
    CHECK(Root(*loaded, 0).Get<RigidBodyComponent>() == crate.Get<RigidBodyComponent>());
    CHECK(Root(*loaded, 1).Get<ColliderComponent>() == pill.Get<ColliderComponent>());
    CHECK(Root(*loaded, 1).Get<TriggerComponent>() == pill.Get<TriggerComponent>());
    CHECK(assets.WriteAsset<SceneAsset>(*loaded) == text);
}

TEST_CASE_METHOD(Fixture, "Existing text reads into a scene and writes back the same", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const std::string text = R"({
  "version": 3,
  "environment": {
    "ambient": [0.05, 0.05, 0.05],
    "exposure": 2.5,
    "toneMapper": "gt7"
  },
  "mainCamera": "00000000-0000-4000-8000-0000000000a2",
  "root": {
    "id": "00000000-0000-4000-8000-0000000000a0",
    "position": [0.0, 0.0, 0.0],
    "rotation": [0.0, 0.0, 0.0, 1.0],
    "scale": [1.0, 1.0, 1.0],
    "children": [
      {
        "id": "00000000-0000-4000-8000-0000000000a1",
        "name": "Parent",
        "position": [1.0, 2.0, 3.0],
        "rotation": [0.0, 0.70710677, 0.0, 0.70710677],
        "scale": [1.0, 1.0, 1.0],
        "health": {
          "max": 3
        },
        "children": [
          {
            "id": "00000000-0000-4000-8000-0000000000a2",
            "name": "Camera",
            "position": [0.0, 0.0, 0.0],
            "rotation": [0.0, 0.0, 0.0, 1.0],
            "scale": [1.0, 1.0, 1.0],
            "camera": {
              "projection": "perspective",
              "fov": 60.0,
              "orthographicSize": 5.0,
              "near": 0.1,
              "far": 1000.0
            }
          },
          {
            "id": "00000000-0000-4000-8000-0000000000a3",
            "name": "Ball",
            "position": [0.0, 0.0, 0.0],
            "rotation": [0.0, 0.0, 0.0, 1.0],
            "scale": [1.0, 1.0, 1.0],
            "collider": {
              "shape": {
                "type": "sphere",
                "size": [1.0, 1.0, 1.0],
                "radius": 2.0,
                "height": 2.0,
                "mesh": null,
                "center": [0.0, 1.0, 0.0]
              },
              "material": null,
              "layer": "00000000-0000-4000-8000-0000000000c1"
            },
            "trigger": {
              "shape": {
                "type": "box",
                "size": [2.0, 2.0, 2.0],
                "radius": 0.5,
                "height": 2.0,
                "mesh": null,
                "center": [0.0, 0.0, 0.0]
              },
              "layer": "00000000-0000-4000-8000-0000000000c1"
            }
          }
        ]
      }
    ]
  }
}
)";

    auto scene = assets.ParseAsset<SceneAsset>(text, "test");
    REQUIRE(scene);

    REQUIRE(UnderRoot(scene->Entities).size() == 1);
    const Entity parent = Root(*scene, 0);
    CHECK(parent.Get<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK(scene->MainCamera == EntityID::FromString("00000000-0000-4000-8000-0000000000a2"));

    const ConstEntity ball = scene->Entities.GetEntity(parent.Get<RelationshipComponent>().Children.at(1));
    CHECK(ball.Get<ColliderComponent>().Shape == CollisionShape{ .Type = ColliderShape::Sphere, .Radius = 2.0f, .Center = { 0.0f, 1.0f, 0.0f } });
    CHECK(ball.Get<TriggerComponent>().Shape == CollisionShape{ .Size = glm::vec3(2.0f) });

    // A component nobody registered is kept as it was
    REQUIRE(parent.Has<UnknownComponents>());
    CHECK(parent.Get<UnknownComponents>().Components.at(0).TypeId == "health");

    CHECK(assets.WriteAsset<SceneAsset>(*scene) == text);
}

TEST_CASE_METHOD(Fixture, "Numbers are written the short way", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    SceneAsset scene;
    scene.Environment.Exposure = 0.1f;
    const std::string text = assets.WriteAsset<SceneAsset>(scene);
    CHECK(text.find("\"exposure\": 0.1,") != std::string::npos);
    CHECK(text.find("0.100000") == std::string::npos);
    CHECK(text.find("\"ambient\": [0.05, 0.05, 0.05]") != std::string::npos);
}

TEST_CASE_METHOD(Fixture, "Every tone mapper survives a save", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    for (const ToneMapper mapper : { ToneMapper::Gt7, ToneMapper::None })
    {
        SceneAsset scene;
        scene.Environment.ToneMapper = mapper;
        const auto parsed = assets.ParseAsset<SceneAsset>(assets.WriteAsset<SceneAsset>(scene), "test");
        REQUIRE(parsed);
        CHECK(parsed->Environment.ToneMapper == mapper);
    }
}

TEST_CASE_METHOD(Fixture, "Scenes saved with ACES, the old tone mapper, load with GT7", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const auto scene = assets.ParseAsset<SceneAsset>(R"({ "version": 1, "environment": { "toneMapper": "aces" } })", "test");
    REQUIRE(scene);
    CHECK(scene->Environment.ToneMapper == ToneMapper::Gt7);
}

TEST_CASE_METHOD(Fixture, "Scene files written by hand work", "[scene files]")
{
    Temp.Write("thing.obj", kTriangleObj);
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    auto scene = assets.ParseAsset<SceneAsset>(WithIds(SceneWith(R"({ "name": "A", "meshRenderer": { "mesh": "thing.obj" } })")), "test");

    REQUIRE(scene);
    REQUIRE(UnderRoot(scene->Entities).size() == 1);

    const Entity root = Root(*scene, 0);
    CHECK(root.Get<IdComponent>().Id);
    CHECK_FALSE(root.Has<InactiveComponent>());
    CHECK(root.Get<TransformComponent>().Scale == glm::vec3(1.0f));
    CHECK(root.Get<MeshRendererComponent>().MeshAsset == assets.Database().Find<Mesh>("thing.obj"));
}

TEST_CASE_METHOD(Fixture, "An entity is off only while its file says \"active\": false, and is saved that way", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const auto parse = [&](std::string_view node)
    {
        auto scene = assets.ParseAsset<SceneAsset>(WithIds(SceneWith(node)), "test");
        REQUIRE(scene);
        REQUIRE(UnderRoot(scene->Entities).size() == 1);
        return std::move(*scene);
    };

    SECTION("False is the tag, and is written back right after the name")
    {
        SceneAsset scene = parse(R"({ "name": "A", "active": false })");
        CHECK(Root(scene, 0).Has<InactiveComponent>());

        const nlohmann::ordered_json j = nlohmann::ordered_json::parse(assets.WriteAsset<SceneAsset>(scene));
        const std::vector<std::string> keys = [&]
        {
            std::vector<std::string> result;
            for (const auto& [key, value] : j.at("root").at("children")[0].items())
                result.push_back(key);
            return result;
        }();

        REQUIRE(keys.size() >= 5);
        CHECK(keys[0] == "id");
        CHECK(keys[1] == "name");
        CHECK(keys[2] == "active");
        CHECK(keys[3] == "position");
        CHECK(j.at("root").at("children")[0].at("active") == false);
    }

    SECTION("True, as older files have it, and no key are active, and no key is written")
    {
        for (const std::string_view node : { R"({ "name": "A", "active": true })", R"({ "name": "A" })" })
        {
            SceneAsset scene = parse(node);
            CHECK_FALSE(Root(scene, 0).Has<InactiveComponent>());

            const nlohmann::ordered_json j = nlohmann::ordered_json::parse(assets.WriteAsset<SceneAsset>(scene));
            CHECK_FALSE(j.at("root").at("children")[0].contains("active"));
        }
    }

    SECTION("Anything but true or false is an error")
    {
        const LogCounter errors(LogLevel::Error, "isn't true or false");
        CHECK_FALSE(assets.ParseAsset<SceneAsset>(WithIds(SceneWith(R"({ "name": "A", "active": "no" })")), "test"));
        CHECK(errors.Count() == 1);
    }
}

TEST_CASE_METHOD(Fixture, "An entity without a name in its file has none, and is written without one", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    auto scene = assets.ParseAsset<SceneAsset>(WithIds(SceneWith(R"({ "position": [1, 2, 3] })")), "test");
    REQUIRE(scene);

    const Entity root = Root(*scene, 0);
    CHECK_FALSE(root.Has<NameComponent>());
    CHECK(root.Get<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));

    nlohmann::ordered_json j = nlohmann::ordered_json::parse(assets.WriteAsset<SceneAsset>(*scene));
    CHECK_FALSE(j.at("root").at("children")[0].contains("name"));

    // One made by Create(id, parent) saves without the name and without active
    const Entity made = scene->Entities.Create(EntityID::Generate(), scene->Entities.GetRoot());
    CHECK(made);

    j = nlohmann::ordered_json::parse(assets.WriteAsset<SceneAsset>(*scene));
    REQUIRE(j.at("root").at("children").size() == 2);
    CHECK_FALSE(j.at("root").at("children")[1].contains("name"));
    CHECK_FALSE(j.at("root").at("children")[1].contains("active"));

    // And one with a name has it back
    auto named = assets.ParseAsset<SceneAsset>(WithIds(SceneWith(R"({ "name": "Here" })")), "test");
    REQUIRE(named);
    CHECK(Root(*named, 0).Get<NameComponent>().Name == "Here");
}

TEST_CASE_METHOD(Fixture, "A broken scene file doesn't load", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    CHECK_FALSE(assets.ParseAsset<SceneAsset>("{ not json", "test"));
    CHECK_FALSE(assets.ParseAsset<SceneAsset>(WithIds(SceneWith(R"({ "position": "here" })")), "test"));
    CHECK_FALSE(assets.ParseAsset<SceneAsset>(WithIds(SceneWith(R"({ "light": 5 })")), "test"));
    CHECK_FALSE(assets.ParseAsset<SceneAsset>(WithIds(SceneWith(R"({ "light": { "intensity": "bright" } })")), "test"));
    CHECK_FALSE(assets.ParseAsset<SceneAsset>(WithIds(SceneWith(R"({ "meshRenderer": { "materials": "thing.mat" } })")), "test"));
}

TEST_CASE_METHOD(Fixture, "An entity without a valid id fails to read, and filling gives it one", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    CHECK_FALSE(assets.ParseAsset<SceneAsset>(SceneWith(R"({ "id": "not hex" })"), "test"));
    CHECK_FALSE(assets.ParseAsset<SceneAsset>(SceneWith(R"({ "name": "A" })"), "test"));

    const auto filled = asset_references::FillMissing(TypeOf<SceneAsset>(), SceneWith(R"({ "name": "A", "children": [ { "name": "B" } ] }, { "id": "00000000-0000-4000-8000-0000000000ff", "name": "C" })"), assets.Database(), "test");
    REQUIRE(filled);

    const nlohmann::ordered_json j = nlohmann::ordered_json::parse(*filled);
    const auto& entities = j.at("root").at("children");
    const auto& child = entities[0].at("children")[0];

    CHECK(EntityID::FromString(entities[0].at("id").get<std::string>()));
    CHECK(EntityID::FromString(child.at("id").get<std::string>()));
    CHECK(entities[0].items().begin().key() == "id");
    CHECK(child.items().begin().key() == "id");
    CHECK(entities[1].at("id") == "00000000-0000-4000-8000-0000000000ff");

    CHECK(assets.ParseAsset<SceneAsset>(*filled, "test"));

    SECTION("Nothing is left to give")
    {
        CHECK_FALSE(asset_references::FillMissing(TypeOf<SceneAsset>(), *filled, assets.Database(), "test"));
    }

    SECTION("Text that isn't a scene is left alone")
    {
        CHECK_FALSE(asset_references::FillMissing(TypeOf<SceneAsset>(), "{ not json", assets.Database(), "test"));
        CHECK_FALSE(asset_references::FillMissing(TypeOf<SceneAsset>(), R"({ "version": 1, "entities": [ { "id": "not hex" } ] })", assets.Database(), "test"));
    }
}

TEST_CASE_METHOD(Fixture, "Of two entities with the same id in a file, the first keeps it and the second gets another", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    // The same id in either case, with the second one under another entity
    const std::string text = SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000aa", "name": "First" },
        { "id": "00000000-0000-4000-8000-0000000000bb", "name": "Parent", "children": [ { "id": "00000000-0000-4000-8000-0000000000AA", "name": "Second" } ] })");

    const LogCounter warnings(LogLevel::Warn, "Two entities have the id 00000000-0000-4000-8000-0000000000aa");
    const auto filled = asset_references::FillMissing(TypeOf<SceneAsset>(), text, assets.Database(), "test");
    REQUIRE(filled);
    CHECK(warnings.Count() == 1);

    auto scene = assets.ParseAsset<SceneAsset>(*filled, "test");
    REQUIRE(scene);

    const Entity first = Root(*scene, 0);
    const Entity second = scene->Entities.GetEntity(Root(*scene, 1).Get<RelationshipComponent>().Children.at(0));

    CHECK(scene->Entities.FindEntity(EntityID::FromString("00000000-0000-4000-8000-0000000000aa")) == first);
    CHECK(second.Get<NameComponent>().Name == "Second");
    CHECK(second.Get<IdComponent>().Id != first.Get<IdComponent>().Id);

    CHECK_FALSE(asset_references::FillMissing(TypeOf<SceneAsset>(), *filled, assets.Database(), "test"));
}

TEST_CASE_METHOD(Fixture, "Entities that came from an instance aren't written", "[scene files]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "name": "Lid", "children": [ { "name": "Knob" } ] }, { "name": "Base" })"));
    Temp.Write("level.scene", SceneWith(R"({ "name": "Here", "position": [5, 0, 0], "instance": "crate.scene" })"));
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    Scene& scene = Open(assets, "level.scene");
    REQUIRE(Root(scene, 0).Get<RelationshipComponent>().Children.size() == 2);

    Root(scene, 0).Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(9.0f); });

    const nlohmann::ordered_json written = nlohmann::ordered_json::parse(WrittenScene(assets, scene));
    const auto& entities = written.at("root").at("children");

    REQUIRE(entities.size() == 1);
    CHECK(entities[0].at("position") == nlohmann::ordered_json::array({ 9.0, 9.0, 9.0 }));
    CHECK(entities[0].contains("instance"));
    CHECK_FALSE(entities[0].contains("children"));
}

TEST_CASE_METHOD(Fixture, "New ids replace every id, and the main camera follows", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    SceneAsset scene;
    const Entity root = Add(scene, "Root");
    const Entity child = Add(scene, "Child", root);
    scene.MainCamera = CameraID(child.Get<IdComponent>().Id);
    const EntityID oldRoot = root.Get<IdComponent>().Id;
    const EntityID oldChild = child.Get<IdComponent>().Id;

    scene_files::GiveNewIds(scene, assets.Types());

    const EntityID newRoot = root.Get<IdComponent>().Id;
    const EntityID newChild = child.Get<IdComponent>().Id;

    CHECK(newRoot);
    CHECK(newChild);
    CHECK(newRoot != newChild);
    CHECK(newRoot != oldRoot);
    CHECK(newChild != oldChild);
    CHECK(scene.MainCamera == newChild);
}

TEST_CASE_METHOD(Fixture, "New ids are followed by the entity ids of a component, and an id of no entity stays", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const TypeInfo* follower = RegisterScriptComponent(assetsRuntime.Types(), "follower", "Follower", { { "target", "Target", EntityID{} } });
    REQUIRE(follower);

    SceneAsset scene;
    const Entity leader = Add(scene, "Leader");
    const Entity chaser = Add(scene, "Chaser");
    chaser.Emplace(*follower);

    const EntityID elsewhere = EntityID::Generate();
    SetScriptValue(chaser, *follower, "target", leader.Get<IdComponent>().Id);

    scene_files::GiveNewIds(scene, assets.Types());

    CHECK(ScriptValue<EntityID>(chaser, *follower, "target") == leader.Get<IdComponent>().Id);

    SetScriptValue(chaser, *follower, "target", elsewhere);
    scene_files::GiveNewIds(scene, assets.Types());
    CHECK(ScriptValue<EntityID>(chaser, *follower, "target") == elsewhere);
}

TEST_CASE_METHOD(Fixture, "A new scene is read from the template without loading it", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const SceneID templateId = assets.Database().Find<SceneAsset>("engine/scenes/internal/SC_NewScene.scene");
    REQUIRE(templateId);

    const std::optional<SceneAsset> fresh = scene_files::New(assets);
    REQUIRE(fresh);
    CHECK_FALSE(assets.Find(templateId));
    CHECK_FALSE(UnderRoot(fresh->Entities).empty());

    SECTION("It is a scene with a light, and each one has ids of its own")
    {
        const Entity sun = Root(const_cast<SceneAsset&>(*fresh), 0);
        CHECK(sun.Get<NameComponent>().Name == "Sun");
        CHECK(sun.Get<LightComponent>().Type == LightType::Directional);

        const std::optional<SceneAsset> other = scene_files::New(assets);
        REQUIRE(other);
        CHECK(Root(const_cast<SceneAsset&>(*other), 0).Get<IdComponent>().Id != sun.Get<IdComponent>().Id);
    }

    SECTION("And can be made a file, and deleted")
    {
        const SceneID id = assets.Create<SceneAsset>("scenes/new.scene", *fresh);
        REQUIRE(id);
        CHECK(fs::exists(Temp.Path() / "scenes/new.scene.meta"));
        CHECK_FALSE(assets.Create<SceneAsset>("scenes/new.scene", *fresh));
        CHECK_FALSE(assets.Create<SceneAsset>("scenes/wrong.mat", *fresh));

        REQUIRE(assets.Delete(id));
        CHECK_FALSE(assets.Database().GetInfo(id));
    }
}

TEST_CASE_METHOD(Fixture, "An empty material slot stays empty in the file", "[scene files]")
{
    Temp.Write("thing.obj", "mtllib thing.mtl\nusemtl Paint\nv 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n");
    Temp.Write("thing.mtl", "newmtl Paint\n");
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    SceneAsset scene;
    Add(scene, "Mesh").Emplace<MeshRendererComponent>(MeshRendererComponent{ .MeshAsset = assets.Database().Find<Mesh>("thing.obj") });

    // Not the material it draws with, so one made for the slot later gets used
    auto loaded = assets.ParseAsset<SceneAsset>(assets.WriteAsset<SceneAsset>(scene), "test");
    REQUIRE(loaded);
    CHECK(Root(*loaded, 0).Get<MeshRendererComponent>().MaterialAssets.empty());
}

TEST_CASE_METHOD(Fixture, "A scene keeps its references to missing files", "[scene files]")
{
    const fs::path meshFile = Temp.Write("thing.obj", kTriangleObj);
    const fs::path materialFile = Temp.Write("thing.mat", kMaterial);
    const fs::path crateFile = Temp.Write("crate.scene", SceneWith(""));
    const fs::path levelFile = Temp.Write("level.scene", SceneWith(
        R"({ "name": "Mesh", "meshRenderer": { "mesh": "thing.obj", "materials": [ "thing.mat" ] } }, )" + InstanceOf("Crate", "crate.scene")));

    // Saved once, for the references to have their guids
    {
        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        Scene& scene = Open(assets, "level.scene");
        const SceneID id = assets.Database().Find<SceneAsset>("level.scene");
        REQUIRE(SaveScene(assets, id, scene));
    }

    const std::string saved = ReadText(levelFile);

    // Moved away with their meta files, as if they were missing for a while
    std::vector<fs::path> moved;
    for (const fs::path& file : { meshFile, materialFile, crateFile })
    {
        moved.push_back(file);
        moved.push_back(meta::PathFor(file));
    }

    for (const fs::path& file : moved)
        fs::rename(file, fs::path(file) += ".away");

    {
        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        Scene& scene = Open(assets, "level.scene");

        REQUIRE(UnderRoot(scene).size() == 2);
        const auto& renderer = Root(scene, 0).Get<MeshRendererComponent>();
        CHECK(assets.Database().GetMissing(renderer.MeshAsset)->Path == "thing.obj");
        CHECK(assets.Database().GetMissing(renderer.MaterialAssets.at(0))->Path == "thing.mat");
        CHECK(assets.Database().GetMissing(Root(scene, 1).Get<SceneInstanceComponent>().Scene)->Path == "crate.scene");

        REQUIRE(SaveScene(assets, assets.Database().Find<SceneAsset>("level.scene"), scene));
        CHECK(ReadText(levelFile) == saved);
    }

    for (const fs::path& file : moved)
        fs::rename(fs::path(file) += ".away", file);

    {
        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        Scene& scene = Open(assets, "level.scene");

        const auto& renderer = Root(scene, 0).Get<MeshRendererComponent>();
        CHECK(assets.Find(renderer.MeshAsset));
        CHECK(renderer.MaterialAssets.at(0) == assets.Database().FindId("thing.mat"));
        CHECK(Root(scene, 1).Get<SceneInstanceComponent>().Scene == assets.Database().Find<SceneAsset>("crate.scene"));
    }
}

TEST_CASE_METHOD(Fixture, "A missing material stays in its slot", "[scene files]")
{
    Temp.Write("thing.obj", kTriangleObj);
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const std::string text = WithIds(SceneWith(R"({ "meshRenderer": { "mesh": "thing.obj", "materials": [ "gone.mat" ] } })"));
    auto scene = assets.ParseAsset<SceneAsset>(text, "test");
    REQUIRE(scene);

    const auto& renderer = Root(*scene, 0).Get<MeshRendererComponent>();
    CHECK(assets.Database().IsMissing(renderer.MaterialAssets.at(0)));
    CHECK(assets.WriteAsset<SceneAsset>(*scene).find("gone.mat") != std::string::npos);
}

TEST_CASE_METHOD(Fixture, "Moving a file updates the scenes referencing it", "[scene files]")
{
    Temp.Write("old.obj", kTriangleObj);
    Temp.Write("old.mat", kMaterial);
    Temp.Write("old.scene", SceneWith(""));

    const fs::path file = Temp.Write("level.scene", SceneWith(R"({
        "name": "Parent",
        "meshRenderer": { "mesh": "old.obj", "materials": [ "old.mat", null ] },
        "children": [ { "name": "Child", "instance": "old.scene" } ]
    })"));

    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const MeshID mesh = assets.Database().Find<Mesh>("old.obj");
    const MaterialID material = assets.Database().Find<Material>("old.mat");
    const SceneID source = assets.Database().Find<SceneAsset>("old.scene");

    REQUIRE(assets.Rename(mesh, "folder/new.obj"));
    REQUIRE(assets.Rename(material, "folder/new.mat"));
    REQUIRE(assets.Rename(source, "folder/new.scene"));

    ProjectRuntime reopenedRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& reopened = reopenedRuntime.Assets();
    Scene& scene = Open(reopened, "level.scene");

    const Entity parent = Root(scene, 0);
    const auto& renderer = parent.Get<MeshRendererComponent>();
    CHECK(renderer.MeshAsset == mesh);
    CHECK(renderer.MaterialAssets[0] == material);
    CHECK_FALSE(renderer.MaterialAssets[1]);

    const Entity child = scene.GetEntity(parent.Get<RelationshipComponent>().Children[0]);
    CHECK(child.Get<SceneInstanceComponent>().Scene == source);
    CHECK(ReadText(file).find("folder/new.scene") != std::string::npos);
}

TEST_CASE_METHOD(Fixture, "A component that isn't registered is kept as it was, until it is registered first", "[scene files]")
{
    const std::string text = WithIds(SceneWith(R"({ "name": "Door", "health": { "max": 3 }, "light": { "type": "spot" } })"));
    Temp.Write("door.scene", text);

    SECTION("Written again with it")
    {
        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        auto scene = assets.ParseAsset<SceneAsset>(text, "test");
        REQUIRE(scene);

        const Entity door = Root(*scene, 0);
        REQUIRE(door.Has<UnknownComponents>());
        CHECK(door.Has<LightComponent>());

        const std::string written = assets.WriteAsset<SceneAsset>(*scene);
        CHECK(written.find(R"("max": 3)") != std::string::npos);

        const auto again = assets.ParseAsset<SceneAsset>(written, "test");
        REQUIRE(again);
        CHECK(assets.WriteAsset<SceneAsset>(*again) == written);
    }

    SECTION("A component registered before the scene is loaded is read as registered")
    {
        // Once for the metas, as a file that is new to the project is read when the assets are scanned
        { ProjectRuntime scanned(GetEngineResources(), RegisterEngineTypes, Temp.Path()); }

        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        REQUIRE_FALSE(assets.Find(assets.Database().Find<SceneAsset>("door.scene")));
        REQUIRE(RegisterScriptComponent(assetsRuntime.Types(), "health", "Health", { { "max", "Max", int32_t{ 1 } } }));

        Scene& scene = Open(assets, "door.scene");
        const Entity door = Root(scene, 0);

        const TypeInfo* health = assets.Types().Find("health");
        REQUIRE(health);
        CHECK(door.Has(*health));
        CHECK_FALSE(door.Has<UnknownComponents>());
    }
}

TEST_CASE_METHOD(Fixture, "A component registered at runtime is saved and loaded with its values", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const TypeInfo* everything = RegisterScriptComponent(assetsRuntime.Types(), "everything", "Everything", {
        { "flag", "Flag", false },
        { "count", "Count", int32_t{ 0 } },
        { "amount", "Amount", 0.0f },
        { "offset", "Offset", glm::vec3(0.0f) },
        { "tint", "Tint", Color{} },
        { "title", "Title", std::string() },
        { "target", "Target", EntityID{} } });
    REQUIRE(everything);

    SceneAsset scene;
    const Entity thing = Add(scene, "Thing");
    thing.Emplace(*everything);

    SetScriptValue(thing, *everything, "flag", true);
    SetScriptValue(thing, *everything, "count", int32_t{ 7 });
    SetScriptValue(thing, *everything, "amount", 1.25f);
    SetScriptValue(thing, *everything, "offset", glm::vec3(1.0f, -2.0f, 3.5f));
    SetScriptValue(thing, *everything, "tint", Color{ glm::vec3(0.5f, 0.25f, 0.125f) });
    SetScriptValue(thing, *everything, "title", std::string("hello"));
    SetScriptValue(thing, *everything, "target", EntityID::Generate());

    const std::string text = assets.WriteAsset<SceneAsset>(scene);
    CHECK(text.find(R"("everything")") != std::string::npos);

    auto loaded = assets.ParseAsset<SceneAsset>(text, "test");
    REQUIRE(loaded);

    const Entity read = Root(*loaded, 0);
    REQUIRE(read.Has(*everything));
    CHECK(Equal(read.Find(*everything), thing.Find(*everything)));
    CHECK(assets.WriteAsset<SceneAsset>(*loaded) == text);

    SECTION("Where it isn't registered, the file keeps it as it was")
    {
        ProjectRuntime otherRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& other = otherRuntime.Assets();

        auto unregistered = other.ParseAsset<SceneAsset>(text, "test");
        REQUIRE(unregistered);
        CHECK(Root(*unregistered, 0).Has<UnknownComponents>());
        CHECK(other.WriteAsset<SceneAsset>(*unregistered) == text);
    }
}

TEST_CASE_METHOD(Fixture, "A light's fields are read from a file as they were written before", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    auto scene = assets.ParseAsset<SceneAsset>(WithIds(SceneWith(R"({ "light": { "type": "spot", "color": [ 1.0, 0.5, 0.2 ], "intensity": 10.0, "range": 12.0,
        "innerCone": 20.0, "outerCone": 35.0, "castsShadow": true } })")), "test");
    REQUIRE(scene);

    CHECK(Root(*scene, 0).Get<LightComponent>() == LightComponent{ .Type = LightType::Spot, .Color = Color{ glm::vec3(1.0f, 0.5f, 0.2f) }, .Intensity = 10.0f, .Range = 12.0f,
                                                                           .InnerConeDegrees = 20.0f, .OuterConeDegrees = 35.0f, .CastsShadow = true });

    SECTION("A type it doesn't know is a point light, with a warning")
    {
        auto unknown = assets.ParseAsset<SceneAsset>(WithIds(SceneWith(R"({ "light": { "type": "laser" } })")), "test");
        REQUIRE(unknown);
        CHECK(Root(*unknown, 0).Get<LightComponent>().Type == LightType::Point);
    }
}

TEST_CASE_METHOD(Fixture, "A transform's keys stay at the node's level", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    auto scene = assets.ParseAsset<SceneAsset>(WithIds(SceneWith(R"({ "name": "A", "position": [1, 2, 3], "scale": [2, 2, 2] })")), "test");
    REQUIRE(scene);

    const auto& transform = Root(*scene, 0).Get<TransformComponent>();
    CHECK(transform.Position == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK(transform.Rotation == glm::identity<glm::quat>());
    CHECK(transform.Scale == glm::vec3(2.0f));

    const std::string text = assets.WriteAsset<SceneAsset>(*scene);
    CHECK(text.find("\"position\": [1.0, 2.0, 3.0]") != std::string::npos);
    CHECK(text.find("\"transform\"") == std::string::npos);
}

TEST_CASE_METHOD(Fixture, "A file saved before reads and writes back the same", "[scene files]")
{
    std::ifstream stream(std::string(CRIMSON_SOURCE_DIR) + "/samples/Demo/assets/scenes/demo.scene", std::ios::binary);
    REQUIRE(stream);

    // Git may have checked it out with CRLF
    std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    std::erase(text, '\r');

    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const auto scene = assets.ParseAsset<SceneAsset>(text, "demo.scene");
    REQUIRE(scene);
    CHECK_FALSE(UnderRoot(scene->Entities).empty());
    CHECK(assets.WriteAsset<SceneAsset>(*scene) == text);
}

TEST_CASE_METHOD(Fixture, "An orthographic camera survives being saved and loaded", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const CameraComponent camera{ .Projection = CameraProjection::Orthographic, .OrthographicSize = 7.5f, .NearClip = 0.5f, .FarClip = 90.0f };

    SceneAsset scene;
    Add(scene, "Camera").Emplace<CameraComponent>(camera);

    const std::string text = assets.WriteAsset<SceneAsset>(scene);
    CHECK(text.find("\"projection\": \"orthographic\"") != std::string::npos);

    auto parsed = assets.ParseAsset<SceneAsset>(text, "test");
    REQUIRE(parsed);
    CHECK(Root(*parsed, 0).Get<CameraComponent>() == camera);
}

TEST_CASE_METHOD(Fixture, "A scene file without a main camera loads it as unset", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const auto scene = assets.ParseAsset<SceneAsset>(R"({ "version": 1, "environment": { "exposure": 2.0 }, "entities": [ { "id": "00000000-0000-4000-8000-0000000000a1", "name": "A" } ] })", "test");

    REQUIRE(scene);
    CHECK_FALSE(scene->MainCamera);
    CHECK(scene->Environment.Exposure == 2.0f);
    CHECK(assets.WriteAsset<SceneAsset>(*scene).find("mainCamera") == std::string::npos);
}

TEST_CASE_METHOD(Fixture, "A main camera that isn't there keeps its reference", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    SceneAsset scene;
    scene.MainCamera = CameraID(EntityID::Generate());
    const std::string text = assets.WriteAsset<SceneAsset>(scene);
    CHECK(text.find("\"mainCamera\"") != std::string::npos);

    const auto parsed = assets.ParseAsset<SceneAsset>(text, "test");
    REQUIRE(parsed);
    CHECK(parsed->MainCamera == scene.MainCamera);
    CHECK(assets.WriteAsset<SceneAsset>(*parsed) == text);
}

TEST_CASE_METHOD(Fixture, "References found by path get their guids", "[scene files]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000a1", "name": "Crate" })"));
    Temp.Write("materials/thing.mat", kMaterial);
    Temp.Write("materials/other.mat", kMaterial);
    Temp.Write("meshes/thing.obj", kTriangleObj);
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const AssetID crate = assets.Database().FindId("crate.scene");
    const AssetID material = assets.Database().FindId("materials/thing.mat");
    REQUIRE(crate);
    REQUIRE(material);

    const auto refTo = [](AssetID id, std::string_view path)
    {
        return nlohmann::ordered_json{ { "guid", id.ToString() }, { "path", path } };
    };

    // Only the guids are of interest here, so the entities get their ids first
    const auto fillGuids = [&](std::string text)
    {
        return asset_references::FillMissing(TypeOf<SceneAsset>(), WithIds(std::move(text)), assets.Database(), "test");
    };

    SECTION("A path alone gets its guid, in an instance and in an asset field")
    {
        const auto filled = fillGuids(SceneWith(InstanceOf("Crate", "crate.scene") + R"(, { "meshRenderer": { "materials": [ "materials/thing.mat" ] } })"));
        REQUIRE(filled);

        const nlohmann::ordered_json j = nlohmann::ordered_json::parse(*filled);
        CHECK(j.at("root").at("children")[0].at("instance") == refTo(crate, "crate.scene"));
        CHECK(j.at("root").at("children")[1].at("meshRenderer").at("materials")[0] == refTo(material, "materials/thing.mat"));
        CHECK_FALSE(fillGuids(*filled));
    }

    SECTION("A stale guid warns once, and is repaired to the real one")
    {
        const LogCounter warnings(LogLevel::Warn, "stale guid");
        const auto filled = fillGuids(SceneWith(R"({ "instance": { "guid": ")" + AssetID::Generate().ToString() + R"(", "path": "crate.scene" } })"));

        REQUIRE(filled);
        CHECK(nlohmann::ordered_json::parse(*filled).at("root").at("children")[0].at("instance") == refTo(crate, "crate.scene"));
        CHECK(warnings.Count() == 1);
    }

    SECTION("What finds nothing, or the wrong type, is left as it is")
    {
        const LogCounter warnings(LogLevel::Warn, "");

        CHECK_FALSE(fillGuids(SceneWith(InstanceOf("A", "no/such.scene"))));
        CHECK_FALSE(fillGuids(SceneWith(InstanceOf("A", "materials/thing.mat"))));
        CHECK(warnings.Count() == 0);
    }

    SECTION("Parse reads every reference the walk fills")
    {
        const std::string text = WithIds(SceneWith(R"({ "meshRenderer": { "mesh": "meshes/thing.obj", "materials": [ "materials/thing.mat" ] }, "children": [ )" + InstanceOf("Crate", "crate.scene") + " ] }"));

        const auto filled = asset_references::FillMissing(TypeOf<SceneAsset>(), text, assets.Database(), "test");
        REQUIRE(filled);

        const nlohmann::ordered_json file = nlohmann::ordered_json::parse(*filled);
        const nlohmann::ordered_json& entity = file.at("root").at("children")[0];
        CHECK(entity.at("meshRenderer").at("mesh").contains("guid"));
        CHECK(entity.at("children")[0].at("instance").contains("guid"));

        for (const std::string& source : { text, *filled })
        {
            auto scene = assets.ParseAsset<SceneAsset>(source, "test");
            REQUIRE(scene);

            const Entity root = Root(*scene, 0);
            CHECK(root.Get<MeshRendererComponent>().MeshAsset == assets.Database().Find<Mesh>("meshes/thing.obj"));

            const Entity child = scene->Entities.GetEntity(root.Get<RelationshipComponent>().Children.at(0));
            CHECK(child.Get<SceneInstanceComponent>().Scene == assets.Database().Find<SceneAsset>("crate.scene"));
        }
    }
}

TEST_CASE_METHOD(Fixture, "Reading a scene with a list that isn't a list says so once", "[scene files]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const LogCounter errors(LogLevel::Error, "isn't a list");
    CHECK_FALSE(assets.ParseAsset<SceneAsset>(WithIds(SceneWith(R"({ "meshRenderer": { "materials": "thing.mat" } })")), "test"));
    CHECK(errors.Count() == 1);
}
