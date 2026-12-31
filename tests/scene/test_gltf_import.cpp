#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/import_cache.hpp>
#include <crimson/assets/meta_file.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson/reflection/type_registry.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>

#include "support/asset_loading.hpp"
#include "support/gltf_files.hpp"
#include "support/log_counter.hpp"
#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using namespace crimson::tests::gltf;
using crimson::tests::LoadAll;
using crimson::tests::LogCounter;
using crimson::tests::SaveImportSettings;
using crimson::tests::SaveScene;
using crimson::tests::TempFolder;
using crimson::tests::UnderRoot;

namespace fs = std::filesystem;

namespace
{
    std::string ReadFile(const fs::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }

    // Makes a file newer than the instant it was written in, for a change to it to be told from the file it replaced
    void Touch(const fs::path& file)
    {
        fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(2));
    }

    // A model of a root with a child that has the triangle, at places that show in the scene
    Model RootAndChild()
    {
        Model model = Triangle();
        const int root = AddNode(model, { { "name", "Root" }, { "translation", { 1, 2, 3 } } });
        AddNode(model, { { "name", "Child" }, { "mesh", 0 }, { "translation", { 0, 5, 0 } } }, root);
        return model;
    }

    const NameComponent& NameOf(const SceneAsset& scene, entt::entity entity) { return scene.Entities.Get<NameComponent>(entity); }

    bool Exists(entt::entity entity) { return entity != entt::null; }

    entt::entity Named(const SceneAsset& scene, std::string_view name)
    {
        for (const auto [entity, component] : scene.Entities.View<NameComponent>().each())
        {
            if (component.Name == name)
                return entity;
        }

        return entt::null;
    }

    template <typename T>
    const T& Of(const SceneAsset& scene, std::string_view name)
    {
        const entt::entity entity = Named(scene, name);
        REQUIRE(Exists(entity));
        return scene.Entities.Get<T>(entity);
    }

    // The id of every entity, by name
    std::map<std::string, EntityID> IdsOf(const SceneAsset& scene)
    {
        std::map<std::string, EntityID> ids;

        for (const auto [entity, component, identity] : scene.Entities.View<NameComponent, IdComponent>().each())
            ids[component.Name] = identity.Id;

        return ids;
    }

    // Without the root, which the import makes
    size_t EntitiesIn(const SceneAsset& scene) { return std::ranges::distance(scene.Entities.View<IdComponent>()) - 1; }

    // What a model's import made, for a test that doesn't care how it is found
    struct Project
    {
        ProjectRuntime Runtime;
        AssetManager& Assets = Runtime.Assets();
        SceneID Source;

        explicit Project(const fs::path& root, std::string_view path = "model.glb") : Runtime(GetEngineResources(), RegisterEngineTypes, root), Source(Assets.Database().Find<SceneAsset>(path)) {}

        [[nodiscard]] const SceneAsset& Imported() const
        {
            REQUIRE(Source);
            REQUIRE(Assets.Load(Source));

            const SceneAsset* scene = Assets.Find(Source);
            REQUIRE(scene);
            return *scene;
        }

        template <typename A>
        [[nodiscard]] TypedAssetID<A> Output(std::string_view name) const { return Assets.Database().As<A>(Assets.Database().Output(Source, name)); }
    };

    std::vector<std::string> SubPaths(const Project& project)
    {
        std::vector<std::string> paths;
        for (const AssetInfo* info : project.Assets.Database().SubAssetsOf(project.Source))
            paths.push_back(info->Path);

        return paths;
    }

    // A material that the Crimson exporter wrote: its textures are named in the extras, and the standard slots have some too
    nlohmann::json ExporterMaterial(std::string_view name, nlohmann::json crimson)
    {
        return { { "name", name }, { "extras", { { "crimson", std::move(crimson) } } } };
    }

    // The logs a malformed file has to make: its own, and the manager's
    struct Refused
    {
        LogCounter Importer;
        LogCounter Manager;

        explicit Refused(std::string_view file) : Importer(LogLevel::Error, "[GltfImporter] '" + std::string(file) + "'"), Manager(LogLevel::Error, "[Assets] Failed to load " + std::string(file)) {}
    };
}

TEST_CASE("A .glb imports as a scene of its nodes, with a sub-asset for each mesh, material and image", "[gltf]")
{
    TempFolder temp;

    Model model = RootAndChild();
    const int texture = AddTexture(model, MakeBmp(), "Albedo");
    model.Json["materials"] = nlohmann::json::array({ { { "name", "Paint" }, { "pbrMetallicRoughness", { { "baseColorTexture", { { "index", texture } } } } } } });
    UseMaterials(model, { 0 });
    temp.Write("model.glb", Glb(model));

    Project project(temp.Path());
    const SceneAsset& scene = project.Imported();

    CHECK(project.Assets.Database().GetInfo(project.Source)->Importer == &TypeOf<GltfImporter>());

    SECTION("The nodes are entities with their local transforms")
    {
        REQUIRE(EntitiesIn(scene) == 2);
        REQUIRE(UnderRoot(scene.Entities).size() == 1);
        CHECK(NameOf(scene, UnderRoot(scene.Entities)[0]).Name == "Root");

        const entt::entity child = Named(scene, "Child");
        REQUIRE(Exists(child));
        CHECK(scene.Entities.Get<RelationshipComponent>(child).Parent == UnderRoot(scene.Entities)[0]);

        CHECK(Of<TransformComponent>(scene, "Root").Position == glm::vec3(1.0f, 2.0f, 3.0f));
        CHECK(Of<TransformComponent>(scene, "Child").Position == glm::vec3(0.0f, 5.0f, 0.0f));
        CHECK_FALSE(scene.Entities.Has<MeshRendererComponent>(UnderRoot(scene.Entities)[0]));
    }

    SECTION("The sub-assets are the meshes, then the materials, then the textures")
    {
        CHECK(SubPaths(project) == std::vector<std::string>{ "model.glb#tri", "model.glb#Paint", "model.glb#Albedo" });

        const MeshID mesh = project.Output<Mesh>("tri");
        const MaterialID paint = project.Output<Material>("Paint");
        const TextureID albedo = project.Output<Texture>("Albedo");
        REQUIRE(mesh);
        REQUIRE(paint);
        REQUIRE(albedo);

        // What the node uses is what the import made
        const MeshRendererComponent& renderer = Of<MeshRendererComponent>(scene, "Child");
        CHECK(renderer.MeshAsset == mesh);
        CHECK(renderer.MaterialAssets == std::vector{ paint });

        // And it is loaded with the scene
        CHECK(project.Assets.Find(mesh));
        CHECK(project.Assets.Find(paint));
        CHECK(project.Assets.Find(albedo));
        CHECK(project.Assets.Get(paint).Textures.at("ColorMap") == AssetID(albedo));
    }

    SECTION("The mesh is as the file has it, with the tangents of its UVs")
    {
        const Mesh& mesh = project.Assets.Get(project.Output<Mesh>("tri"));
        CHECK(mesh.Vertices.size() == 3);
        CHECK(mesh.Indices.size() == 3);
        CHECK(mesh.MaterialSlots == std::vector<std::string>{ "Paint" });
        CHECK(mesh.Bounds.Max == glm::vec3(1.0f, 1.0f, 0.0f));
        CHECK(mesh.Vertices[1].UV == glm::vec2(1.0f, 0.0f));
        CHECK(mesh.Vertices[0].Tangent.w != 0.0f);
    }
}

TEST_CASE("A mesh that two nodes use is one mesh, in its own space", "[gltf]")
{
    TempFolder temp;

    Model model = Triangle();
    AddNode(model, { { "name", "Left" }, { "mesh", 0 }, { "translation", { -10, 0, 0 } } });
    AddNode(model, { { "name", "Right" }, { "mesh", 0 }, { "translation", { 10, 0, 0 } } });
    temp.Write("model.glb", Glb(model));

    Project project(temp.Path());
    const SceneAsset& scene = project.Imported();

    REQUIRE(project.Assets.Database().SubAssetsOf(project.Source).size() == 1);

    const MeshID mesh = project.Output<Mesh>("tri");
    CHECK(Of<MeshRendererComponent>(scene, "Left").MeshAsset == mesh);
    CHECK(Of<MeshRendererComponent>(scene, "Right").MeshAsset == mesh);

    // The nodes move it, and it is not moved already
    CHECK(project.Assets.Get(mesh).Bounds.Min == glm::vec3(0.0f));
    CHECK(project.Assets.Get(mesh).Bounds.Max == glm::vec3(1.0f, 1.0f, 0.0f));
}

TEST_CASE("A mesh's material slots are the materials its primitives use, in the order they use them", "[gltf]")
{
    TempFolder temp;

    Model model = RootAndChild();
    model.Json["materials"] = nlohmann::json::array({ { { "name", "A" } }, { { "name", "B" } } });
    UseMaterials(model, { 1, 0, -1 });
    temp.Write("model.glb", Glb(model));

    Project project(temp.Path());
    const SceneAsset& scene = project.Imported();

    const Mesh& mesh = project.Assets.Get(project.Output<Mesh>("tri"));
    CHECK(mesh.MaterialSlots == std::vector<std::string>{ "B", "A", "default" });
    REQUIRE(mesh.SubMeshes.size() == 3);
    CHECK(mesh.SubMeshes[2].MaterialSlot == 2);

    // One entry for each slot, and the one that has no material is empty, to draw the default one
    const MeshRendererComponent& renderer = Of<MeshRendererComponent>(scene, "Child");
    CHECK(renderer.MaterialAssets == std::vector{ project.Output<Material>("B"), project.Output<Material>("A"), MaterialID{} });
}

TEST_CASE("The entities of an imported scene keep their ids through every import", "[gltf]")
{
    TempFolder temp;
    std::map<std::string, EntityID> before;

    const auto makeModel = [](glm::vec3 doorPosition)
    {
        Model model = Triangle();
        const int car = AddNode(model, { { "name", "Car" } });
        AddNode(model, { { "name", "Door" }, { "translation", { doorPosition.x, doorPosition.y, doorPosition.z } } }, car);
        AddNode(model, { { "name", "Wheel" }, { "mesh", 0 } }, car);
        return model;
    };

    temp.Write("model.glb", Glb(makeModel({ 0, 0, 0 })));
    {
        Project project(temp.Path());
        before = IdsOf(project.Imported());
        REQUIRE(before.size() == 3);
    }

    SECTION("In another run")
    {
        Project project(temp.Path());
        CHECK(IdsOf(project.Imported()) == before);
    }

    SECTION("After a change to a node that has nothing to do with them")
    {
        temp.Write("model.glb", Glb(makeModel({ 5, 5, 5 })));

        Project project(temp.Path());
        CHECK(IdsOf(project.Imported()) == before);
    }

    SECTION("After the file lists its nodes in another order")
    {
        Model model = makeModel({ 0, 0, 0 });

        // Wheel, Door, Car: the children are where the parent says they are, and the indices are what moved
        nlohmann::json& nodes = model.Json["nodes"];
        const nlohmann::json car = nodes[0], door = nodes[1], wheel = nodes[2];
        nodes = nlohmann::json::array({ wheel, door, car });
        nodes[2]["children"] = nlohmann::json::array({ 1, 0 });
        model.Json["scenes"][0]["nodes"] = nlohmann::json::array({ 2 });

        temp.Write("model.glb", Glb(model));

        Project project(temp.Path());
        const SceneAsset& scene = project.Imported();
        CHECK(IdsOf(scene) == before);
    }

}

TEST_CASE("Nodes with the same name, or names that run together, have ids of their own", "[gltf]")
{
    TempFolder temp;

    Model model = Triangle();
    AddNode(model, { { "name", "Door" } });
    AddNode(model, { { "name", "Door" } });
    AddNode(model, { { "name", "Door" } });

    // "A/B" at the top, and "B" in "A", which have the same path as text
    AddNode(model, { { "name", "A/B" } });
    const int a = AddNode(model, { { "name", "A" } });
    AddNode(model, { { "name", "B" } }, a);

    // And one named like the second of them
    AddNode(model, { { "name", "Door[2]" } });
    temp.Write("model.glb", Glb(model));

    Project project(temp.Path());
    const SceneAsset& scene = project.Imported();

    std::vector<EntityID> ids;
    for (const auto [entity, identity] : scene.Entities.View<IdComponent>().each())
        ids.push_back(identity.Id);

    REQUIRE(ids.size() == 8); // with the root
    for (size_t first = 0; first < ids.size(); ++first)
    {
        CHECK(ids[first]);

        for (size_t second = first + 1; second < ids.size(); ++second)
            CHECK(ids[first] != ids[second]);
    }

    SECTION("Same-named siblings keep theirs in the order of the file")
    {
        std::vector<EntityID> doors;
        for (const auto [entity, component, identity] : scene.Entities.View<NameComponent, IdComponent>().each())
        {
            if (component.Name == "Door")
                doors.push_back(identity.Id);
        }

        // Another import has the same ones in the same places
        Project again(temp.Path());
        std::vector<EntityID> doorsAgain;
        for (const auto [entity, component, identity] : again.Imported().Entities.View<NameComponent, IdComponent>().each())
        {
            if (component.Name == "Door")
                doorsAgain.push_back(identity.Id);
        }

        CHECK(doors == doorsAgain);
    }
}

TEST_CASE("A mirrored node keeps its mirror in its scale, and its mesh is as it was", "[gltf]")
{
    TempFolder temp;

    Model model = Triangle();
    AddNode(model, { { "name", "Mirror" }, { "mesh", 0 }, { "scale", { -1, 1, 1 } } });
    temp.Write("model.glb", Glb(model));

    Project project(temp.Path());
    const SceneAsset& scene = project.Imported();

    CHECK(Of<TransformComponent>(scene, "Mirror").Scale.x == Catch::Approx(-1.0f));
    CHECK(Of<TransformComponent>(scene, "Mirror").Scale.y == Catch::Approx(1.0f));
    CHECK(project.Assets.Get(project.Output<Mesh>("tri")).Bounds.Max == glm::vec3(1.0f, 1.0f, 0.0f));
}

TEST_CASE("A model put in a scene is an instance, which saves as a reference and expands again", "[gltf]")
{
    TempFolder temp;
    temp.Write("level.scene", R"({ "version": 1, "entities": [ { "name": "Here", "position": [5, 0, 0], "instance": "model.glb" } ] })");

    // The model has a material, to have something that is loaded with it
    Model model = RootAndChild();
    model.Json["materials"] = nlohmann::json::array({ { { "name", "Paint" } } });
    UseMaterials(model, { 0 });
    temp.Write("model.glb", Glb(model));

    std::map<std::string, EntityID> imported;
    {
        Project project(temp.Path());
        imported = IdsOf(project.Imported());
    }

    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = runtime.Assets();

    const SceneID level = assets.Load<SceneAsset>("level.scene");
    REQUIRE(level);

    Scene scene;
    scene.Open(assets.Get(level), assets, level);

    REQUIRE(UnderRoot(scene).size() == 1);
    const Entity here = scene.GetEntity(UnderRoot(scene)[0]);
    CHECK(here.Get<SceneInstanceComponent>().Scene == assets.Database().Find<SceneAsset>("model.glb"));

    SECTION("Its entities are the model's, each with an id from the model's, and can't be changed")
    {
        REQUIRE(here.Get<RelationshipComponent>().Children.size() == 1);
        const Entity root = scene.GetEntity(here.Get<RelationshipComponent>().Children[0]);
        CHECK(root.Get<NameComponent>().Name == "Root");
        const EntityID modelRoot{ AssetID::FromName(assets.Database().Find<SceneAsset>("model.glb"), "root") };
        CHECK(root.Get<IdComponent>().Id == InstancedEntityId(here.Get<IdComponent>().Id, modelRoot, imported.at("Root")));
        CHECK(root.Has<InstancedComponent>());

        const Entity child = scene.GetEntity(root.Get<RelationshipComponent>().Children.at(0));
        CHECK(child.Get<IdComponent>().Id == InstancedEntityId(here.Get<IdComponent>().Id, modelRoot, imported.at("Child")));
        CHECK(child.Has<InstancedComponent>());
        REQUIRE(child.Has<MeshRendererComponent>());

        // The materials are loaded, for it to be drawn
        const MaterialID paint = child.Get<MeshRendererComponent>().MaterialAssets.at(0);
        REQUIRE(paint);
        CHECK(assets.Find(paint));
    }

    SECTION("It is saved as the reference, without the entities")
    {
        REQUIRE(SaveScene(assets, level, scene));

        const nlohmann::json saved = nlohmann::json::parse(ReadFile(temp.Path() / "level.scene"));
        REQUIRE(saved["root"]["children"].size() == 1);
        CHECK(saved["root"]["children"][0]["instance"]["path"] == "model.glb");
        CHECK_FALSE(saved["root"]["children"][0].contains("children"));
    }
}

TEST_CASE("What a row hands out for an output of a model is what the scene uses and loads, and none is nothing", "[gltf]")
{
    TempFolder temp;

    Model model = RootAndChild();
    const int texture = AddTexture(model, MakeBmp(), "Albedo");
    model.Json["materials"] = nlohmann::json::array({ { { "name", "Paint" }, { "pbrMetallicRoughness", { { "baseColorTexture", { { "index", texture } } } } } } });
    UseMaterials(model, { 0 });
    temp.Write("model.glb", Glb(model));

    temp.Write("own.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");
    temp.Write("own.bmp", MakeBmp(1, 2, 3));
    temp.Write("own.obj", "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n");

    Project project(temp.Path());
    (void)project.Imported();
    REQUIRE(SubPaths(project).size() == 3);

    // Only what is loaded is there, so the replacements are loaded by the model that uses them
    const MaterialID own = project.Assets.Database().Find<Material>("own.mat");
    const TextureID ownTexture = project.Assets.Database().Find<Texture>("own.bmp");
    const MeshID ownMesh = project.Assets.Database().Find<Mesh>("own.obj");
    REQUIRE(own);
    REQUIRE(ownTexture);
    REQUIRE(ownMesh);
    CHECK_FALSE(project.Assets.Find(own));

    SECTION("A material")
    {
        GltfImporter settings;
        settings.Materials["Paint"] = own;
        REQUIRE(SaveImportSettings(project.Assets, project.Source, settings));

        REQUIRE(project.Assets.Load(project.Source));
        const SceneAsset& renamed = *project.Assets.Find(project.Source);

        CHECK(Of<MeshRendererComponent>(renamed, "Child").MaterialAssets == std::vector{ own });
        CHECK(project.Assets.Find(own));

        // The material the model made stays, listed and loaded
        CHECK(project.Assets.Database().SubAssetsOf(project.Source).size() == 3);
        CHECK(project.Assets.Find(project.Assets.Database().PlannedOutput<Material>(project.Source, "Paint")));
    }

    SECTION("A material that is none leaves the slot empty")
    {
        GltfImporter settings;
        settings.Materials["Paint"] = {};
        REQUIRE(SaveImportSettings(project.Assets, project.Source, settings));

        REQUIRE(project.Assets.Load(project.Source));
        const SceneAsset& renamed = *project.Assets.Find(project.Source);

        CHECK(Of<MeshRendererComponent>(renamed, "Child").MaterialAssets == std::vector{ MaterialID{} });
        CHECK_FALSE(project.Output<Material>("Paint"));
        CHECK(project.Assets.Database().SubAssetsOf(project.Source).size() == 3);
        CHECK(project.Assets.Find(project.Assets.Database().PlannedOutput<Material>(project.Source, "Paint")));
    }

    SECTION("A texture")
    {
        GltfImporter settings;
        settings.Textures["Albedo"] = ownTexture;
        REQUIRE(SaveImportSettings(project.Assets, project.Source, settings));

        REQUIRE(project.Assets.Load(project.Source));
        CHECK(project.Assets.Get(project.Output<Material>("Paint")).Textures.at("ColorMap") == AssetID(ownTexture));
        CHECK(project.Assets.Find(ownTexture));
    }

    SECTION("A texture that is none leaves its slot out")
    {
        GltfImporter settings;
        settings.Textures["Albedo"] = {};
        REQUIRE(SaveImportSettings(project.Assets, project.Source, settings));

        REQUIRE(project.Assets.Load(project.Source));
        CHECK_FALSE(project.Assets.Get(project.Output<Material>("Paint")).Textures.contains("ColorMap"));
        CHECK(project.Assets.Database().SubAssetsOf(project.Source).size() == 3);
        CHECK(project.Assets.Find(project.Assets.Database().PlannedOutput<Texture>(project.Source, "Albedo")));
    }

    SECTION("A mesh")
    {
        GltfImporter settings;
        settings.Meshes["tri"] = ownMesh;
        REQUIRE(SaveImportSettings(project.Assets, project.Source, settings));

        REQUIRE(project.Assets.Load(project.Source));
        const SceneAsset& renamed = *project.Assets.Find(project.Source);

        CHECK(Of<MeshRendererComponent>(renamed, "Child").MeshAsset == ownMesh);
        CHECK(project.Assets.Find(ownMesh));
    }

    SECTION("A mesh that is none gives a renderer with no mesh")
    {
        GltfImporter settings;
        settings.Meshes["tri"] = {};
        REQUIRE(SaveImportSettings(project.Assets, project.Source, settings));

        REQUIRE(project.Assets.Load(project.Source));
        const SceneAsset& renamed = *project.Assets.Find(project.Source);

        CHECK_FALSE(Of<MeshRendererComponent>(renamed, "Child").MeshAsset);
        CHECK(project.Assets.Database().SubAssetsOf(project.Source).size() == 3);
        CHECK(project.Assets.Find(project.Assets.Database().PlannedOutput<Mesh>(project.Source, "tri")));
    }
}

TEST_CASE("A material's shader follows the extras the exporter wrote", "[gltf]")
{
    TempFolder temp;

    Model model = RootAndChild();
    const int base = AddTexture(model, MakeBmp(10, 20, 30), "Base");
    const int mask = AddTexture(model, MakeBmp(40, 50, 60), "MaskImage");
    const int normal = AddTexture(model, MakeBmp(70, 80, 90), "Normal");
    const int emission = AddTexture(model, MakeBmp(1, 2, 3), "Emission");
    const int height = AddTexture(model, MakeBmp(4, 5, 6), "HeightImage");

    model.Json["materials"] = nlohmann::json::array({
        { { "name", "Plain" }, { "pbrMetallicRoughness", { { "baseColorFactor", { 0.5, 0.25, 1, 1 } }, { "roughnessFactor", 0.7 }, { "baseColorTexture", { { "index", base } } } } },
          { "emissiveFactor", { 0.1, 0.2, 0.3 } }, { "alphaMode", "MASK" }, { "alphaCutoff", 0.3 }, { "doubleSided", true } },
        ExporterMaterial("Mask", { { "base", base }, { "mask", mask }, { "normal", normal }, { "emission", emission } }),
        ExporterMaterial("Height", { { "base", base }, { "mask", mask }, { "normal", normal }, { "height", height } }),
        { { "name", "Glass" }, { "alphaMode", "BLEND" } },
    });

    // The exporter writes the same textures in the standard slots, and a factor that the mask shaders have no use for
    model.Json["materials"][1]["pbrMetallicRoughness"] = { { "baseColorFactor", { 0.5, 0.5, 0.5, 1 } }, { "roughnessFactor", 0.2 } };
    model.Json["materials"][1]["emissiveFactor"] = { 1, 1, 1 };
    UseMaterials(model, { 0, 1, 2, 3 });
    temp.Write("model.glb", Glb(model));

    Project project(temp.Path());
    (void)project.Imported();

    const auto shader = [&](std::string_view path) { return project.Assets.Database().FindId(path); };

    SECTION("Without extras it is the default shader, with the factors of glTF")
    {
        const Material& plain = project.Assets.Get(project.Output<Material>("Plain"));
        CHECK(plain.Shader == shader("engine/shaders/S_Lit.hlsl"));
        CHECK(plain.Textures.size() == 1);
        CHECK(plain.Textures.at("ColorMap") == AssetID(project.Output<Texture>("Base")));
        CHECK(plain.Vectors.at("Color") == glm::vec4(0.5f, 0.25f, 1.0f, 1.0f));
        CHECK(plain.Floats.at("Roughness") == 0.7f);
        CHECK(plain.Vectors.at("EmissiveColor") == glm::vec4(0.1f, 0.2f, 0.3f, 0.0f));

        // glTF has a material metallic when it doesn't say, and the shader starts at not
        CHECK(plain.Floats.at("Metallic") == 1.0f);

        CHECK(plain.RenderMode == MaterialRenderMode::Cutout);
        CHECK(plain.Floats.at("AlphaCutoff") == 0.3f);
        CHECK(plain.Cull == CullMode::None);
    }

    SECTION("With them, and no height map, it is the mask shader, with the textures where the exporter says")
    {
        const Material& masked = project.Assets.Get(project.Output<Material>("Mask"));
        CHECK(masked.Shader == shader("engine/shaders/S_LitMask.hlsl"));
        CHECK(masked.Textures.size() == 4);
        CHECK(masked.Textures.at("ColorMap") == AssetID(project.Output<Texture>("Base")));
        CHECK(masked.Textures.at("MaskMap") == AssetID(project.Output<Texture>("MaskImage")));
        CHECK(masked.Textures.at("NormalMap") == AssetID(project.Output<Texture>("Normal")));
        CHECK(masked.Textures.at("EmissiveMap") == AssetID(project.Output<Texture>("Emission")));

        // The mask map isn't scaled by what the standard slots say, and what is emitted is
        CHECK_FALSE(masked.Vectors.contains("Color"));
        CHECK_FALSE(masked.Floats.contains("Metallic"));
        CHECK_FALSE(masked.Floats.contains("Roughness"));
        CHECK(masked.Vectors.at("EmissiveColor") == glm::vec4(1.0f, 1.0f, 1.0f, 0.0f));
        CHECK(masked.RenderMode == MaterialRenderMode::Opaque);
        CHECK(masked.Cull == CullMode::Back);
    }

    SECTION("With a height map it is the parallax one")
    {
        const Material& parallax = project.Assets.Get(project.Output<Material>("Height"));
        CHECK(parallax.Shader == shader("engine/shaders/S_LitMaskParallax.hlsl"));
        CHECK(parallax.Textures.at("HeightMap") == AssetID(project.Output<Texture>("HeightImage")));
        CHECK_FALSE(parallax.Textures.contains("EmissiveMap"));
        CHECK_FALSE(parallax.Vectors.contains("EmissiveColor"));
    }

    SECTION("Blended is see-through")
    {
        CHECK(project.Assets.Get(project.Output<Material>("Glass")).RenderMode == MaterialRenderMode::Transparent);
    }
}

TEST_CASE("Extras that don't say what they should are warned about once, and the material is made as well as it can be", "[gltf]")
{
    TempFolder temp;

    Model model = RootAndChild();
    const int base = AddTexture(model, MakeBmp(), "Base");

    model.Json["materials"] = nlohmann::json::array({
        ExporterMaterial("BadIndex", { { "base", base }, { "mask", 99 } }),
        { { "name", "NotAnObject" }, { "extras", { { "crimson", 5 } } } },
        { { "name", "Unrelated" }, { "extras", { { "other", "a tool's" } } } },
    });
    UseMaterials(model, { 0, 1, 2 });
    temp.Write("model.glb", Glb(model));

    // Opening the project imports the model once to see what it makes, and loading it does again, which says it again
    Project project(temp.Path());

    const LogCounter badIndex(LogLevel::Warn, "'extras.crimson.mask'");
    const LogCounter notObject(LogLevel::Warn, "'extras.crimson' that isn't an object");
    const LogCounter anyWarning(LogLevel::Warn, "[GltfImporter]");

    (void)project.Imported();

    CHECK(badIndex.Count() == 1);
    CHECK(notObject.Count() == 1);
    CHECK(anyWarning.Count() == 2);

    // The role that is fine is used, on the mask shader, and the others are on the default one
    const Material& bad = project.Assets.Get(project.Output<Material>("BadIndex"));
    CHECK(bad.Shader == project.Assets.Database().FindId("engine/shaders/S_LitMask.hlsl"));
    CHECK(bad.Textures.size() == 1);
    CHECK(project.Assets.Get(project.Output<Material>("NotAnObject")).Shader == project.Assets.Database().FindId("engine/shaders/S_Lit.hlsl"));
    CHECK(project.Assets.Get(project.Output<Material>("Unrelated")).Shader == project.Assets.Database().FindId("engine/shaders/S_Lit.hlsl"));
}

TEST_CASE("The images of a .glb are sRGB where they are used for colors", "[gltf]")
{
    TempFolder temp;

    Model model = RootAndChild();
    const int color = AddTexture(model, MakeBmp(1, 2, 3), "Color");
    const int normal = AddTexture(model, MakeBmp(4, 5, 6), "Normal");
    const int roughness = AddTexture(model, MakeBmp(7, 8, 9), "Roughness");
    const int both = AddTexture(model, MakeBmp(10, 11, 12), "Both");
    AddTexture(model, MakeBmp(13, 14, 15), "Unused");

    // Both is what glows, and the occlusion too
    model.Json["materials"] = nlohmann::json::array({ {
        { "name", "Paint" },
        { "pbrMetallicRoughness", { { "baseColorTexture", { { "index", color } } }, { "metallicRoughnessTexture", { { "index", roughness } } } } },
        { "normalTexture", { { "index", normal } } },
        { "occlusionTexture", { { "index", both } } },
        { "emissiveTexture", { { "index", both } } },
    } });
    UseMaterials(model, { 0 });
    temp.Write("model.glb", Glb(model));

    Project project(temp.Path());
    (void)project.Imported();

    const auto texture = [&](std::string_view name) -> const Texture& { return project.Assets.Get(project.Output<Texture>(name)); };

    CHECK(SubPaths(project) == std::vector<std::string>{ "model.glb#tri", "model.glb#Paint", "model.glb#Color", "model.glb#Normal", "model.glb#Roughness", "model.glb#Both", "model.glb#Both (linear)" });

    CHECK(texture("Color").Srgb);
    CHECK_FALSE(texture("Normal").Srgb);
    CHECK_FALSE(texture("Roughness").Srgb);

    // Used as both makes a texture of each, from the same pixels
    CHECK(texture("Both").Srgb);
    CHECK_FALSE(texture("Both (linear)").Srgb);
    CHECK(texture("Both").Pixels == texture("Both (linear)").Pixels);

    CHECK(texture("Color").Mips);
    CHECK(texture("Color").Width == 1);

    const Material& paint = project.Assets.Get(project.Output<Material>("Paint"));
    CHECK(paint.Textures.at("EmissiveMap") == AssetID(project.Output<Texture>("Both")));
    CHECK(paint.Textures.at("OcclusionMap") == AssetID(project.Output<Texture>("Both (linear)")));
    CHECK(paint.Textures.at("MetallicRoughnessMap") == AssetID(project.Output<Texture>("Roughness")));
    CHECK(paint.Textures.at("NormalMap") == AssetID(project.Output<Texture>("Normal")));
}

TEST_CASE("Every output of a model has a name of its own", "[gltf]")
{
    TempFolder temp;

    // Two materials called A, a mesh called A, one with no name, and a used image called A. "default" is the name of a slot.
    Model model = Triangle();
    model.Json["meshes"][0]["name"] = "A";
    const int image = AddTexture(model, MakeBmp(), "A");
    model.Json["materials"] = nlohmann::json::array({
        { { "name", "A" }, { "pbrMetallicRoughness", { { "baseColorTexture", { { "index", image } } } } } },
        { { "name", "A" } },
        nlohmann::json::object(),
        { { "name", "default" } },
    });
    UseMaterials(model, { 0, 1, 2, 3, -1 });
    AddNode(model, { { "name", "Node" }, { "mesh", 0 } });
    temp.Write("model.glb", Glb(model));

    Project project(temp.Path());
    const SceneAsset& scene = project.Imported();

    CHECK(SubPaths(project) == std::vector<std::string>{ "model.glb#A", "model.glb#A (2)", "model.glb#A (3)", "model.glb#material2", "model.glb#default (2)", "model.glb#A (4)" });

    // The slots are the names they come out as, and the renderer is of what they name
    const Mesh& mesh = project.Assets.Get(project.Output<Mesh>("A"));
    CHECK(mesh.MaterialSlots == std::vector<std::string>{ "A (2)", "A (3)", "material2", "default (2)", "default" });

    const MeshRendererComponent& renderer = Of<MeshRendererComponent>(scene, "Node");
    CHECK(renderer.MaterialAssets == std::vector{ project.Output<Material>("A (2)"), project.Output<Material>("A (3)"), project.Output<Material>("material2"), project.Output<Material>("default (2)"), MaterialID{} });
    CHECK(project.Assets.Get(project.Output<Material>("A (2)")).Textures.at("ColorMap") == AssetID(project.Output<Texture>("A (4)")));
}

namespace
{
    // A .gltf with its data in a file beside it, and textures that are files of the project, as Sponza has
    struct ExternalFiles
    {
        TempFolder Temp;
        Model Source = RootAndChild();

        ExternalFiles()
        {
            Source.Json["images"] = nlohmann::json::array({ { { "uri", "textures/color.bmp" } }, { { "uri", "textures/my%20normal.bmp" } } });
            Source.Json["textures"] = nlohmann::json::array({ { { "source", 0 } }, { { "source", 1 } } });
            Source.Json["materials"] = nlohmann::json::array({ { { "name", "Paint" }, { "pbrMetallicRoughness", { { "baseColorTexture", { { "index", 0 } } } } }, { "normalTexture", { { "index", 1 } } } } });
            UseMaterials(Source, { 0 });

            Temp.Write("model.gltf", GltfWithBin(Source, "model.bin"));
            Temp.Write("model.bin", Source.Bin);
            Temp.Write("textures/color.bmp", MakeBmp(1, 2, 3));
            Temp.Write("textures/my normal.bmp", MakeBmp(4, 5, 6));
        }
    };
}

TEST_CASE_METHOD(ExternalFiles, "A .gltf with its data and images in files of their own uses the images that are in the project", "[gltf]")
{
    Project project(Temp.Path(), "model.gltf");

    // The one that holds data is sRGB until it is turned off, which is said once for each import
    const LogCounter warnings(LogLevel::Warn, "[GltfImporter] 'model.gltf'");
    const LogCounter srgb(LogLevel::Warn, "sRGB");

    const SceneAsset& scene = project.Imported();

    CHECK(SubPaths(project) == std::vector<std::string>{ "model.gltf#tri", "model.gltf#Paint" });

    const Material& paint = project.Assets.Get(project.Output<Material>("Paint"));
    CHECK(paint.Textures.at("ColorMap") == AssetID(project.Assets.Database().Find<Texture>("textures/color.bmp")));
    CHECK(paint.Textures.at("NormalMap") == AssetID(project.Assets.Database().Find<Texture>("textures/my normal.bmp")));

    CHECK(warnings.Count() == 1);
    CHECK(srgb.Count() == 1);

    const Mesh& mesh = project.Assets.Get(project.Output<Mesh>("tri"));
    CHECK(mesh.Vertices.size() == 3);
    CHECK(EntitiesIn(scene) == 2);

    SECTION("It is quiet once the texture isn't sRGB")
    {
        const TextureID normal = project.Assets.Database().Find<Texture>("textures/my normal.bmp");
        REQUIRE(SaveImportSettings(project.Assets, normal, TextureImporter{ .Srgb = false }));

        const LogCounter after(LogLevel::Warn, "sRGB");
        REQUIRE(project.Assets.Reimport(project.Source));

        CHECK(after.Count() == 0);
    }

    SECTION("A change to the data file imports the model again")
    {
        Model changed = Source;
        changed.Bin[0] = 0x40;
        Temp.Write("model.bin", changed.Bin);
        Touch(Temp.Path() / "model.bin");

        project.Assets.Refresh();
        const std::vector<AssetID> reimported = project.Assets.ReimportChanged().Imported;
        CHECK(std::ranges::find(reimported, AssetID(project.Source)) != reimported.end());

        CHECK(project.Assets.Get(project.Output<Mesh>("tri")).Vertices[0].Position.x != 0.0f);
    }
}

TEST_CASE("A .gltf with its data in the file", "[gltf]")
{
    TempFolder temp;
    temp.Write("model.gltf", Gltf(RootAndChild()));

    Project project(temp.Path(), "model.gltf");
    const SceneAsset& scene = project.Imported();

    CHECK(EntitiesIn(scene) == 2);
    CHECK(project.Assets.Get(project.Output<Mesh>("tri")).Indices.size() == 3);
}

namespace
{
    // The same as a project of its own, for the tests that look at what the import cache keeps
    struct CachedFixture
    {
        TempFolder Temp;
        fs::path Root = Temp.Path() / "assets";
        fs::path Cache = Temp.Path() / "cache";

        CachedFixture()
        {
            Model model = RootAndChild();
            const int texture = AddTexture(model, MakeBmp(), "Albedo");
            model.Json["materials"] = nlohmann::json::array({ { { "name", "Paint" }, { "pbrMetallicRoughness", { { "baseColorTexture", { { "index", texture } } } } } } });
            UseMaterials(model, { 0 });
            Temp.Write("assets/model.glb", Glb(model));
        }

        [[nodiscard]] size_t Entries(std::string_view kind) const
        {
            const fs::path folder = Cache / kind;
            return fs::exists(folder) ? static_cast<size_t>(std::distance(fs::directory_iterator(folder), fs::directory_iterator())) : 0;
        }
    };
}

TEST_CASE_METHOD(CachedFixture, "A model's geometry and images are kept, and a reimport builds neither again", "[gltf]")
{
    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, Root, Cache);
    AssetManager& assets = runtime.Assets();

    const SceneID model = assets.Database().Find<SceneAsset>("model.glb");
    REQUIRE(assets.Load(model));

    CHECK(Entries("gltf") == 1);
    CHECK(Entries("textures") == 1);

    std::map<std::string, EntityID> ids = IdsOf(*assets.Find(model));
    const ImportCacheStats before = ImportCache::Stats();

    REQUIRE(assets.Reimport(model));

    CHECK(ImportCache::Stats().Hits >= before.Hits + 2);
    CHECK(ImportCache::Stats().Stores == before.Stores);
    CHECK(Entries("gltf") == 1);
    CHECK(Entries("textures") == 1);

    // The scene and the materials are made on every import, from what the file says
    CHECK(IdsOf(*assets.Find(model)) == ids);
    CHECK(assets.Get(assets.Database().As<Mesh>(assets.Database().Output(model, "tri"))).Vertices.size() == 3);
}

TEST_CASE("A file that can't be read makes an error, and no scene", "[gltf]")
{
    TempFolder temp;
    std::string file = "model.glb";
    std::string contents;

    SECTION("A .glb cut short")
    {
        contents = Glb(RootAndChild());
        contents.resize(contents.size() - 10);
    }

    SECTION("JSON that isn't")
    {
        contents = R"({ "asset": { "version": "2.0" }, "scenes": [ )";
    }

    SECTION("An accessor that goes past its buffer")
    {
        Model model = RootAndChild();
        model.Json["accessors"][0]["count"] = 1000;
        contents = Glb(model);
    }

    SECTION("An index past the vertices")
    {
        Model model = RootAndChild();
        const size_t offset = model.Json["bufferViews"][3]["byteOffset"].get<size_t>();
        model.Bin[offset + 4] = 7;
        contents = Glb(model);
    }

    SECTION("Something it can't be shown without")
    {
        Model model = RootAndChild();
        model.Json["extensionsRequired"] = nlohmann::json::array({ "KHR_draco_mesh_compression" });
        model.Json["extensionsUsed"] = nlohmann::json::array({ "KHR_draco_mesh_compression" });
        contents = Glb(model);
    }

    SECTION("A data file that isn't there")
    {
        file = "model.gltf";
        contents = GltfWithBin(RootAndChild(), "gone.bin");
    }

    temp.Write(file, contents);

    const Refused refused(file);
    Project project(temp.Path(), file);
    REQUIRE(project.Source);

    CHECK_FALSE(project.Assets.Load(project.Source));
    CHECK(project.Assets.Find(project.Source) == nullptr);
    CHECK(refused.Importer.Count() == 1);
    CHECK(refused.Manager.Count() == 1);
}

TEST_CASE("An image that isn't one is an error, and the model is imported without it", "[gltf]")
{
    TempFolder temp;

    Model model = RootAndChild();
    const int texture = AddTexture(model, "this is not an image", "Broken");
    model.Json["materials"] = nlohmann::json::array({ { { "name", "Paint" }, { "pbrMetallicRoughness", { { "baseColorTexture", { { "index", texture } } } } } } });
    UseMaterials(model, { 0 });
    temp.Write("model.glb", Glb(model));

    Project project(temp.Path());
    const LogCounter errors(LogLevel::Error, "Failed to decode image");
    (void)project.Imported();

    CHECK(errors.Count() == 1);
    CHECK(SubPaths(project) == std::vector<std::string>{ "model.glb#tri", "model.glb#Paint" });
    CHECK(project.Assets.Get(project.Output<Material>("Paint")).Textures.empty());
}

TEST_CASE("A mesh with nothing to draw is left out, and so are the renderers that would use it", "[gltf]")
{
    TempFolder temp;

    // A mesh made of lines
    Model model = RootAndChild();
    model.Json["meshes"][0]["primitives"][0]["mode"] = 1;
    temp.Write("model.glb", Glb(model));

    // Opening the project imports it, which says what the primitive is, and loading it says what is left out
    const LogCounter primitive(LogLevel::Warn, "isn't a list of triangles");
    const LogCounter leftOut(LogLevel::Warn, "has no triangles, so it is left out");

    Project project(temp.Path());
    const SceneAsset& scene = project.Imported();

    CHECK(primitive.Count() >= 1);
    CHECK(leftOut.Count() >= 1);
    CHECK(project.Assets.Database().SubAssetsOf(project.Source).empty());
    CHECK(EntitiesIn(scene) == 2);
    CHECK_FALSE(scene.Entities.Has<MeshRendererComponent>(Named(scene, "Child")));
}

TEST_CASE("A model with no nodes is an empty scene", "[gltf]")
{
    TempFolder temp;
    temp.Write("model.glb", Glb(Triangle()));

    Project project(temp.Path());
    CHECK(EntitiesIn(project.Imported()) == 0);
    CHECK(project.Assets.Database().SubAssetsOf(project.Source).size() == 1);
}

TEST_CASE("The nodes of a model are under one root of its own, whichever they are", "[gltf]")
{
    TempFolder temp;
    Model model = Triangle();

    SECTION("One, which keeps its transform") { AddNode(model, { { "name", "A" }, { "mesh", 0 }, { "scale", { 0.7f, 0.7f, 0.7f } } }); }

    SECTION("Several")
    {
        AddNode(model, { { "name", "A" }, { "mesh", 0 }, { "scale", { 0.7f, 0.7f, 0.7f } } });
        AddNode(model, { { "name", "B" }, { "translation", { 1, 2, 3 } } });
    }

    SECTION("None") {}

    const size_t nodes = model.Json.contains("nodes") ? model.Json["nodes"].size() : 0;
    temp.Write("model.glb", Glb(model));

    Project project(temp.Path());
    const SceneAsset& scene = project.Imported();
    const ConstEntity root = scene.Entities.GetRoot();

    CHECK(root.Get<IdComponent>().Id == EntityID{ AssetID::FromName(project.Source, "root") });
    CHECK(root.Get<TransformComponent>() == TransformComponent{});
    CHECK_FALSE(root.Has<MeshRendererComponent>());
    CHECK(UnderRoot(scene.Entities).size() == nodes);

    if (nodes > 0)
    {
        const ConstEntity a = scene.Entities.GetEntity(UnderRoot(scene.Entities)[0]);
        CHECK(a.Get<TransformComponent>().Scale == glm::vec3(0.7f));
        CHECK(a.Has<MeshRendererComponent>());

        // What references in scenes made before are saved with
        CHECK(a.Get<IdComponent>().Id == EntityID{ AssetID::FromName(project.Source, "node:A") });
    }
}
