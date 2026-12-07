#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/asset_manager/asset_references.hpp>
#include <crimson/asset_manager/formats/scene_format.hpp>
#include <crimson/asset_manager/meta_file.hpp>
#include <crimson/asset_manager/importers/material_asset.hpp>
#include <crimson/asset_manager/importers/mesh_asset.hpp>
#include <crimson/asset_manager/importers/scene_asset.hpp>

#include <crimson/scene/scene_renderer.hpp>
#include <crimson/scene/scene_serializer.hpp>

#include "support/fake_gpu.hpp"
#include "support/log_counter.hpp"
#include "support/scene_fields.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::FakeGpuResourceManager;
using crimson::tests::FieldOf;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace fs = std::filesystem;

namespace
{
    constexpr std::string_view kTriangleObj = "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n";
    constexpr std::string_view kMaterial = R"({ "shader": "engine/shaders/S_Lit.hlsl" })";

    std::string ReadFile(const fs::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }

    std::string SceneWith(std::string_view entities)
    {
        return R"({ "version": 1, "entities": [ )" + std::string(entities) + " ] }";
    }

    const ReferenceWalk& SceneWalk(const AssetManager& assets)
    {
        return *assets.Formats().Find(AssetType::Of<SceneAsset>())->References();
    }

    std::optional<std::string> UpdateScene(std::string_view text, const std::unordered_map<std::string, AssetID>& moved, const AssetManager& assets)
    {
        return asset_references::UpdateMoved(SceneWalk(assets), text, moved, assets.Database());
    }

    // The ids and the guids of references found by path
    std::optional<std::string> FillScene(std::string_view text, const AssetManager& assets, std::string_view name)
    {
        return asset_references::FillMissing(SceneWalk(assets), text, assets.Database(), name);
    }

    // Parse wants ids, which hand-written text in a test leaves out. The format gives them without looking at any file.
    std::string WithIds(std::string text)
    {
        const AssetDatabase database(".");
        const ComponentRegistry components(database);

        return asset_references::FillMissing(SceneFormat(components), text, database, "test").value_or(text);
    }

    std::string InstanceOf(std::string_view name, std::string_view path)
    {
        return R"({ "name": ")" + std::string(name) + R"(", "instance": ")" + std::string(path) + R"(" })";
    }

    struct Fixture
    {
        TempFolder Temp;
        FakeGpuResourceManager Gpu;

        void Open(AssetManager& assets, std::string_view path, Scene& scene) const
        {
            const SceneID id = assets.Database().Find<SceneAsset>(path);
            const auto data = assets.Loader().Read(id);
            REQUIRE(data);
            InstantiateScene(*data, scene, {}, assets.Components(), assets.Loader(), id);
        }
    };
}

TEST_CASE_METHOD(Fixture, "A scene survives being saved and loaded", "[scene data]")
{
    Temp.Write("meshes/thing.obj", kTriangleObj);
    Temp.Write("materials/thing.mat", kMaterial);
    AssetManager assets(Gpu, Temp.Path());

    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    parent.GetComponent<NameComponent>().Active = false;

    auto& transform = parent.GetComponent<TransformComponent>();
    transform.Position = glm::vec3(1.5f, -2.25f, 3.1f);
    transform.RotationDegrees = glm::vec3(190.0f, -45.5f, 370.0f); // doesn't change into equal angles
    transform.Scale = glm::vec3(0.1f, 2.0f, 3.0f);

    const Entity light = scene.CreateEntity("Light", parent);
    light.AddComponent<LightComponent>(LightComponent{ .Type = LightType::Spot, .Color = glm::vec3(0.1f, 0.2f, 0.3f), .Intensity = 7.5f, .Range = 3.0f, .InnerConeDegrees = 5.0f, .OuterConeDegrees = 6.0f, .CastsShadow = true });

    const Entity mesh = scene.CreateEntity("Mesh");
    auto& renderer = mesh.AddComponent<MeshRendererComponent>();
    renderer.MeshAsset = assets.Database().Find<MeshAsset>("meshes/thing.obj");
    renderer.MaterialAssets = { assets.Database().Find<MaterialAsset>("materials/thing.mat") };
    renderer.CastsShadows = false;
    REQUIRE(assets.Loader().Get(renderer.MeshAsset));

    const Entity camera = scene.CreateEntity("Camera");
    camera.AddComponent<CameraComponent>(CameraComponent{ .FieldOfViewDegrees = 45.0f, .NearClip = 0.3f, .FarClip = 250.0f });

    const SceneSettings settings{ .Ambient = glm::vec3(0.2f), .MainCamera = camera.GetComponent<NameComponent>().Id, .PostProcessing = { .Exposure = 2.5f, .Mapper = ToneMapper::None } };
    const SceneData saved = CaptureScene(scene, settings, assets.Components());

    const auto parsed = assets.Loader().Parse<SceneAsset>(assets.Loader().Write<SceneAsset>(saved), "test");
    REQUIRE(parsed);
    CHECK(*parsed == saved);

    Scene loaded;
    InstantiateScene(*parsed, loaded, {}, assets.Components(), assets.Loader(), {});
    CHECK(CaptureScene(loaded, settings, assets.Components()) == saved);

    REQUIRE(loaded.GetRoots().size() == 3);
    const Entity loadedMesh = loaded.GetEntity(loaded.GetRoots()[1]);
    CHECK(loadedMesh.GetComponent<NameComponent>().Id == mesh.GetComponent<NameComponent>().Id);
    CHECK(assets.Loader().Get(loadedMesh.GetComponent<MeshRendererComponent>().MeshAsset));
}

TEST_CASE_METHOD(Fixture, "Numbers are written the short way", "[scene data]")
{
    AssetManager assets(Gpu, Temp.Path());

    SceneData data;
    data.Settings.PostProcessing.Exposure = 0.1f;

    const std::string text = assets.Loader().Write<SceneAsset>(data);
    CHECK(text.find("\"exposure\": 0.1,") != std::string::npos);
    CHECK(text.find("0.100000") == std::string::npos);
    CHECK(text.find("\"ambient\": [0.05, 0.05, 0.05]") != std::string::npos);
}

TEST_CASE_METHOD(Fixture, "Every tone mapper survives a save", "[scene data]")
{
    AssetManager assets(Gpu, Temp.Path());

    for (const ToneMapper mapper : { ToneMapper::Gt7, ToneMapper::None })
    {
        SceneData data;
        data.Settings.PostProcessing.Mapper = mapper;

        const auto parsed = assets.Loader().Parse<SceneAsset>(assets.Loader().Write<SceneAsset>(data), "test");
        REQUIRE(parsed);
        CHECK(parsed->Settings.PostProcessing.Mapper == mapper);
    }
}

TEST_CASE_METHOD(Fixture, "Scenes saved with ACES, the old tone mapper, load with GT7", "[scene data]")
{
    AssetManager assets(Gpu, Temp.Path());

    const auto data = assets.Loader().Parse<SceneAsset>(R"({ "version": 1, "environment": { "toneMapper": "aces" } })", "test");
    REQUIRE(data);
    CHECK(data->Settings.PostProcessing.Mapper == ToneMapper::Gt7);
}

TEST_CASE_METHOD(Fixture, "Scene files written by hand work", "[scene data]")
{
    Temp.Write("thing.obj", kTriangleObj);
    AssetManager assets(Gpu, Temp.Path());

    const auto data = assets.Loader().Parse<SceneAsset>(WithIds(SceneWith(R"({ "name": "A", "meshRenderer": { "mesh": "thing.obj" } })")), "test");

    REQUIRE(data);
    REQUIRE(data->Roots.size() == 1);
    CHECK(data->Roots[0].Id);
    CHECK(data->Roots[0].Active);
    CHECK(FieldOf<glm::vec3>(assets.Components(), data->Roots[0], "transform", "scale") == glm::vec3(1.0f));
    CHECK(FieldOf<AssetID>(assets.Components(), data->Roots[0], "meshRenderer", "mesh") == assets.Database().Find<MeshAsset>("thing.obj"));
}

TEST_CASE_METHOD(Fixture, "A broken scene file doesn't load", "[scene data]")
{
    AssetManager assets(Gpu, Temp.Path());

    CHECK_FALSE(assets.Loader().Parse<SceneAsset>("{ not json", "test"));
    CHECK_FALSE(assets.Loader().Parse<SceneAsset>(R"({ "version": 2 })", "test"));
    CHECK_FALSE(assets.Loader().Parse<SceneAsset>(R"({ "version": 0 })", "test"));
    CHECK_FALSE(assets.Loader().Parse<SceneAsset>(WithIds(SceneWith(R"({ "position": "here" })")), "test"));
    CHECK_FALSE(assets.Loader().Parse<SceneAsset>(SceneWith(R"({ "id": "not hex" })"), "test"));
    CHECK_FALSE(assets.Loader().Parse<SceneAsset>(SceneWith(R"({ "name": "A" })"), "test"));
    CHECK_FALSE(assets.Loader().Parse<SceneAsset>(WithIds(SceneWith(R"({ "light": 5 })")), "test"));
    CHECK_FALSE(assets.Loader().Parse<SceneAsset>(WithIds(SceneWith(R"({ "light": { "intensity": "bright" } })")), "test"));
}

TEST_CASE_METHOD(Fixture, "Entities without an id are given one", "[scene data]")
{
    AssetManager assets(Gpu, Temp.Path());

    const std::string text = SceneWith(R"({ "name": "A", "children": [ { "name": "B" } ] }, { "id": "00000000-0000-4000-8000-0000000000ff", "name": "C" })");

    const auto filled = FillScene(text, assets, "test");
    REQUIRE(filled);

    const nlohmann::ordered_json j = nlohmann::ordered_json::parse(*filled);
    const auto& entities = j.at("entities");
    const auto& child = entities[0].at("children")[0];

    CHECK(AssetID::FromString(entities[0].at("id").get<std::string>()));
    CHECK(AssetID::FromString(child.at("id").get<std::string>()));
    CHECK(entities[0].items().begin().key() == "id");
    CHECK(child.items().begin().key() == "id");
    CHECK(entities[1].at("id") == "00000000-0000-4000-8000-0000000000ff");

    SECTION("Nothing is left to give")
    {
        CHECK_FALSE(FillScene(*filled, assets, "test"));
    }

    SECTION("Text that isn't a scene is left alone")
    {
        CHECK_FALSE(FillScene("{ not json", assets, "test"));
        CHECK_FALSE(FillScene(R"({ "version": 1, "entities": [ { "id": "not hex" } ] })", assets, "test"));
    }
}

TEST_CASE_METHOD(Fixture, "New ids replace every id, and the main camera follows", "[scene data]")
{
    SceneData data;
    SceneNode child{ .Id = AssetID::Generate(), .Name = "Child" };
    SceneNode root{ .Id = AssetID::Generate(), .Name = "Root" };
    root.Children.push_back(child);
    data.Roots.push_back(root);
    data.Settings.MainCamera = child.Id;

    SceneData renewed = data;
    scene_data::GiveNewIds(renewed);

    const AssetID newRoot = renewed.Roots[0].Id;
    const AssetID newChild = renewed.Roots[0].Children[0].Id;

    CHECK(newRoot);
    CHECK(newChild);
    CHECK(newRoot != newChild);
    CHECK(newRoot != root.Id);
    CHECK(newChild != child.Id);
    CHECK(renewed.Settings.MainCamera == newChild);
}

TEST_CASE_METHOD(Fixture, "An empty material slot stays empty in the file", "[scene data]")
{
    Temp.Write("thing.obj", "mtllib thing.mtl\nusemtl Paint\nv 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n");
    Temp.Write("thing.mtl", "newmtl Paint\n");
    AssetManager assets(Gpu, Temp.Path());

    Scene scene;
    auto& renderer = scene.CreateEntity("Mesh").AddComponent<MeshRendererComponent>();
    renderer.MeshAsset = assets.Database().Find<MeshAsset>("thing.obj");

    // Not the material it draws with, so one made for the slot later gets used
    const SceneData data = CaptureScene(scene, {}, assets.Components());
    CHECK(FieldOf<std::vector<AssetID>>(assets.Components(), data.Roots[0], "meshRenderer", "materials").empty());

    Scene loaded;
    InstantiateScene(*assets.Loader().Parse<SceneAsset>(assets.Loader().Write<SceneAsset>(data), "test"), loaded, {}, assets.Components(), assets.Loader(), {});

    const Entity entity = loaded.GetEntity(loaded.GetRoots()[0]);
    CHECK(entity.GetComponent<MeshRendererComponent>().MaterialAssets.empty());
}

TEST_CASE_METHOD(Fixture, "An instance's entities come from its scene", "[scene data]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "name": "Lid", "position": [0, 1, 0], "children": [ { "name": "Knob" } ] }, { "name": "Base" })"));
    const fs::path level = Temp.Write("level.scene", SceneWith(R"({ "name": "Here", "position": [5, 0, 0], "instance": "crate.scene" })"));
    AssetManager assets(Gpu, Temp.Path());

    Scene scene;
    Open(assets, "level.scene", scene);

    REQUIRE(scene.GetRoots().size() == 1);
    const Entity root = scene.GetEntity(scene.GetRoots()[0]);

    SECTION("It holds the source's roots, which can't be changed")
    {
        CHECK(root.GetComponent<NameComponent>().Name == "Here");
        CHECK(root.GetComponent<SceneInstanceComponent>().Scene == assets.Database().Find<SceneAsset>("crate.scene"));
        CHECK_FALSE(root.HasComponent<InstancedComponent>());

        const auto& children = root.GetComponent<RelationshipComponent>().Children;
        REQUIRE(children.size() == 2);

        const Entity lid = scene.GetEntity(children[0]);
        CHECK(lid.GetComponent<NameComponent>().Name == "Lid");
        CHECK(lid.GetComponent<TransformComponent>().Position == glm::vec3(0.0f, 1.0f, 0.0f));
        CHECK(lid.HasComponent<InstancedComponent>());

        const Entity knob = scene.GetEntity(lid.GetComponent<RelationshipComponent>().Children[0]);
        CHECK(knob.HasComponent<InstancedComponent>());
    }

    SECTION("Saving only keeps the instance itself")
    {
        root.GetComponent<TransformComponent>().Position = glm::vec3(9.0f);

        const SceneData data = CaptureScene(scene, {}, assets.Components());

        REQUIRE(data.Roots.size() == 1);
        CHECK(FieldOf<glm::vec3>(assets.Components(), data.Roots[0], "transform", "position") == glm::vec3(9.0f));
        CHECK(data.Roots[0].Instance == assets.Database().Find<SceneAsset>("crate.scene"));
        CHECK(data.Roots[0].Children.empty());
    }

    SECTION("A changed source shows when it is opened again")
    {
        Temp.Write("crate.scene", SceneWith(R"({ "name": "Only" })"));

        Scene again;
        Open(assets, "level.scene", again);

        const auto& children = again.GetEntity(again.GetRoots()[0]).GetComponent<RelationshipComponent>().Children;
        REQUIRE(children.size() == 1);
        CHECK(again.GetEntity(children[0]).GetComponent<NameComponent>().Name == "Only");
    }

    SECTION("Emptying it leaves the entity with its reference")
    {
        EmptySceneInstance(root, scene);

        CHECK(root.GetComponent<RelationshipComponent>().Children.empty());
        CHECK(CaptureScene(scene, {}, assets.Components()).Roots[0].Instance == assets.Database().FindId("crate.scene"));
    }
}

TEST_CASE_METHOD(Fixture, "A new instance is named after its file and placed under the parent", "[scene data]")
{
    Temp.Write("props/crate.scene", SceneWith(R"({ "name": "Lid" })"));
    AssetManager assets(Gpu, Temp.Path());

    Scene scene;
    const Entity parent = scene.CreateEntity("Parent");
    const Entity instance = CreateSceneInstance(assets.Database().Find<SceneAsset>("props/crate.scene"), scene, parent, assets.Components(), assets.Loader(), {});

    REQUIRE(instance);
    CHECK(instance.GetComponent<NameComponent>().Name == "crate");
    CHECK(instance.GetComponent<RelationshipComponent>().Parent == parent.GetHandle());
    CHECK(instance.GetComponent<RelationshipComponent>().Children.size() == 1);

    CHECK_FALSE(CreateSceneInstance(SceneID{}, scene, {}, assets.Components(), assets.Loader(), {}));
}

TEST_CASE_METHOD(Fixture, "A scene containing itself doesn't go on forever", "[scene data]")
{
    Temp.Write("self.scene", SceneWith(InstanceOf("Me", "self.scene")));
    Temp.Write("a.scene", SceneWith(InstanceOf("B", "b.scene")));
    Temp.Write("b.scene", SceneWith(InstanceOf("A", "a.scene")));
    AssetManager assets(Gpu, Temp.Path());

    SECTION("In itself")
    {
        Scene scene;
        Open(assets, "self.scene", scene);

        const Entity root = scene.GetEntity(scene.GetRoots()[0]);
        CHECK(root.HasComponent<SceneInstanceComponent>());
        CHECK(root.GetComponent<RelationshipComponent>().Children.empty());
    }

    SECTION("Through another scene")
    {
        Scene scene;
        Open(assets, "a.scene", scene);

        const Entity b = scene.GetEntity(scene.GetRoots()[0]);
        const auto& children = b.GetComponent<RelationshipComponent>().Children;
        REQUIRE(children.size() == 1);
        CHECK(scene.GetEntity(children[0]).GetComponent<RelationshipComponent>().Children.empty());
    }

    SECTION("It can't be dropped in to begin with")
    {
        Temp.Write("host.scene", SceneWith(""));
        Temp.Write("uses_host.scene", SceneWith(InstanceOf("Host", "host.scene")));
        assets.Refresh();

        const SceneID host = assets.Database().Find<SceneAsset>("host.scene");
        const SceneID usesHost = assets.Database().Find<SceneAsset>("uses_host.scene");

        CHECK(SceneUses(usesHost, host, assets.Loader()));
        CHECK_FALSE(SceneUses(host, usesHost, assets.Loader()));

        Scene scene;
        CHECK_FALSE(CreateSceneInstance(host, scene, {}, assets.Components(), assets.Loader(), host));
        CHECK_FALSE(CreateSceneInstance(usesHost, scene, {}, assets.Components(), assets.Loader(), host));
        CHECK(CreateSceneInstance(host, scene, {}, assets.Components(), assets.Loader(), usesHost));
        CHECK(scene.GetRoots().size() == 1);
    }
}

TEST_CASE_METHOD(Fixture, "An instance whose source can't be used stays an entity", "[scene data]")
{
    SECTION("A broken file keeps the reference")
    {
        Temp.Write("broken.scene", "{ not json");
        Temp.Write("level.scene", SceneWith(InstanceOf("Crate", "broken.scene")));
        AssetManager assets(Gpu, Temp.Path());

        Scene scene;
        Open(assets, "level.scene", scene);

        REQUIRE(scene.GetRoots().size() == 1);
        CHECK(CaptureScene(scene, {}, assets.Components()).Roots[0].Instance == assets.Database().Find<SceneAsset>("broken.scene"));
    }

    SECTION("A missing file keeps the reference too")
    {
        Temp.Write("level.scene", SceneWith(InstanceOf("Crate", "gone.scene")));
        AssetManager assets(Gpu, Temp.Path());

        Scene scene;
        Open(assets, "level.scene", scene);

        REQUIRE(scene.GetRoots().size() == 1);
        const Entity root = scene.GetEntity(scene.GetRoots()[0]);
        CHECK(root.GetComponent<NameComponent>().Name == "Crate");
        REQUIRE(root.HasComponent<SceneInstanceComponent>());
        CHECK(assets.Database().IsMissing(root.GetComponent<SceneInstanceComponent>().Scene));

        // Written by hand as a path, so it is written back that way
        const std::string text = assets.Loader().Write<SceneAsset>(CaptureScene(scene, {}, assets.Components()));
        CHECK(text.find(R"("instance": "gone.scene")") != std::string::npos);
    }
}

TEST_CASE_METHOD(Fixture, "A scene keeps its references to missing files", "[scene data]")
{
    const fs::path meshFile = Temp.Write("thing.obj", kTriangleObj);
    const fs::path materialFile = Temp.Write("thing.mat", kMaterial);
    const fs::path crateFile = Temp.Write("crate.scene", SceneWith(""));
    const fs::path levelFile = Temp.Write("level.scene", SceneWith(
        R"({ "name": "Mesh", "meshRenderer": { "mesh": "thing.obj", "materials": [ "thing.mat" ] } }, )" + InstanceOf("Crate", "crate.scene")));

    // Saved once, for the references to have their guids
    {
        AssetManager assets(Gpu, Temp.Path());
        Scene scene;
        Open(assets, "level.scene", scene);
        REQUIRE(assets.Save(assets.Database().Find<SceneAsset>("level.scene"), CaptureScene(scene, {}, assets.Components())));
    }

    const std::string saved = ReadFile(levelFile);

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
        AssetManager assets(Gpu, Temp.Path());
        Scene scene;
        Open(assets, "level.scene", scene);

        const SceneData captured = CaptureScene(scene, {}, assets.Components());
        REQUIRE(captured.Roots.size() == 2);
        CHECK(assets.Database().GetMissing(FieldOf<AssetID>(assets.Components(), captured.Roots[0], "meshRenderer", "mesh"))->Path == "thing.obj");
        CHECK(assets.Database().GetMissing(FieldOf<std::vector<AssetID>>(assets.Components(), captured.Roots[0], "meshRenderer", "materials").at(0))->Path == "thing.mat");
        CHECK(assets.Database().GetMissing(captured.Roots[1].Instance)->Path == "crate.scene");

        REQUIRE(assets.Save(assets.Database().Find<SceneAsset>("level.scene"), captured));
        CHECK(ReadFile(levelFile) == saved);
    }

    for (const fs::path& file : moved)
        fs::rename(fs::path(file) += ".away", file);

    {
        AssetManager assets(Gpu, Temp.Path());
        Scene scene;
        Open(assets, "level.scene", scene);

        const Entity mesh = scene.GetEntity(scene.GetRoots()[0]);
        const auto& renderer = mesh.GetComponent<MeshRendererComponent>();
        CHECK(assets.Loader().Get(renderer.MeshAsset));
        CHECK(renderer.MaterialAssets.at(0) == assets.Database().FindId("thing.mat"));
        CHECK(CaptureScene(scene, {}, assets.Components()).Roots[1].Instance == assets.Database().FindId("crate.scene"));
    }
}

TEST_CASE_METHOD(Fixture, "A missing material stays in its slot", "[scene data]")
{
    Temp.Write("thing.obj", kTriangleObj);
    AssetManager assets(Gpu, Temp.Path());

    const auto data = assets.Loader().Parse<SceneAsset>(WithIds(SceneWith(R"({ "meshRenderer": { "mesh": "thing.obj", "materials": [ "gone.mat" ] } })")), "test");
    REQUIRE(data);

    Scene scene;
    InstantiateScene(*data, scene, {}, assets.Components(), assets.Loader(), {});

    const auto& renderer = scene.GetEntity(scene.GetRoots()[0]).GetComponent<MeshRendererComponent>();
    CHECK(assets.Database().IsMissing(renderer.MaterialAssets.at(0)));
    CHECK(CaptureScene(scene, {}, assets.Components()) == *data);
}

TEST_CASE_METHOD(Fixture, "Scenes are assets", "[scene data]")
{
    AssetManager assets(Gpu, Temp.Path());

    // The engine's template for new scenes is listed too
    const auto projectScenes = [&assets] { return std::ranges::count_if(assets.Database().List(AssetType::Of<SceneAsset>()), [](const AssetInfo* scene) { return !scene->ReadOnly; }); };

    const SceneID id = assets.Create<SceneAsset>("scenes/new.scene");
    REQUIRE(id);
    CHECK(assets.Database().GetInfo(id)->Type.Is<SceneAsset>());
    CHECK(projectScenes() == 1);
    CHECK(fs::exists(Temp.Path() / "scenes/new.scene.meta"));
    CHECK_FALSE(assets.Create<SceneAsset>("scenes/new.scene"));
    CHECK_FALSE(assets.Create<SceneAsset>("scenes/wrong.mat"));

    SECTION("A new one has a light")
    {
        const auto data = assets.Loader().Read(id);
        REQUIRE(data);
        REQUIRE(data->Roots.size() == 1);
        CHECK(FieldOf<int32_t>(assets.Components(), data->Roots[0], "light", "type") == static_cast<int32_t>(LightType::Directional));
        CHECK(data->Roots[0].Name == "Sun");

        const SceneID other = assets.Create<SceneAsset>("scenes/other.scene");
        REQUIRE(other);
        CHECK(assets.Loader().Read(other)->Roots[0].Id != data->Roots[0].Id);
    }

    SECTION("Saving replaces the file")
    {
        SceneData data;
        data.Settings.PostProcessing.Exposure = 3.0f;
        REQUIRE(assets.Save(id, data));

        CHECK(assets.Loader().Read(id)->Settings.PostProcessing.Exposure == 3.0f);
        CHECK_FALSE(fs::exists(Temp.Path() / "scenes/new.scene.saving"));
        CHECK(AssetManager(Gpu, Temp.Path()).Database().Find<SceneAsset>("scenes/new.scene") == id);
    }

    SECTION("Deleting removes it")
    {
        REQUIRE(assets.Delete(id));
        CHECK_FALSE(assets.Database().GetInfo(id));
        CHECK(projectScenes() == 0);
    }
}

TEST_CASE_METHOD(Fixture, "Moving a file updates the scenes referencing it", "[scene data]")
{
    Temp.Write("old.obj", kTriangleObj);
    Temp.Write("old.mat", kMaterial);
    Temp.Write("old.scene", SceneWith(""));

    const fs::path file = Temp.Write("level.scene", SceneWith(R"({
        "name": "Parent",
        "meshRenderer": { "mesh": "old.obj", "materials": [ "old.mat", null ] },
        "children": [ { "name": "Child", "instance": "old.scene" } ]
    })"));

    const std::string other = SceneWith(R"({ "name": "Unrelated", "scale": [ 1.0, 2.0, 3.0 ] })");
    const fs::path unrelated = Temp.Write("unrelated.scene", other);

    AssetManager assets(Gpu, Temp.Path());

    const MeshID mesh = assets.Database().Find<MeshAsset>("old.obj");
    const MaterialID material = assets.Database().Find<MaterialAsset>("old.mat");
    const SceneID source = assets.Database().Find<SceneAsset>("old.scene");

    REQUIRE(assets.Rename(mesh, "folder/new.obj"));
    REQUIRE(assets.Rename(material, "folder/new.mat"));
    REQUIRE(assets.Rename(source, "folder/new.scene"));

    CHECK(ReadFile(unrelated) == other);

    AssetManager reopened(Gpu, Temp.Path());
    const auto data = reopened.Loader().Read(reopened.Database().Find<SceneAsset>("level.scene"));

    REQUIRE(data);
    CHECK(FieldOf<AssetID>(assets.Components(), data->Roots[0], "meshRenderer", "mesh") == mesh);
    CHECK(FieldOf<std::vector<AssetID>>(assets.Components(), data->Roots[0], "meshRenderer", "materials")[0] == material);
    CHECK_FALSE(FieldOf<std::vector<AssetID>>(assets.Components(), data->Roots[0], "meshRenderer", "materials")[1]);
    CHECK(data->Roots[0].Children[0].Instance == source);
}

TEST_CASE_METHOD(Fixture, "A renamed folder keeps a scene's references working", "[scene data]")
{
    Temp.Write("props/crate.obj", kTriangleObj);
    Temp.Write("props/crate.scene", SceneWith(R"({ "meshRenderer": { "mesh": "props/crate.obj" } })"));
    AssetManager assets(Gpu, Temp.Path());

    const MeshID mesh = assets.Database().Find<MeshAsset>("props/crate.obj");

    fs::rename(Temp.Path() / "props", Temp.Path() / "renamed");
    CHECK(assets.Refresh().empty());

    AssetManager reopened(Gpu, Temp.Path());
    const auto data = reopened.Loader().Read(reopened.Database().Find<SceneAsset>("renamed/crate.scene"));

    REQUIRE(data);
    CHECK(FieldOf<AssetID>(assets.Components(), data->Roots[0], "meshRenderer", "mesh") == mesh);
}

TEST_CASE_METHOD(Fixture, "A component that isn't registered is kept as it was", "[scene data]")
{
    const std::string text = WithIds(SceneWith(R"({ "name": "Door", "health": { "max": 3, "armor": [ 1, 2 ] }, "light": { "type": "spot" } })"));
    AssetManager assets(Gpu, Temp.Path());

    const auto data = assets.Loader().Parse<SceneAsset>(text, "test");
    REQUIRE(data);

    const SceneComponent* health = data->Roots[0].FindComponent("health");
    REQUIRE(health);
    CHECK(health->Values.empty());
    CHECK_FALSE(health->Raw.empty());

    SECTION("Writing the file again keeps it")
    {
        const std::string written = assets.Loader().Write<SceneAsset>(*data);
        CHECK(written.find(R"("max": 3)") != std::string::npos);

        const auto again = assets.Loader().Parse<SceneAsset>(written, "test");
        REQUIRE(again);
        CHECK(*again == *data);
    }

    SECTION("Loading the scene and saving it again keeps it")
    {
        Scene scene;
        InstantiateScene(*data, scene, {}, assets.Components(), assets.Loader(), {});

        const SceneData captured = CaptureScene(scene, {}, assets.Components());
        REQUIRE(captured.Roots.size() == 1);
        REQUIRE(captured.Roots[0].FindComponent("health"));
        CHECK(*captured.Roots[0].FindComponent("health") == *health);
        CHECK(captured.Roots[0].FindComponent("light"));
    }
}

TEST_CASE_METHOD(Fixture, "A component registered at runtime is saved and loaded with its values", "[scene data]")
{
    Temp.Write("sword.obj", kTriangleObj);
    AssetManager assets(Gpu, Temp.Path());
    const MeshID sword = assets.Database().Find<MeshAsset>("sword.obj");

    const ComponentType* health = assets.Components().RegisterRuntime("health", "Health", {
        FieldInfo{ .Key = "max", .Label = "Max", .Type = FieldType::Int, .Default = int32_t{ 3 } },
        FieldInfo{ .Key = "weapon", .Label = "Weapon", .Type = FieldType::Asset, .Default = AssetID{}, .Asset = AssetType::Of<MeshAsset>() }
    });
    REQUIRE(health);

    Scene scene;
    const Entity guard = scene.CreateEntity("Guard");
    health->Add(guard);
    WriteComponent(*health, guard, { int32_t{ 10 }, AssetID(sword) });

    const std::string text = assets.Loader().Write<SceneAsset>(CaptureScene(scene, {}, assets.Components()));
    CHECK(text.find(R"("health")") != std::string::npos);

    const auto data = assets.Loader().Parse<SceneAsset>(text, "test");
    REQUIRE(data);
    CHECK(FieldOf<int32_t>(assets.Components(), data->Roots[0], "health", "max") == 10);
    CHECK(FieldOf<AssetID>(assets.Components(), data->Roots[0], "health", "weapon") == sword);

    Scene loaded;
    InstantiateScene(*data, loaded, {}, assets.Components(), assets.Loader(), {});

    const Entity loadedGuard = loaded.GetEntity(loaded.GetRoots()[0]);
    REQUIRE(health->Has(loadedGuard));
    CHECK(std::get<int32_t>(ReadComponent(*health, loadedGuard)[0]) == 10);
    CHECK(std::get<AssetID>(ReadComponent(*health, loadedGuard)[1]) == sword);

    SECTION("Where it isn't registered, the file keeps it as it was")
    {
        AssetManager other(Gpu, Temp.Path());

        const auto unregistered = other.Loader().Parse<SceneAsset>(text, "test");
        REQUIRE(unregistered);
        CHECK_FALSE(unregistered->Roots[0].FindComponent("health")->Raw.empty());
        CHECK(other.Loader().Write<SceneAsset>(*unregistered) == text);
    }
}

TEST_CASE_METHOD(Fixture, "A light's fields are read from a file as they were written before", "[scene data]")
{
    AssetManager assets(Gpu, Temp.Path());

    const auto data = assets.Loader().Parse<SceneAsset>(WithIds(SceneWith(R"({ "light": { "type": "spot", "color": [ 1.0, 0.5, 0.2 ], "intensity": 10.0, "range": 12.0,
        "innerCone": 20.0, "outerCone": 35.0, "castsShadow": true } })")), "test");
    REQUIRE(data);

    Scene scene;
    InstantiateScene(*data, scene, {}, assets.Components(), assets.Loader(), {});

    const LightComponent& light = scene.GetEntity(scene.GetRoots()[0]).GetComponent<LightComponent>();
    CHECK(light == LightComponent{ .Type = LightType::Spot, .Color = glm::vec3(1.0f, 0.5f, 0.2f), .Intensity = 10.0f, .Range = 12.0f,
                                   .InnerConeDegrees = 20.0f, .OuterConeDegrees = 35.0f, .CastsShadow = true });

    SECTION("A type it doesn't know is a point light, with a warning")
    {
        const auto unknown = assets.Loader().Parse<SceneAsset>(WithIds(SceneWith(R"({ "light": { "type": "laser" } })")), "test");
        REQUIRE(unknown);
        CHECK(FieldOf<int32_t>(assets.Components(), unknown->Roots[0], "light", "type") == static_cast<int32_t>(LightType::Point));
    }
}

TEST_CASE_METHOD(Fixture, "A transform's keys stay at the node's level", "[scene data]")
{
    AssetManager assets(Gpu, Temp.Path());

    const auto data = assets.Loader().Parse<SceneAsset>(WithIds(SceneWith(R"({ "name": "A", "position": [1, 2, 3], "scale": [2, 2, 2] })")), "test");
    REQUIRE(data);
    REQUIRE(data->Roots.size() == 1);

    CHECK(FieldOf<glm::vec3>(assets.Components(), data->Roots[0], "transform", "position") == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK(FieldOf<glm::vec3>(assets.Components(), data->Roots[0], "transform", "rotation") == glm::vec3(0.0f));
    CHECK(FieldOf<glm::vec3>(assets.Components(), data->Roots[0], "transform", "scale") == glm::vec3(2.0f));

    const std::string text = assets.Loader().Write<SceneAsset>(*data);
    CHECK(text.find("\"position\": [1.0, 2.0, 3.0]") != std::string::npos);
    CHECK(text.find("\"transform\"") == std::string::npos);

    CHECK(assets.Loader().Parse<SceneAsset>(text, "test") == *data);
}

TEST_CASE_METHOD(Fixture, "Every kind of field survives saving and loading", "[scene data]")
{
    Temp.Write("meshes/thing.obj", kTriangleObj);
    Temp.Write("materials/thing.mat", kMaterial);
    AssetManager assets(Gpu, Temp.Path());

    const ComponentType* everything = assets.Components().RegisterRuntime("everything", "Everything", {
        FieldInfo{ .Key = "flag", .Label = "Flag", .Type = FieldType::Bool, .Default = false },
        FieldInfo{ .Key = "count", .Label = "Count", .Type = FieldType::Int, .Default = int32_t{ 0 } },
        FieldInfo{ .Key = "amount", .Label = "Amount", .Type = FieldType::Float, .Default = 0.0f },
        FieldInfo{ .Key = "offset", .Label = "Offset", .Type = FieldType::Vec3, .Default = glm::vec3(0.0f) },
        FieldInfo{ .Key = "tint", .Label = "Tint", .Type = FieldType::Color, .Default = glm::vec3(1.0f) },
        FieldInfo{ .Key = "title", .Label = "Title", .Type = FieldType::String, .Default = std::string() },
        FieldInfo{ .Key = "kind", .Label = "Kind", .Type = FieldType::Enum, .Default = int32_t{ 0 }, .EnumOptions = { { "first", "First" }, { "second", "Second" } } },
        FieldInfo{ .Key = "mesh", .Label = "Mesh", .Type = FieldType::Asset, .Default = AssetID{}, .Asset = AssetType::Of<MeshAsset>() },
        FieldInfo{ .Key = "materials", .Label = "Materials", .Type = FieldType::AssetList, .Default = std::vector<AssetID>(), .Asset = AssetType::Of<MaterialAsset>() }
    });
    REQUIRE(everything);

    const ComponentRegistry& components = assets.Components();

    SceneNode node{ .Id = AssetID::Generate(), .Name = "Thing" };
    node.Components.push_back(components.Compose("transform", { { "position", glm::vec3(1.0f, 2.0f, 3.0f) } }));
    node.Components.push_back(components.Compose("everything", {
        { "flag", true },
        { "count", int32_t{ 7 } },
        { "amount", 1.25f },
        { "offset", glm::vec3(1.0f, -2.0f, 3.5f) },
        { "tint", glm::vec3(0.5f, 0.25f, 0.125f) },
        { "title", std::string("hello") },
        { "kind", int32_t{ 1 } },
        { "mesh", AssetID(assets.Database().Find<MeshAsset>("meshes/thing.obj")) },
        { "materials", std::vector<AssetID>{ assets.Database().Find<MaterialAsset>("materials/thing.mat"), AssetID{} } } }));

    SceneData data;
    data.Roots.push_back(node);

    const std::string text = assets.Loader().Write<SceneAsset>(data);
    CHECK(text.find("\"kind\": \"second\"") != std::string::npos);

    const auto parsed = assets.Loader().Parse<SceneAsset>(text, "test");
    REQUIRE(parsed);
    CHECK(*parsed == data);
}

TEST_CASE_METHOD(Fixture, "A file saved before reads and writes back the same", "[scene data]")
{
    std::ifstream stream(std::string(CRIMSON_SOURCE_DIR) + "/samples/Demo/assets/scenes/demo.scene", std::ios::binary);
    REQUIRE(stream);

    // Git may have checked it out with CRLF
    std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    std::erase(text, '\r');

    AssetManager assets(Gpu, Temp.Path());

    const auto data = assets.Loader().Parse<SceneAsset>(text, "demo.scene");
    REQUIRE(data);
    CHECK_FALSE(data->Roots.empty());
    CHECK(assets.Loader().Write<SceneAsset>(*data) == text);
}

TEST_CASE_METHOD(Fixture, "Moving a file updates a runtime component's asset field", "[scene data]")
{
    Temp.Write("meshes/thing.obj", kTriangleObj);
    AssetManager assets(Gpu, Temp.Path());

    REQUIRE(assets.Components().RegisterRuntime("holder", "Holder", {
        FieldInfo{ .Key = "mesh", .Label = "Mesh", .Type = FieldType::Asset, .Default = AssetID{}, .Asset = AssetType::Of<MeshAsset>() },
        FieldInfo{ .Key = "title", .Label = "Title", .Type = FieldType::String, .Default = std::string() }
    }));

    const std::string text = SceneWith(R"({ "name": "A", "holder": { "mesh": "old/thing.obj", "title": "old/thing.obj" } })");
    const std::unordered_map<std::string, AssetID> moved = { { "old/thing.obj", assets.Database().Find<MeshAsset>("meshes/thing.obj") } };

    const auto updated = UpdateScene(text, moved, assets);
    REQUIRE(updated);
    CHECK(updated->find("\"path\": \"meshes/thing.obj\"") != std::string::npos);

    // A string field that only looks like a reference is left alone
    CHECK(updated->find("\"title\": \"old/thing.obj\"") != std::string::npos);

    CHECK_FALSE(UpdateScene(*updated, moved, assets));
}

TEST_CASE_METHOD(Fixture, "One entity can be captured and set from its node", "[scene data]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "name": "Lid" })"));
    AssetManager assets(Gpu, Temp.Path());

    Scene scene;
    const Entity lamp = scene.CreateEntity("Lamp");
    lamp.AddComponent<LightComponent>(LightComponent{ .Intensity = 3.0f });
    scene.CreateEntity("Bulb", lamp);

    SECTION("Without its children, or with them")
    {
        CHECK(CaptureNode(lamp, scene, assets.Components(), false).Children.empty());
        CHECK(CaptureNode(lamp, scene, assets.Components(), true).Children.size() == 1);
    }

    SECTION("Setting a node puts its values back, and removes the components it doesn't have")
    {
        const SceneNode before = CaptureNode(lamp, scene, assets.Components(), false);

        lamp.GetComponent<NameComponent>().Name = "Renamed";
        lamp.GetComponent<TransformComponent>().Position = glm::vec3(5.0f);
        lamp.GetComponent<LightComponent>().Intensity = 9.0f;
        lamp.AddComponent<MeshRendererComponent>();

        ApplyNode(lamp, before, assets.Components());

        CHECK(lamp.GetComponent<NameComponent>().Name == "Lamp");
        CHECK(lamp.GetComponent<TransformComponent>().Position == glm::vec3(0.0f));
        CHECK(lamp.GetComponent<LightComponent>().Intensity == 3.0f);
        CHECK_FALSE(lamp.HasComponent<MeshRendererComponent>());
        CHECK(lamp.GetComponent<RelationshipComponent>().Children.size() == 1);
        CHECK(CaptureNode(lamp, scene, assets.Components(), false) == before);
    }

    SECTION("An instance root only takes its name and transform, and keeps what was expanded")
    {
        const Entity crate = CreateSceneInstance(assets.Database().Find<SceneAsset>("crate.scene"), scene, {}, assets.Components(), assets.Loader(), {});
        const SceneNode before = CaptureNode(crate, scene, assets.Components(), false);

        crate.GetComponent<NameComponent>().Name = "Renamed";
        crate.GetComponent<TransformComponent>().Position = glm::vec3(5.0f);

        ApplyNode(crate, before, assets.Components());

        CHECK(CaptureNode(crate, scene, assets.Components(), false) == before);
        CHECK(crate.HasComponent<SceneInstanceComponent>());
        CHECK(crate.GetComponent<RelationshipComponent>().Children.size() == 1);
    }

    SECTION("An entity is found by its id, but not inside an instance, whose ids are its scene's")
    {
        CHECK(FindEntity(scene, lamp.GetComponent<NameComponent>().Id) == lamp);
        CHECK_FALSE(FindEntity(scene, AssetID::Generate()));

        const Entity crate = CreateSceneInstance(assets.Database().Find<SceneAsset>("crate.scene"), scene, {}, assets.Components(), assets.Loader(), {});
        const Entity lid = scene.GetEntity(crate.GetComponent<RelationshipComponent>().Children.at(0));
        CHECK_FALSE(FindEntity(scene, lid.GetComponent<NameComponent>().Id));
    }
}

TEST_CASE_METHOD(Fixture, "An orthographic camera survives being saved and loaded", "[scene data]")
{
    AssetManager assets(Gpu, Temp.Path());

    const CameraComponent camera{ .Projection = CameraProjection::Orthographic, .OrthographicSize = 7.5f, .NearClip = 0.5f, .FarClip = 90.0f };

    Scene scene;
    scene.CreateEntity("Camera").AddComponent<CameraComponent>(camera);

    const std::string text = assets.Loader().Write<SceneAsset>(CaptureScene(scene, {}, assets.Components()));
    CHECK(text.find("\"projection\": \"orthographic\"") != std::string::npos);

    const auto parsed = assets.Loader().Parse<SceneAsset>(text, "test");
    REQUIRE(parsed);

    Scene loaded;
    InstantiateScene(*parsed, loaded, {}, assets.Components(), assets.Loader(), {});

    REQUIRE(loaded.GetRoots().size() == 1);
    CHECK(loaded.GetEntity(loaded.GetRoots()[0]).GetComponent<CameraComponent>() == camera);
}

TEST_CASE_METHOD(Fixture, "A scene file without a main camera loads it as unset", "[scene data]")
{
    AssetManager assets(Gpu, Temp.Path());

    const auto data = assets.Loader().Parse<SceneAsset>(R"({ "version": 1, "environment": { "exposure": 2.0 }, "entities": [ { "id": "00000000-0000-4000-8000-0000000000a1", "name": "A" } ] })", "test");

    REQUIRE(data);
    CHECK(data->Settings.MainCamera == AssetID{});
    CHECK(data->Settings.PostProcessing.Exposure == 2.0f);
    CHECK(assets.Loader().Write<SceneAsset>(*data).find("mainCamera") == std::string::npos);
}

TEST_CASE_METHOD(Fixture, "A main camera that isn't there keeps its reference", "[scene data]")
{
    AssetManager assets(Gpu, Temp.Path());

    SceneData data;
    data.Settings.MainCamera = AssetID::Generate();

    const std::string text = assets.Loader().Write<SceneAsset>(data);
    CHECK(text.find("\"mainCamera\"") != std::string::npos);

    const auto parsed = assets.Loader().Parse<SceneAsset>(text, "test");
    REQUIRE(parsed);
    CHECK(parsed->Settings.MainCamera == data.Settings.MainCamera);
    CHECK(assets.Loader().Write<SceneAsset>(*parsed) == text);
}

TEST_CASE_METHOD(Fixture, "References found by path get their guids", "[scene data]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000a1", "name": "Crate" })"));
    Temp.Write("materials/thing.mat", kMaterial);
    Temp.Write("materials/other.mat", kMaterial);
    Temp.Write("meshes/thing.obj", kTriangleObj);
    AssetManager assets(Gpu, Temp.Path());

    const AssetID crate = assets.Database().FindId("crate.scene");
    const AssetID material = assets.Database().FindId("materials/thing.mat");
    REQUIRE(crate);
    REQUIRE(material);

    const auto refTo = [](AssetID id, std::string_view path)
    {
        return nlohmann::ordered_json{ { "guid", id.ToString() }, { "path", path } };
    };

    const auto guidOf = [](const nlohmann::ordered_json& text, const char* key)
    {
        return text.at("entities")[0].at(key);
    };

    // Only the guids are of interest here, so the entities get their ids first
    const auto fillGuids = [&](std::string text)
    {
        return FillScene(WithIds(std::move(text)), assets, "test");
    };

    SECTION("A path alone gets its guid, in an instance and in an asset field")
    {
        const std::string text = SceneWith(InstanceOf("Crate", "crate.scene") + R"(, { "meshRenderer": { "materials": [ "materials/thing.mat" ] } })");

        const auto filled = fillGuids(text);
        REQUIRE(filled);

        const nlohmann::ordered_json j = nlohmann::ordered_json::parse(*filled);
        CHECK(guidOf(j, "instance") == refTo(crate, "crate.scene"));
        CHECK(j.at("entities")[1].at("meshRenderer").at("materials")[0] == refTo(material, "materials/thing.mat"));
        CHECK_FALSE(fillGuids(*filled));
    }

    SECTION("An unreadable guid warns once, and is repaired")
    {
        const LogCounter warnings(LogLevel::Warn, "unreadable guid");
        const auto filled = fillGuids(SceneWith(R"({ "instance": { "guid": "not a guid", "path": "crate.scene" } })"));

        REQUIRE(filled);
        CHECK(guidOf(nlohmann::ordered_json::parse(*filled), "instance") == refTo(crate, "crate.scene"));
        CHECK(warnings.Count() == 1);
    }

    SECTION("A stale guid warns once, and is repaired to the real one")
    {
        const LogCounter warnings(LogLevel::Warn, "stale guid");
        const std::string text = SceneWith(R"({ "instance": { "guid": ")" + AssetID::Generate().ToString() + R"(", "path": "crate.scene" } })");
        const auto filled = fillGuids(text);

        REQUIRE(filled);
        CHECK(guidOf(nlohmann::ordered_json::parse(*filled), "instance") == refTo(crate, "crate.scene"));
        CHECK(warnings.Count() == 1);
    }

    SECTION("A good guid wins over a path that names another asset")
    {
        const std::string text = SceneWith(R"({ "instance": { "guid": ")" + crate.ToString() + R"(", "path": "materials/other.mat" } })");
        CHECK_FALSE(fillGuids(text));
    }

    SECTION("What finds nothing, or the wrong type, is left as it is")
    {
        const LogCounter warnings(LogLevel::Warn, "");

        CHECK_FALSE(fillGuids(SceneWith(InstanceOf("A", "no/such.scene"))));
        CHECK_FALSE(fillGuids(SceneWith(R"({ "instance": { "guid": ")" + AssetID::Generate().ToString() + R"(", "path": "gone.scene" } })")));
        CHECK_FALSE(fillGuids(SceneWith(InstanceOf("A", "materials/thing.mat"))));
        CHECK(warnings.Count() == 0);
    }

    SECTION("Text that isn't a scene gives nothing")
    {
        CHECK_FALSE(fillGuids("{ not json"));
    }
}

TEST_CASE_METHOD(Fixture, "A scene whose asset list isn't a list doesn't read", "[scene data]")
{
    AssetManager assets(Gpu, Temp.Path());

    const LogCounter errors(LogLevel::Error, "isn't a list");
    CHECK_FALSE(assets.Loader().Parse<SceneAsset>(WithIds(SceneWith(R"({ "meshRenderer": { "materials": "thing.mat" } })")), "test"));
    CHECK(errors.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "Parse reads every reference the walk fills", "[scene data]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000a1", "name": "Crate" })"));
    Temp.Write("materials/thing.mat", kMaterial);
    Temp.Write("meshes/thing.obj", kTriangleObj);
    AssetManager assets(Gpu, Temp.Path());

    const std::string text = WithIds(SceneWith(R"({ "meshRenderer": { "mesh": "meshes/thing.obj", "materials": [ "materials/thing.mat" ] }, "children": [ )" + InstanceOf("Crate", "crate.scene") + " ] }"));

    const auto filled = FillScene(text, assets, "test");
    REQUIRE(filled);

    const nlohmann::ordered_json j = nlohmann::ordered_json::parse(*filled);
    const nlohmann::ordered_json& entity = j.at("entities")[0];
    CHECK(entity.at("meshRenderer").at("mesh").contains("guid"));
    CHECK(entity.at("meshRenderer").at("materials")[0].contains("guid"));
    CHECK(entity.at("children")[0].at("instance").contains("guid"));

    for (const std::string& source : { text, *filled })
    {
        const auto data = assets.Loader().Parse<SceneAsset>(source, "test");
        REQUIRE(data);
        REQUIRE(data->Roots.size() == 1);

        CHECK(FieldOf<AssetID>(assets.Components(), data->Roots[0], "meshRenderer", "mesh") == assets.Database().FindId("meshes/thing.obj"));
        CHECK(FieldOf<std::vector<AssetID>>(assets.Components(), data->Roots[0], "meshRenderer", "materials") == std::vector{ assets.Database().FindId("materials/thing.mat") });

        REQUIRE(data->Roots[0].Children.size() == 1);
        CHECK(data->Roots[0].Children[0].Instance == assets.Database().Find<SceneAsset>("crate.scene"));
    }
}
