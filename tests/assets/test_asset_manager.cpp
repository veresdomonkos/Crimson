#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/asset_observer.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/assets/import_cache.hpp>
#include <crimson/assets/meta_file.hpp>

#include <crimson/core/log.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "engine_renames.hpp"

#include "support/asset_loading.hpp"
#include "support/gltf_files.hpp"
#include "support/log_counter.hpp"
#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LoadAll;
using crimson::tests::LogCounter;
using crimson::tests::SaveAsset;
using crimson::tests::SaveImportSettings;
using crimson::tests::TempFolder;

namespace fs = std::filesystem;

constexpr std::string_view kTriangleObj = "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n";
constexpr std::string_view kValidMaterial = R"({ "shader": "engine/shaders/S_Lit.hlsl" })";
constexpr std::string_view kBrokenShader = "this does not compile";

constexpr std::string_view kShader = R"(
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)";

// A 1x1 uncompressed BMP, as PNGs are hard to write out by hand
static std::string MakeImage()
{
    constexpr std::array<unsigned char, 58> kBytes = {
        'B', 'M', 58, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,
        40, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 24, 0, 0, 0, 0, 0, 4, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        255, 0, 0, 0
    };
    return std::string(reinterpret_cast<const char*>(kBytes.data()), kBytes.size());
}

// The file times can be too coarse to tell two quick saves apart, so the change is made to look later
static void Touch(const fs::path& file, std::chrono::seconds ahead = std::chrono::seconds(2))
{
    fs::last_write_time(file, fs::last_write_time(file) + ahead);
}

static bool Contains(const std::vector<AssetID>& ids, AssetID id)
{
    return std::ranges::find(ids, id) != ids.end();
}

template <typename T>
static bool Contains(const std::vector<TypedAssetID<T>>& ids, TypedAssetID<T> id)
{
    return std::ranges::find(ids, id) != ids.end();
}

static std::string MaterialWith(std::string_view shader, std::string_view color)
{
    return std::string(R"({ "shader": ")") + std::string(shader) + R"(", "properties": { "Color": )" + std::string(color) + " } }";
}

// The id of a scene's first root entity
static EntityID FirstRootId(const SceneAsset& scene)
{
    return scene.Entities.Get<IdComponent>(scene.Entities.GetRoots().front()).Id;
}

static std::string ReadFile(const fs::path& file)
{
    std::ifstream stream(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

// The id an engine asset has at a path
static std::string EngineIdOf(std::string_view path)
{
    return AssetID::FromName(kAssetPathNamespace, path).ToString();
}

TEST_CASE("Scanning finds a folder's assets and skips the rest", "[assets]")
{
    const TempFolder temp;
    temp.Write("meshes/nested/tri.obj", kTriangleObj);
    temp.Write("textures/a.BMP", MakeImage());
    temp.Write("notes.txt", "not an asset");
    temp.Write("shaders/common.hlsli", "// only an include");

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("meshes/nested/tri.obj");
    REQUIRE(mesh);
    REQUIRE(assets.Database().GetInfo(mesh));
    CHECK(assets.Database().GetInfo(mesh)->Type == &TypeOf<Mesh>());
    CHECK(assets.Database().GetInfo(mesh)->Path == "meshes/nested/tri.obj");

    // The extension's case doesn't matter
    CHECK(assets.Database().Find<Texture>("textures/a.BMP"));

    CHECK_FALSE(assets.Database().FindId("notes.txt"));
    CHECK_FALSE(assets.Database().FindId("shaders/common.hlsli"));
    CHECK_FALSE(assets.Database().Find<Mesh>("no/such/asset.obj"));
    CHECK(assets.Database().GetInfo(AssetID{}) == nullptr);
}

TEST_CASE("A folder that doesn't exist gives just the engine's assets", "[assets]")
{
    const TempFolder temp;

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path() / "nothing");
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    CHECK(assets.Database().Find<Material>("engine/materials/M_Default.mat"));
    CHECK(std::ranges::all_of(assets.Database().List(TypeOf<Mesh>()), [](const AssetInfo* info) { return info->ReadOnly && info->Path.starts_with("engine/"); }));
}

TEST_CASE("An asset keeps its id through its meta file", "[assets]")
{
    const TempFolder temp;
    const fs::path file = temp.Write("tri.obj", kTriangleObj);

    const AssetID first = ProjectRuntime(GetEngineResources(), temp.Path()).Assets().Database().Find<Mesh>("tri.obj");
    REQUIRE(first);

    CHECK(fs::exists(fs::path(file) += ".meta"));

    SECTION("When reopened")
    {
        CHECK(ProjectRuntime(GetEngineResources(), temp.Path()).Assets().Database().Find<Mesh>("tri.obj") == first);
    }

    SECTION("When the file is moved along with its meta")
    {
        fs::create_directories(temp.Path() / "moved");
        fs::rename(file, temp.Path() / "moved/tri.obj");
        fs::rename(fs::path(file) += ".meta", temp.Path() / "moved/tri.obj.meta");

        ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);

        CHECK(assets.Database().Find<Mesh>("moved/tri.obj") == first);
        CHECK_FALSE(assets.Database().Find<Mesh>("tri.obj"));
    }

    SECTION("Unless the meta is lost")
    {
        fs::remove(fs::path(file) += ".meta");
        CHECK(ProjectRuntime(GetEngineResources(), temp.Path()).Assets().Database().Find<Mesh>("tri.obj") != first);
    }
}

TEST_CASE("A corrupt meta file gets replaced", "[assets]")
{
    const TempFolder temp;
    temp.Write("tri.obj", kTriangleObj);
    temp.Write("tri.obj.meta", "{ not json");

    const AssetID id = ProjectRuntime(GetEngineResources(), temp.Path()).Assets().Database().Find<Mesh>("tri.obj");

    CHECK(id);
    CHECK(ProjectRuntime(GetEngineResources(), temp.Path()).Assets().Database().Find<Mesh>("tri.obj") == id);
}

TEST_CASE("A file copied along with its meta gets its own id", "[assets]")
{
    const TempFolder temp;
    const fs::path original = temp.Write("a.obj", kTriangleObj);

    { ProjectRuntime first(GetEngineResources(), temp.Path()); }

    fs::copy_file(original, temp.Path() / "b.obj");
    fs::copy_file(fs::path(original) += ".meta", temp.Path() / "b.obj.meta");

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MeshID a = assets.Database().Find<Mesh>("a.obj");
    const MeshID b = assets.Database().Find<Mesh>("b.obj");

    REQUIRE(a);
    REQUIRE(b);
    CHECK(a != b);
    CHECK(assets.Database().GetInfo(a)->Path == "a.obj");
    CHECK(assets.Database().GetInfo(b)->Path == "b.obj");

    // And it sticks
    ProjectRuntime reopenedRuntime(GetEngineResources(), temp.Path());
    AssetManager& reopened = reopenedRuntime.Assets();
    LoadAll(reopened);
    CHECK(reopened.Database().Find<Mesh>("a.obj") != reopened.Database().Find<Mesh>("b.obj"));
}

TEST_CASE("Listing is sorted by path and filtered by type", "[assets]")
{
    const TempFolder temp;
    temp.Write("z.obj", kTriangleObj);
    temp.Write("a.obj", kTriangleObj);
    temp.Write("m/b.obj", kTriangleObj);
    temp.Write("image.bmp", MakeImage());

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    // The engine's own meshes are listed too, but only the project's are under test here
    std::vector<std::string> paths;
    for (const AssetInfo* info : assets.Database().List(TypeOf<Mesh>()))
    {
        if (!info->ReadOnly)
            paths.push_back(info->Path);
    }

    CHECK(paths == std::vector<std::string>{ "a.obj", "m/b.obj", "z.obj" });
}

TEST_CASE("Engine assets are always there, with the same id everywhere", "[assets]")
{
    const TempFolder projectA;
    const TempFolder projectB;

    ProjectRuntime aRuntime(GetEngineResources(), projectA.Path());
    AssetManager& a = aRuntime.Assets();
    ProjectRuntime bRuntime(GetEngineResources(), projectB.Path());
    AssetManager& b = bRuntime.Assets();

    for (const char* path : { "engine/materials/M_Default.mat", "engine/materials/internal/M_ToneMap.mat", "engine/materials/internal/M_Outline.mat",
                              "engine/shaders/S_Lit.hlsl" })
    {
        CAPTURE(path);
        CHECK(a.Database().FindId(path));
        CHECK(a.Database().FindId(path) == b.Database().FindId(path));
    }

    CHECK(engine_materials::Default(a.Database()) == a.Database().Find<Material>("engine/materials/M_Default.mat"));

    // Includes aren't assets, and engine assets don't write metas anywhere
    CHECK_FALSE(a.Database().FindId("engine/shaders/crimson/bindings.hlsli"));
    CHECK(fs::is_empty(projectA.Path()));
}

TEST_CASE("The renderer's own shaders and materials are internal", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), fs::path("does/not/exist"));
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    for (const std::string_view path : { "engine/shaders/internal/S_ToneMap.hlsl", "engine/materials/internal/M_Outline.mat", "engine/materials/internal/M_Missing.mat", "engine/scenes/internal/SC_NewScene.scene" })
    {
        const AssetInfo* info = assets.Database().GetInfo(assets.Database().FindId(path));
        REQUIRE(info);
        CHECK(IsInternal(*info));
    }

    for (const std::string_view path : { "engine/shaders/S_Lit.hlsl", "engine/materials/M_Default.mat", "engine/meshes/SM_Cube.obj" })
    {
        const AssetInfo* info = assets.Database().GetInfo(assets.Database().FindId(path));
        REQUIRE(info);
        CHECK_FALSE(IsInternal(*info));
    }
}

TEST_CASE("An engine asset renamed twice is found from either old name", "[assets]")
{
    const auto exists = [](std::string_view path) { return path == "c"; };

    constexpr std::array<EngineRename, 2> twice = { { { "a", "b" }, { "b", "c" } } };
    CHECK(FollowRenames(twice, "a", exists) == "c");
    CHECK(FollowRenames(twice, "b", exists) == "c");
    CHECK(FollowRenames(twice, "c", exists) == "c");
    CHECK(FollowRenames(twice, "d", exists).empty());

    constexpr std::array<EngineRename, 2> loop = { { { "x", "y" }, { "y", "x" } } };
    CHECK(FollowRenames(loop, "x", exists).empty());
}

TEST_CASE("Opening a project writes the engine's new names into its files", "[assets]")
{
    const TempFolder temp;
    const fs::path material = temp.Write("mine.mat", R"({ "shader": "engine/shaders/main.hlsl" })");
    const fs::path scene = temp.Write("level.scene", R"({ "version": 1, "entities": [ { "meshRenderer": { "mesh": { "guid": ")"
        + EngineIdOf("engine/meshes/cube.obj") + R"(", "path": "engine/meshes/cube.obj" } } } ] })");

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    const AssetManager& assets = assetsRuntime.Assets();

    const std::string materialText = ReadFile(material);
    CHECK_THAT(materialText, Catch::Matchers::ContainsSubstring("engine/shaders/S_Lit.hlsl"));
    CHECK_THAT(materialText, !Catch::Matchers::ContainsSubstring("main.hlsl"));

    const std::string sceneText = ReadFile(scene);
    CHECK_THAT(sceneText, Catch::Matchers::ContainsSubstring(R"("path": "engine/meshes/SM_Cube.obj")"));
    CHECK_THAT(sceneText, Catch::Matchers::ContainsSubstring(assets.Database().FindId("engine/meshes/SM_Cube.obj").ToString()));
    CHECK_THAT(sceneText, !Catch::Matchers::ContainsSubstring("meshes/cube.obj"));
}

TEST_CASE("A meta file naming another type is warned about, and its importer's type wins", "[assets]")
{
    const TempFolder temp;
    temp.Write("tri.obj", kTriangleObj);
    temp.Write("tri.obj.meta", R"({ "guid": "00000000-0000-0000-0000-0000000000ab", "type": "Texture", "importerVersion": 1, "settings": {} })");

    const LogCounter warnings(LogLevel::Warn, "says it is a Texture, but its importer makes Mesh");
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    CHECK(warnings.Count() == 1);

    const AssetInfo* info = assets.Database().GetInfo(AssetID::FromString("00000000-0000-0000-0000-0000000000ab"));
    REQUIRE(info);
    CHECK(info->Path == "tri.obj");
    CHECK(info->Type == &TypeOf<Mesh>());
}

TEST_CASE("The engine's built-in meshes import, at the size they are meant to be", "[assets]")
{
    const TempFolder temp;
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    struct Expected
    {
        const char* Path;
        glm::vec3 Min;
        glm::vec3 Max;
    };

    const std::array kMeshes = {
        Expected{ "engine/meshes/SM_Cube.obj",     { -0.5f, -0.5f, -0.5f }, { 0.5f, 0.5f, 0.5f } },
        Expected{ "engine/meshes/SM_Sphere.obj",   { -0.5f, -0.5f, -0.5f }, { 0.5f, 0.5f, 0.5f } },
        Expected{ "engine/meshes/SM_Cylinder.obj", { -0.5f, -1.0f, -0.5f }, { 0.5f, 1.0f, 0.5f } },
        Expected{ "engine/meshes/SM_Capsule.obj",  { -0.5f, -1.0f, -0.5f }, { 0.5f, 1.0f, 0.5f } },
        Expected{ "engine/meshes/SM_Plane.obj",    { -5.0f,  0.0f, -5.0f }, { 5.0f, 0.0f, 5.0f } },
        Expected{ "engine/meshes/SM_Quad.obj",     { -0.5f, -0.5f,  0.0f }, { 0.5f, 0.5f, 0.0f } },
    };

    const auto near = [](const glm::vec3& a, const glm::vec3& b) { return glm::all(glm::lessThan(glm::abs(a - b), glm::vec3(1e-4f))); };

    for (const Expected& expected : kMeshes)
    {
        CAPTURE(expected.Path);

        const MeshID id = assets.Database().Find<Mesh>(expected.Path);
        REQUIRE(id);
        CHECK(assets.Database().GetInfo(id)->ReadOnly);

        const Mesh* mesh = assets.Find(id);
        REQUIRE(mesh);
        CHECK(mesh->SubMeshes.size() == 1);
        CHECK(mesh->MaterialSlots.size() == 1);
        CHECK(near(mesh->Bounds.Min, expected.Min));
        CHECK(near(mesh->Bounds.Max, expected.Max));
    }

    CHECK(assets.Database().List(TypeOf<Mesh>()).size() == kMeshes.size());
}

TEST_CASE("Every engine material imports, without any project files", "[assets]")
{
    const TempFolder temp;
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const auto materials = assets.Database().List(TypeOf<Material>());
    REQUIRE_FALSE(materials.empty());

    for (const AssetInfo* info : materials)
    {
        CAPTURE(info->Path);

        const Material* material = assets.Find(assets.Database().As<Material>(info->Id));
        REQUIRE(material);
        CHECK(assets.Find(material->Shader));
    }
}

TEST_CASE("A project can't shadow the engine's assets", "[assets]")
{
    const TempFolder temp;
    temp.Write("engine/materials/M_Default.mat", R"({ "shader": "nope" })");

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MaterialID id = assets.Load<Material>("engine/materials/M_Default.mat");
    REQUIRE(id);
    CHECK(assets.Database().GetInfo(id)->ReadOnly);
    CHECK(assets.Find(assets.Get(id).Shader));
    CHECK_FALSE(fs::exists(temp.Path() / "engine/materials/M_Default.mat.meta"));
}

TEST_CASE("A project's material can use an engine shader, or its own", "[assets]")
{
    const TempFolder temp;
    temp.Write("mine.mat", R"({
        "shader": "engine/shaders/S_Lit.hlsl",
        "renderMode": "transparent",
        "cull": "none",
        "properties": { "Color": [0.1, 0.2, 0.3, 1.0] },
        "textures": { "Albedo": "image.bmp" }
    })");
    temp.Write("image.bmp", MakeImage());
    temp.Write("deep/down/custom.hlsl", R"(
#include "crimson/lighting.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)");
    temp.Write("custom.mat", R"({ "shader": "deep/down/custom.hlsl" })");

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    SECTION("Engine shader, with settings, properties and textures")
    {
        const Material& material = assets.Get(assets.Load<Material>("mine.mat"));
        CHECK(material.Shader == assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl"));
        CHECK(material.Settings.RenderMode == MaterialRenderMode::Transparent);
        CHECK(material.Settings.Cull == CullMode::None);
        CHECK(material.Properties.at("Color").Numbers == std::vector{ 0.1f, 0.2f, 0.3f, 1.0f });
        CHECK(material.Textures.at("Albedo") == assets.Database().Find<Texture>("image.bmp"));
    }

    SECTION("Own shader, in a subfolder, using the engine's includes")
    {
        const Material& material = assets.Get(assets.Load<Material>("custom.mat"));
        CHECK(assets.Find(material.Shader));
    }
}

TEST_CASE("Everything is imported once, when the manager opens", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.mat", kValidMaterial);
    temp.Write("b.mat", kValidMaterial);
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MaterialID a = assets.Database().Find<Material>("a.mat");
    const MaterialID b = assets.Database().Find<Material>("b.mat");

    AssetChangeReader<Material> materialChanges = assets.ReadChanges<Material>();
    const AssetChanges<Material> first = materialChanges.Take();
    CHECK(Contains(first.Added, a));
    CHECK(Contains(first.Added, b));
    CHECK(first.Changed.empty());
    CHECK(first.Removed.empty());

    // Asking for it is no import
    CHECK(assets.Load<Material>("a.mat") == a);
    CHECK(&assets.Get(a) == assets.Find(a));
    CHECK(&assets.Get(a) == &assets.Get(assets.Load<Material>("a.mat")));

    const AssetChanges<Material> second = materialChanges.Take();
    CHECK(second.Added.empty());
    CHECK(second.Changed.empty());
}

TEST_CASE("A failed import is logged once and not tried again", "[assets]")
{
    const TempFolder temp;
    temp.Write("broken.hlsl", kBrokenShader);
    temp.Write("uses_broken.mat", R"({ "shader": "broken.hlsl" })");
    temp.Write("also_uses_broken.mat", R"({ "shader": "broken.hlsl" })");

    const LogCounter errors(LogLevel::Error, "Compilation failed");
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const ShaderID shader = assets.Database().Find<Shader>("broken.hlsl");
    REQUIRE(shader);

    for (int i = 0; i < 3; ++i)
    {
        CHECK_FALSE(assets.Find(shader));
        CHECK(assets.Load<Shader>("broken.hlsl") == shader);
    }

    // The materials only name it, so they are fine
    CHECK(assets.Find(assets.Load<Material>("uses_broken.mat")));
    CHECK(assets.Find(assets.Load<Material>("also_uses_broken.mat")));

    CHECK(errors.Count() == 1);
    CHECK_FALSE(Contains(assets.ReadChanges<Shader>().Take().Added, shader));
}

TEST_CASE("Materials that can't import fail cleanly", "[assets]")
{
    const TempFolder temp;

    SECTION("Broken JSON")
    {
        temp.Write("m.mat", "{ not json");
        ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);
        CHECK_FALSE(assets.Find(assets.Load<Material>("m.mat")));
    }

    SECTION("No shader is a material to fix")
    {
        temp.Write("m.mat", "{}");

        const LogCounter errors(LogLevel::Error, "missing 'shader'");
        ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);

        const Material* material = assets.Find(assets.Load<Material>("m.mat"));
        REQUIRE(material);
        CHECK_FALSE(material->Shader);
        CHECK(errors.Count() == 1);
    }

    SECTION("A shader that doesn't exist is kept as missing")
    {
        temp.Write("m.mat", R"({ "shader": "nope.hlsl" })");
        ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);

        const Material* material = assets.Find(assets.Load<Material>("m.mat"));
        REQUIRE(material);
        CHECK(assets.Database().IsMissing(material->Shader));
        CHECK_FALSE(assets.Find(material->Shader));
    }

    SECTION("A missing texture stays in the material")
    {
        temp.Write("m.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "Albedo": "nope.bmp" } })");
        ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);

        const Material* material = assets.Find(assets.Load<Material>("m.mat"));
        REQUIRE(material);
        REQUIRE(material->Textures.contains("Albedo"));
        CHECK(assets.Database().IsMissing(material->Textures.at("Albedo")));
    }
}

TEST_CASE("Empty and mistyped requests get nothing", "[assets]")
{
    const TempFolder temp;
    temp.Write("tri.obj", kTriangleObj);
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    CHECK(assets.Find(MaterialID{}) == nullptr);
    CHECK(assets.Find(MeshID{}) == nullptr);
    CHECK_FALSE(assets.Load<Material>("no/such.mat"));

    SECTION("Asking for the wrong type gives nothing of that type")
    {
        CHECK_FALSE(assets.Load<Material>("tri.obj"));
        CHECK_FALSE(assets.Load<Texture>("tri.obj"));
        CHECK_FALSE(assets.Load<Shader>("tri.obj"));
        CHECK(assets.Find(assets.Load<Mesh>("tri.obj")) != nullptr);
    }
}

TEST_CASE("Typed ids only come from assets of their type", "[assets]")
{
    const TempFolder temp;
    temp.Write("tri.obj", kTriangleObj);
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const AssetID untyped = assets.Database().FindId("tri.obj");
    const MeshID mesh = assets.Database().Find<Mesh>("tri.obj");

    CHECK(mesh);
    CHECK(mesh == assets.As<Mesh>(untyped));
    CHECK(static_cast<AssetID>(mesh) == untyped);
    CHECK(assets.Find(mesh) != nullptr);
    CHECK(assets.Load<Mesh>("tri.obj") == mesh);

    SECTION("Another type gives an empty id")
    {
        CHECK_FALSE(assets.TryAs<Texture>(untyped));
        CHECK_FALSE(assets.Database().Find<Material>("tri.obj"));
        CHECK_FALSE(assets.Load<Material>("tri.obj"));
    }

    SECTION("So does an id or path that doesn't exist")
    {
        CHECK_FALSE(assets.As<Mesh>(AssetID::Generate()));
        CHECK_FALSE(assets.Database().Find<Mesh>("no/such.obj"));
        CHECK(assets.Find(MeshID{}) == nullptr);
    }

    SECTION("Engine assets have types too")
    {
        const ShaderID shader = assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl");
        REQUIRE(shader);
        CHECK(assets.Find(shader));
    }
}

TEST_CASE("Each asset has the type its file is, with a store of its own", "[assets]")
{
    const TempFolder temp;
    temp.Write("tri.obj", kTriangleObj);
    temp.Write("image.bmp", MakeImage());
    temp.Write("mine.mat", kValidMaterial);
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    SECTION("Each is of the type that names it")
    {
        std::vector<std::string> kinds;

        for (const char* path : { "tri.obj", "image.bmp", "mine.mat", "engine/shaders/S_Lit.hlsl", "engine/scenes/internal/SC_NewScene.scene" })
        {
            const AssetInfo* info = assets.Database().GetInfo(assets.Database().FindId(path));
            REQUIRE(info);
            kinds.emplace_back(info->Type->Name);
        }

        CHECK(kinds == std::vector<std::string>{ "Mesh", "Texture", "Material", "Shader", "Scene" });
    }

    SECTION("Every type of asset is registered once, in the order they were")
    {
        std::vector<std::string> kinds;
        for (const TypeInfo& type : AssetTypes(assets.Types()))
            kinds.emplace_back(type.Name);

        CHECK(kinds == std::vector<std::string>{ "Texture", "Mesh", "Shader", "Material", "Scene" });
    }

    SECTION("An id of one type isn't one of another, and finds nothing in its store")
    {
        const AssetID image = assets.Database().FindId("image.bmp");
        CHECK(assets.TryAs<Texture>(image));
        CHECK_FALSE(assets.TryAs<Mesh>(image));
        CHECK_FALSE(assets.TryAs<Material>(image));

        CHECK(assets.Find(assets.As<Texture>(image)));
        CHECK(assets.Find(MeshID{}) == nullptr);
    }
}

TEST_CASE("A texture imports as pixels with its settings", "[assets]")
{
    const TempFolder temp;
    temp.Write("image.bmp", MakeImage());
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const Texture& texture = assets.Get(assets.Load<Texture>("image.bmp"));

    CHECK(texture.Width == 1);
    CHECK(texture.Height == 1);
    REQUIRE(texture.Pixels.size() == 4);

    // The BMP's one pixel is blue
    CHECK(std::to_integer<int>(texture.Pixels[0]) == 0);
    CHECK(std::to_integer<int>(texture.Pixels[2]) == 255);
    CHECK(std::to_integer<int>(texture.Pixels[3]) == 255);

    // What it was imported as, which its settings are the importer's
    CHECK(texture.Srgb);
    CHECK(texture.Mips);
    CHECK(*assets.FindSettings<TextureImporter>(assets.Database().FindId("image.bmp")) == TextureImporter{});
}

TEST_CASE("Images decode from memory", "[assets]")
{
    SECTION("A valid one")
    {
        const std::string image = MakeImage();
        const std::optional<Texture> texture = textures::Decode(std::as_bytes(std::span(image)));

        REQUIRE(texture);
        CHECK(texture->Width == 1);
        CHECK(texture->Height == 1);
        CHECK(textures::ReadImageSize(std::as_bytes(std::span(image))) == std::pair{ 1, 1 });
    }

    SECTION("Garbage")
    {
        const std::string garbage = "not an image at all";
        const LogCounter errors(LogLevel::Error, "Failed to decode");

        CHECK_FALSE(textures::Decode(std::as_bytes(std::span(garbage))));
        CHECK_FALSE(textures::ReadImageSize(std::as_bytes(std::span(garbage))));
        CHECK(errors.Count() == 1);
    }
}

TEST_CASE("Meshes import their geometry, bounds and material slots", "[assets]")
{
    const TempFolder temp;

    SECTION("Without materials, they get one slot")
    {
        temp.Write("tri.obj", kTriangleObj);
        ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);

        const Mesh& mesh = assets.Get(assets.Load<Mesh>("tri.obj"));
        CHECK(mesh.Vertices.size() == 3);
        CHECK(mesh.Indices == std::vector<uint32_t>{ 0, 1, 2 });
        CHECK(mesh.MaterialSlots == std::vector<std::string>{ "default" });
        REQUIRE(mesh.SubMeshes.size() == 1);
        CHECK(mesh.SubMeshes[0].IndexCount == 3);
        CHECK(mesh.Bounds.Min == glm::vec3(0.0f));
        CHECK(mesh.Bounds.Max == glm::vec3(1.0f, 2.0f, 0.0f));
        CHECK(assets.FindSettings<ObjImporter>(assets.Database().FindId("tri.obj"))->FlipV);
    }

    SECTION("With a material file next to it")
    {
        temp.Write("tri.mtl", "newmtl red\nKd 1 0 0\nnewmtl blue\nKd 0 0 1\n");
        temp.Write("tri.obj", "mtllib tri.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl blue\nf 1 2 3\n");
        ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);

        const Mesh& mesh = assets.Get(assets.Load<Mesh>("tri.obj"));
        CHECK(mesh.MaterialSlots.size() == 2);
        REQUIRE(mesh.SubMeshes.size() == 1);
        CHECK(mesh.MaterialSlots[mesh.SubMeshes[0].MaterialSlot] == "blue");
    }

    SECTION("A file without geometry fails")
    {
        temp.Write("empty.obj", "# nothing here\n");
        ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);
        CHECK(assets.Find(assets.Load<Mesh>("empty.obj")) == nullptr);
    }

    SECTION("The V flip is the mesh's setting")
    {
        temp.Write("tri.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0.25\nvt 1 0.25\nvt 0 1\nf 1/1 2/2 3/3\n");
        ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);

        const MeshID id = assets.Load<Mesh>("tri.obj");
        CHECK(assets.Get(id).Vertices[0].UV.y == 0.75f);

        REQUIRE(SaveImportSettings(assets, id, ObjImporter{ .FlipV = false }));
        CHECK(assets.Get(id).Vertices[0].UV.y == 0.25f);
        CHECK_FALSE(assets.FindSettings<ObjImporter>(id)->FlipV);
    }
}

TEST_CASE("Assets import from folders with non-ASCII names", "[assets]")
{
    const TempFolder temp;
    const fs::path folder = fs::path(u8"Játék");

    temp.Write(folder / "tri.mtl", "newmtl red\nKd 1 0 0\n");
    temp.Write(folder / "tri.obj", "mtllib tri.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl red\nf 1 2 3\n");
    temp.Write(folder / "image.bmp", MakeImage());
    temp.Write(folder / "own.hlsli", "#define VALUE 1.0\n");
    temp.Write(folder / "shader.hlsl", R"(
#include "own.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, VALUE); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)");
    temp.Write(folder / "own.mat", R"({ "shader": "shader.hlsl" })");

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path() / folder);
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const Mesh* mesh = assets.Find(assets.Load<Mesh>("tri.obj"));
    REQUIRE(mesh);
    CHECK(mesh->MaterialSlots == std::vector<std::string>{ "red" });
    CHECK(assets.Find(assets.Load<Texture>("image.bmp")));
    CHECK(assets.Find(assets.Find(assets.Load<Material>("own.mat"))->Shader));
}

TEST_CASE("The engine's default and missing materials are its own", "[assets]")
{
    const TempFolder temp;
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MaterialID defaultMaterial = engine_materials::Default(assets.Database());
    const MaterialID missing = engine_materials::Missing(assets.Database());

    REQUIRE(defaultMaterial);
    REQUIRE(missing);
    CHECK(missing != defaultMaterial);
    CHECK(assets.Database().GetInfo(defaultMaterial)->ReadOnly);
    CHECK(assets.Database().GetInfo(missing)->ReadOnly);
    CHECK(assets.Find(missing));
}

TEST_CASE("Engine assets saved under their old names still import", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), fs::path("does/not/exist"));
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const AssetID lit = assets.Database().FindId("engine/shaders/S_Lit.hlsl");
    const AssetID cube = assets.Database().FindId("engine/meshes/SM_Cube.obj");
    REQUIRE(lit);
    REQUIRE(cube);

    SECTION("A material, by id and path or by path alone")
    {
        const std::string saved = R"({ "shader": { "guid": ")" + EngineIdOf("engine/shaders/main.hlsl") + R"(", "path": "engine/shaders/main.hlsl" } })";

        for (const std::string& text : { saved, std::string(R"({ "shader": "engine/shaders/main.hlsl" })") })
        {
            const auto data = assets.ParseAsset<Material>(text, "test");
            REQUIRE(data);
            CHECK(data->Shader == lit);
            CHECK_THAT(assets.WriteAsset<Material>(*data), Catch::Matchers::ContainsSubstring(R"("path": "engine/shaders/S_Lit.hlsl")"));
        }
    }

    SECTION("A scene")
    {
        const std::string text = R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-0000000000b2", "meshRenderer": { "mesh": { "guid": ")" + EngineIdOf("engine/meshes/cube.obj")
            + R"(", "path": "engine/meshes/cube.obj" }, "materials": [ "engine/materials/default.mat" ] } } ] })";

        auto data = assets.ParseAsset<SceneAsset>(text, "test");
        REQUIRE(data);
        REQUIRE(data->Entities.GetRoots().size() == 1);

        const auto& renderer = data->Entities.GetEntity(data->Entities.GetRoots()[0]).Get<MeshRendererComponent>();
        CHECK(AssetID(renderer.MeshAsset) == cube);
        CHECK(renderer.MaterialAssets.at(0) == engine_materials::Default(assets.Database()));

        const std::string written = assets.WriteAsset<SceneAsset>(*data);
        CHECK_THAT(written, Catch::Matchers::ContainsSubstring("engine/meshes/SM_Cube.obj"));
        CHECK_THAT(written, Catch::Matchers::ContainsSubstring("engine/materials/M_Default.mat"));
    }

    SECTION("An id that was never an engine asset's stays as it is")
    {
        const AssetID other = AssetID::Generate();
        CHECK(assets.Database().Redirect(other) == other);
        CHECK(assets.Database().Redirect(lit) == lit);
    }
}

TEST_CASE("A scene file's entities get ids that stay", "[assets]")
{
    constexpr std::string_view kIdless = R"({ "version": 1, "entities": [ { "name": "A", "children": [ { "name": "B" } ] }, { "name": "C" } ] })";

    const TempFolder temp;
    const fs::path file = temp.Write("level.scene", kIdless);

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const SceneID id = assets.Database().Find<SceneAsset>("level.scene");
    REQUIRE(id);

    const SceneAsset* first = assets.Find(id);
    REQUIRE(first);
    CHECK(FirstRootId(*first));
    CHECK_THAT(ReadFile(file), Catch::Matchers::ContainsSubstring(FirstRootId(*first).ToString()));

    SECTION("Another manager over the folder reads the same ids")
    {
        ProjectRuntime otherRuntime(GetEngineResources(), temp.Path());
        AssetManager& other = otherRuntime.Assets();
        LoadAll(other);

        const SceneAsset* again = other.Find(other.Database().Find<SceneAsset>("level.scene"));
        REQUIRE(again);
        CHECK(other.WriteAsset<SceneAsset>(*again) == assets.WriteAsset<SceneAsset>(*first));
    }

    SECTION("A file edited back to no ids after the manager was built gets them again, and keeps them")
    {
        temp.Write("level.scene", kIdless);
        Touch(file);

        REQUIRE(assets.Reimport(id));
        const std::string third = assets.WriteAsset<SceneAsset>(*assets.Find(id));

        REQUIRE(assets.Reimport(id));
        CHECK(assets.WriteAsset<SceneAsset>(*assets.Find(id)) == third);
    }
}

TEST_CASE("A scene file that can't be given ids is said so", "[assets]")
{
    const TempFolder temp;
    temp.Write("level.scene", R"({ "version": 1, "entities": [ { "name": "A" } ] })");

    // A directory where the temporary file goes, for the write to fail whatever the platform says about permissions
    fs::create_directory(temp.Path() / "level.scene.saving");

    const LogCounter errors(LogLevel::Error, "Can't write");
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    REQUIRE(assets.Database().Find<SceneAsset>("level.scene"));
    CHECK(errors.Count() >= 1);
}

TEST_CASE("A scene saved by a newer version doesn't import", "[assets]")
{
    const TempFolder temp;
    const fs::path file = temp.Write("newer.scene", R"({ "version": 2, "entities": [] })");
    temp.Write("older.scene", R"({ "version": 0, "entities": [] })");

    const LogCounter errors(LogLevel::Error, "reads up to");
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    CHECK_FALSE(assets.Find(assets.Database().Find<SceneAsset>("newer.scene")));
    CHECK_FALSE(assets.Find(assets.Database().Find<SceneAsset>("older.scene")));
    CHECK(errors.Count() == 2);

    // Left alone, for the editor that wrote it to read
    CHECK(ReadFile(file) == R"({ "version": 2, "entities": [] })");
}

TEST_CASE("Every engine scene imports", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), fs::path("does/not/exist"));
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    int scenes = 0;

    for (const EmbeddedFile& file : GetEngineResources())
    {
        if (!file.Path.ends_with(".scene"))
            continue;

        ++scenes;
        DYNAMIC_SECTION(file.Path)
        {
            CHECK(assets.Find(assets.Database().Find<SceneAsset>("engine/" + std::string(file.Path))));
        }
    }

    CHECK(scenes > 0);
}

TEST_CASE("New scenes share no ids with each other or the template", "[assets]")
{
    const TempFolder temp;
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const std::optional<SceneAsset> first = scene_files::New(assets);
    const std::optional<SceneAsset> second = scene_files::New(assets);
    const SceneAsset* base = assets.Find(assets.Database().Find<SceneAsset>("engine/scenes/internal/SC_NewScene.scene"));
    REQUIRE(first);
    REQUIRE(second);
    REQUIRE(base);

    CHECK(FirstRootId(*first) != FirstRootId(*second));
    CHECK(FirstRootId(*first) != FirstRootId(*base));
    CHECK(FirstRootId(*second) != FirstRootId(*base));

    SECTION("And made as files they keep to that")
    {
        const SceneID a = assets.Create<SceneAsset>("a.scene", *first);
        const SceneID b = assets.Create<SceneAsset>("b.scene", *second);
        REQUIRE(a);
        REQUIRE(b);
        CHECK(assets.WriteAsset<SceneAsset>(*assets.Find(a)) == assets.WriteAsset<SceneAsset>(*first));
        CHECK(FirstRootId(*assets.Find(a)) != FirstRootId(*assets.Find(b)));
    }
}

namespace
{
    // The engine's cache is shared by the whole process, so a test that gives it a folder has to take it back
    class EngineCacheFolder
    {
    public:
        explicit EngineCacheFolder(const fs::path& folder) { ImportCache::Engine().SetFolder(folder); }
        ~EngineCacheFolder() { ImportCache::Engine().SetFolder({}); }

        EngineCacheFolder(const EngineCacheFolder&) = delete;
        EngineCacheFolder& operator=(const EngineCacheFolder&) = delete;
    };
}

TEST_CASE("The engine's shaders use the engine cache", "[assets]")
{
    const TempFolder temp;
    const fs::path engineCache = temp.Path() / "engine_cache";
    const fs::path projectCache = temp.Path() / ".crimson" / "cache";

    ImportCache::Engine().ForgetMemory();
    const EngineCacheFolder guard(engineCache);

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path() / "assets", projectCache);
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    REQUIRE(assets.Find(assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl")));

    REQUIRE(fs::is_directory(engineCache / "shaders"));
    CHECK_FALSE(fs::is_empty(engineCache / "shaders"));
    CHECK_FALSE(fs::exists(projectCache));
}

TEST_CASE("A moved project still imports its shaders from its cache", "[assets]")
{
    const TempFolder temp;
    temp.Write("a/assets/helper.hlsli", "#define HELPER_VALUE 1.0\n");
    temp.Write("a/assets/mine.hlsl", R"(
#include "helper.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, HELPER_VALUE); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)");

    ImportCache::Engine().ForgetMemory();

    {
        ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path() / "a" / "assets", temp.Path() / "a" / ".crimson" / "cache");
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);
        REQUIRE(assets.Find(assets.Database().Find<Shader>("mine.hlsl")));
    }

    ImportCache::Engine().ForgetMemory();
    fs::rename(temp.Path() / "a", temp.Path() / "b");

    const ImportCacheStats before = ImportCache::Stats();
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path() / "b" / "assets", temp.Path() / "b" / ".crimson" / "cache");
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    CHECK(assets.Find(assets.Database().Find<Shader>("mine.hlsl")));
    CHECK(ImportCache::Stats().Hits - before.Hits >= 1);

    // The restored dependency has to be the moved file, or this change wouldn't import it again
    const fs::path helper = temp.Write("b/assets/helper.hlsli", "#define HELPER_VALUE 2.0\n");
    Touch(helper);

    const ImportCacheStats beforeChange = ImportCache::Stats();
    CHECK_FALSE(assets.ReimportChanged().empty());
    CHECK(ImportCache::Stats().Stores - beforeChange.Stores == 1);
}

TEST_CASE("Asset types are known by their C++ types and named by their TypeInfo", "[assets]")
{
    const TempFolder temp;
    ProjectRuntime runtime(GetEngineResources(), temp.Path());
    const TypeRegistry& types = runtime.Types();

    CHECK(TypeOf<Texture>().Name == "Texture");
    CHECK(TypeOf<Mesh>().Name == "Mesh");
    CHECK(TypeOf<Shader>().Name == "Shader");
    CHECK(TypeOf<Material>().Name == "Material");
    CHECK(TypeOf<SceneAsset>().Name == "Scene");

    CHECK(&TypeOf<Material>() != &TypeOf<SceneAsset>());
    CHECK(types.Find("Material") == &TypeOf<Material>());
    CHECK_FALSE(types.Find("Unknown"));
}

TEST_CASE("Every kind's files are known to the database, with the settings a new one starts with", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.png", MakeImage());
    temp.Write("a.obj", kTriangleObj);
    temp.Write("a.hlsl", kShader);
    temp.Write("a.mat", kValidMaterial);
    temp.Write("a.scene", R"({ "version": 1, "entities": [] })");

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const auto infoOf = [&](std::string_view path) -> const AssetInfo& { return *assets.Database().GetInfo(assets.Database().FindId(path)); };

    // An imported file's settings are its importer's, as they are by default, and a file that is the asset has none
    CHECK(*infoOf("a.png").Settings.TryAs<TextureImporter>() == TextureImporter{});
    CHECK(*infoOf("a.obj").Settings.TryAs<ObjImporter>() == ObjImporter{});
    CHECK(infoOf("a.hlsl").Settings.Type() == infoOf("a.hlsl").Importer);
    CHECK_FALSE(infoOf("a.mat").Settings);
    CHECK_FALSE(infoOf("a.scene").Settings);

    // The name goes into files and comes out as itself
    std::ifstream meta(meta::PathFor(temp.Path() / "a.obj"));
    CHECK(nlohmann::json::parse(meta)["type"].get<std::string>() == "Mesh");
}

TEST_CASE("The version changes when assets come, go or move", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.mat", kValidMaterial);
    temp.Write("image.bmp", MakeImage());
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    uint64_t version = assets.Database().Version();
    const auto changed = [&]
    {
        const bool different = assets.Database().Version() != version;
        version = assets.Database().Version();
        return different;
    };

    const MaterialID material = assets.Database().Find<Material>("a.mat");
    const TextureID texture = assets.Database().Find<Texture>("image.bmp");

    SECTION("Not by looking things up, or by changing them in place")
    {
        REQUIRE(assets.Find(material));
        CHECK_FALSE(changed());

        assets.Patch(material, [&](Material& asset) { asset.Properties["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f }; });
        CHECK_FALSE(changed());
    }

    SECTION("By what comes, moves and goes")
    {
        const MaterialID created = assets.Create<Material>("b.mat", materials::New(assets.Database()));
        REQUIRE(created);
        CHECK(changed());

        REQUIRE(assets.Rename(created, "folder/b.mat"));
        CHECK(changed());

        REQUIRE(assets.Delete(created));
        CHECK(changed());

        temp.Write("c.mat", kValidMaterial);
        CHECK(assets.Refresh().empty());
        LoadAll(assets);
        CHECK(changed());
    }

    SECTION("Not by importing one again")
    {
        REQUIRE(assets.Find(texture));
        CHECK_FALSE(changed());

        REQUIRE(SaveImportSettings(assets, texture, TextureImporter{ .FlipY = true }));
        CHECK_FALSE(changed());
    }
}

TEST_CASE("A scene file's references found by path get their guids", "[assets]")
{
    const TempFolder temp;
    temp.Write("crate.scene", R"({ "version": 1, "entities": [ { "name": "Crate" } ] })");
    const fs::path file = temp.Write("level.scene", R"({ "version": 1, "entities": [ { "name": "A", "instance": "crate.scene" } ] })");

    const LogCounter warnings(LogLevel::Warn, "stale guid");
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const SceneID level = assets.Database().Find<SceneAsset>("level.scene");
    const SceneID crate = assets.Database().Find<SceneAsset>("crate.scene");
    REQUIRE(level);
    REQUIRE(crate);

    SECTION("A path alone")
    {
        REQUIRE(assets.Find(level));
        const std::string written = ReadFile(file);
        CHECK_THAT(written, Catch::Matchers::ContainsSubstring(crate.ToString()));

        Touch(file);
        REQUIRE(assets.Reimport(level));
        CHECK(ReadFile(file) == written);
    }

    SECTION("A stale guid warns once")
    {
        temp.Write("level.scene", R"({ "version": 1, "entities": [ { "name": "A", "instance": { "guid": ")" + AssetID::Generate().ToString() + R"(", "path": "crate.scene" } } ] })");
        Touch(file);

        REQUIRE(assets.Reimport(level));
        REQUIRE(assets.Reimport(level));

        CHECK(warnings.Count() == 1);
        CHECK_THAT(ReadFile(file), Catch::Matchers::ContainsSubstring(crate.ToString()));
    }

    SECTION("A reference to nothing leaves the file as it is")
    {
        temp.Write("level.scene", R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-0000000000a1", "instance": "no/such.scene" } ] })");
        const std::string before = ReadFile(file);
        Touch(file);

        REQUIRE(assets.Reimport(level));
        CHECK(ReadFile(file) == before);
    }
}

TEST_CASE("Imports are watched through every file they read", "[assets]")
{
    const TempFolder temp;
    const fs::path includeFile = temp.Write("helper.hlsli", "#define HELPER_VALUE 1.0\n");
    temp.Write("mine.hlsl", R"(
#include "helper.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, HELPER_VALUE); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)");
    const fs::path slotsFile = temp.Write("slots.mtl", "newmtl Paint\nKd 1 0 0\n");
    temp.Write("slots.obj", "mtllib slots.mtl\nv 0 0 0\nv 1 0 0\nv 0 2 0\nusemtl Paint\nf 1 2 3\n");
    const fs::path imageFile = temp.Write("image.bmp", MakeImage());

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const ShaderID shader = assets.Database().Find<Shader>("mine.hlsl");
    const MeshID mesh = assets.Database().Find<Mesh>("slots.obj");
    const TextureID texture = assets.Database().Find<Texture>("image.bmp");
    REQUIRE(assets.Find(shader));
    REQUIRE(assets.Find(mesh));

    // What was imported before is no change
    AssetChangeReader<Shader> shaderChanges = assets.ReadChanges<Shader>();
    std::ignore = shaderChanges.Take();
    AssetChangeReader<Mesh> meshChanges = assets.ReadChanges<Mesh>();
    std::ignore = meshChanges.Take();
    AssetChangeReader<Texture> textureChanges = assets.ReadChanges<Texture>();
    std::ignore = textureChanges.Take();
    CHECK(assets.ReimportChanged().empty());

    SECTION("An included file imports the shader again")
    {
        temp.Write("helper.hlsli", "#define HELPER_VALUE 2.0\n");
        Touch(includeFile);

        const std::vector<AssetID> reimported = assets.ReimportChanged();
        CHECK(reimported == std::vector<AssetID>{ shader });
        CHECK(Contains(shaderChanges.Take().Changed, shader));
    }

    SECTION("An include that wasn't there is noticed when it is made")
    {
        temp.Write("broken.hlsl", R"(
#include "later.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, LATER_VALUE); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)");
        assets.Refresh();
        LoadAll(assets);

        const ShaderID broken = assets.Database().Find<Shader>("broken.hlsl");
        REQUIRE(broken);
        CHECK_FALSE(assets.Find(broken));

        temp.Write("later.hlsli", "#define LATER_VALUE 1.0\n");

        CHECK(Contains(assets.ReimportChanged(), AssetID(broken)));
        CHECK(assets.Find(broken));
    }

    SECTION("A material library imports the mesh again")
    {
        REQUIRE(assets.Get(mesh).MaterialSlots == std::vector<std::string>{ "Paint" });

        temp.Write("slots.mtl", "newmtl Wood\nKd 0 1 0\nnewmtl Paint\nKd 1 0 0\n");
        Touch(slotsFile);
        temp.Write("slots.obj", "mtllib slots.mtl\nv 0 0 0\nv 1 0 0\nv 0 2 0\nusemtl Wood\nf 1 2 3\nusemtl Paint\nf 1 3 2\n");
        Touch(temp.Path() / "slots.obj");

        REQUIRE(Contains(assets.ReimportChanged(), AssetID(mesh)));
        CHECK(assets.Get(mesh).MaterialSlots == std::vector<std::string>{ "Wood", "Paint" });
    }

    SECTION("Editing only the .mtl is enough")
    {
        temp.Write("slots.mtl", "newmtl Paint\nKd 0 1 0\nnewmtl Wood\nKd 0 1 0\n");
        Touch(slotsFile);

        CHECK(Contains(assets.ReimportChanged(), AssetID(mesh)));
        CHECK(assets.Get(mesh).MaterialSlots.size() == 2);
    }

    SECTION("An image that is changed imports again, too")
    {
        temp.Write("image.bmp", MakeImage());
        Touch(imageFile);

        CHECK(assets.ReimportChanged() == std::vector<AssetID>{ texture });
    }

    SECTION("What was imported again is left alone the next time")
    {
        Touch(includeFile);
        CHECK(assets.ReimportChanged().size() == 1);
        CHECK(assets.ReimportChanged().empty());
    }
}

TEST_CASE("A file that doesn't import any more keeps the last version", "[assets]")
{
    const TempFolder temp;
    const fs::path file = temp.Write("mine.hlsl", kShader);
    temp.Write("mine.mat", R"({ "shader": "mine.hlsl" })");

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const ShaderID shader = assets.Database().Find<Shader>("mine.hlsl");
    REQUIRE(assets.Find(shader));

    const Shader before = *assets.Find(shader);
    AssetChangeReader<Shader> shaderChanges = assets.ReadChanges<Shader>();
    std::ignore = shaderChanges.Take();

    const LogCounter errors(LogLevel::Error, "last version that did stays");

    temp.Write("mine.hlsl", kBrokenShader);
    Touch(file);

    CHECK(assets.ReimportChanged().empty());
    CHECK(errors.Count() == 1);

    // Not tried again until it changes
    CHECK(assets.ReimportChanged().empty());
    CHECK(errors.Count() == 1);

    REQUIRE(assets.Find(shader));
    CHECK(assets.Find(shader)->Binary.Vertex == before.Binary.Vertex);
    CHECK(shaderChanges.Take().Changed.empty());

    temp.Write("mine.hlsl", kShader);
    Touch(file, std::chrono::seconds(4));
    CHECK(assets.ReimportChanged() == std::vector<AssetID>{ shader });
}

TEST_CASE("An edit marks the asset changed and unsaved, and saving clears it", "[assets]")
{
    const TempFolder temp;
    const fs::path file = temp.Write("mine.mat", MaterialWith("engine/shaders/S_Lit.hlsl", "[1, 0, 0, 1]"));

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const MaterialID material = assets.Database().Find<Material>("mine.mat");
    REQUIRE(material);

    AssetChangeReader<Material> materialChanges = assets.ReadChanges<Material>();
    std::ignore = materialChanges.Take();
    CHECK_FALSE(assets.IsUnsaved(material));
    CHECK_FALSE(assets.HasUnsaved());

    assets.Patch(material, [&](Material& asset) { asset.Properties["Color"] = { 0.0f, 0.0f, 1.0f, 1.0f }; });

    CHECK(assets.IsUnsaved(material));
    CHECK(assets.HasUnsaved());
    CHECK(assets.Unsaved() == std::vector<AssetID>{ material });

    const AssetChanges<Material> changes = materialChanges.Take();
    CHECK(changes.Changed == std::vector<MaterialID>{ material });
    CHECK(changes.Added.empty());
    CHECK(materialChanges.Take().Changed.empty());

    // The file says what it said
    CHECK(assets.SavedAsset(material).Properties.at("Color").Numbers == std::vector{ 1.0f, 0.0f, 0.0f, 1.0f });

    SECTION("Saving writes the file")
    {
        REQUIRE(assets.Save(material));

        CHECK_FALSE(assets.IsUnsaved(material));
        CHECK(assets.SavedAsset(material).Properties.at("Color").Numbers == std::vector{ 0.0f, 0.0f, 1.0f, 1.0f });
        CHECK_THAT(ReadFile(file), Catch::Matchers::ContainsSubstring("[0.0, 0.0, 1.0, 1.0]"));

        // Not what the watcher imports again
        CHECK(assets.ReimportChanged().empty());
    }

    SECTION("Saving everything does the same")
    {
        REQUIRE(assets.SaveAll());
        CHECK_FALSE(assets.HasUnsaved());
        CHECK(assets.SavedAsset(material).Properties.at("Color").Numbers == std::vector{ 0.0f, 0.0f, 1.0f, 1.0f });
    }

    SECTION("Importing it again gives up the edit")
    {
        REQUIRE(assets.Reimport(material));

        CHECK_FALSE(assets.IsUnsaved(material));
        CHECK(assets.Get(material).Properties.at("Color").Numbers == std::vector{ 1.0f, 0.0f, 0.0f, 1.0f });
        CHECK(Contains(materialChanges.Take().Changed, material));
    }

    SECTION("An edited asset is not imported again from a file that changed, with a warning")
    {
        const LogCounter warnings(LogLevel::Warn, "unsaved changes");

        temp.Write("mine.mat", MaterialWith("engine/shaders/S_Lit.hlsl", "[0, 1, 0, 1]"));
        Touch(file);

        CHECK(assets.ReimportChanged().empty());
        CHECK(assets.ReimportChanged().empty());
        CHECK(warnings.Count() == 1);
        CHECK(assets.Get(material).Properties.at("Color").Numbers == std::vector{ 0.0f, 0.0f, 1.0f, 1.0f });
    }
}

TEST_CASE("Engine assets can't be saved or imported again", "[assets]")
{
    const TempFolder temp;
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MaterialID engine = engine_materials::Default(assets.Database());

    CHECK_FALSE(assets.Save(engine));
    CHECK_FALSE(assets.Reimport(engine));
    CHECK_FALSE(SaveAsset(assets, engine, assets.Get(engine)));
}

TEST_CASE("An asset that is removed is gone for whoever has its id", "[assets]")
{
    const TempFolder temp;
    temp.Write("image.bmp", MakeImage());
    temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp" } })");

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const TextureID texture = assets.Database().Find<Texture>("image.bmp");
    const MaterialID material = assets.Database().Find<Material>("mine.mat");
    REQUIRE(assets.Find(texture));

    AssetChangeReader<Texture> textureChanges = assets.ReadChanges<Texture>();
    std::ignore = textureChanges.Take();

    REQUIRE(assets.Delete(texture));

    CHECK(assets.Find(texture) == nullptr);
    CHECK(assets.Database().IsMissing(texture));

    const AssetChanges<Texture> changes = textureChanges.Take();
    CHECK(changes.Removed == std::vector<TextureID>{ texture });
    CHECK(changes.Added.empty());

    // The material keeps naming it, for the file to work again when the image is back
    REQUIRE(assets.Find(material));
    CHECK(assets.Get(material).Textures.at("ColorMap") == texture);
}

TEST_CASE("An asset made and deleted before the changes were taken is nothing", "[assets]")
{
    const TempFolder temp;
    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    AssetChangeReader<Material> materialChanges = assets.ReadChanges<Material>();
    std::ignore = materialChanges.Take();

    const MaterialID made = assets.Create<Material>("new.mat", materials::New(assets.Database()));
    REQUIRE(made);
    REQUIRE(assets.Delete(made));

    const AssetChanges<Material> changes = materialChanges.Take();
    CHECK_FALSE(Contains(changes.Added, made));
    CHECK_FALSE(Contains(changes.Changed, made));
}

TEST_CASE("A texture's settings are stored in its meta, and imported again with it", "[assets]")
{
    const TempFolder temp;
    const fs::path file = temp.Write("image.bmp", MakeImage());

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const TextureID id = assets.Database().Find<Texture>("image.bmp");
    REQUIRE(id);

    CHECK((*assets.FindSettings<TextureImporter>(id)) == TextureImporter{});
    AssetChangeReader<Texture> textureChanges = assets.ReadChanges<Texture>();
    std::ignore = textureChanges.Take();

    REQUIRE(SaveImportSettings(assets, id, TextureImporter{ .Srgb = false, .GenerateMips = false, .FlipY = true }));

    std::ifstream meta(meta::PathFor(file));
    const nlohmann::json written = nlohmann::json::parse(meta);
    CHECK(written["settings"]["srgb"] == false);
    CHECK(written["settings"]["flipY"] == true);
    CHECK(written["settings"]["generateMips"] == false);

    const TextureImporter stored = (*assets.FindSettings<TextureImporter>(id));
    CHECK_FALSE(stored.Srgb);
    CHECK(stored.FlipY);
    CHECK_FALSE(stored.GenerateMips);

    CHECK(*assets.FindSettings<TextureImporter>(id) == stored);
    CHECK(Contains(textureChanges.Take().Changed, id));

    // And it sticks
    ProjectRuntime reopenedRuntime(GetEngineResources(), temp.Path());
    AssetManager& reopened = reopenedRuntime.Assets();
    LoadAll(reopened);
    CHECK(*reopened.FindSettings<TextureImporter>(reopened.Database().FindId("image.bmp")) == stored);
}

TEST_CASE("A key a document doesn't have takes the default", "[assets]")
{
    const TempFolder temp;
    temp.Write("image.bmp", MakeImage());
    temp.Write("image.bmp.meta", R"({ "guid": "00000000-0000-0000-0000-0000000000cd", "type": "Texture", "importerVersion": 1, "settings": { "srgb": false } })");

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const TextureID id = assets.Database().Find<Texture>("image.bmp");

    CHECK((*assets.FindSettings<TextureImporter>(id)) == TextureImporter{ .Srgb = false });
    CHECK(*assets.FindSettings<TextureImporter>(id) == TextureImporter{ .Srgb = false });
    CHECK_FALSE(assets.Get(id).Srgb);
}

TEST_CASE("Reimporting a material reads its file again", "[assets]")
{
    const TempFolder temp;
    temp.Write("mine.mat", MaterialWith("engine/shaders/S_Lit.hlsl", "[1, 0, 0, 1]"));

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const MaterialID material = assets.Database().Find<Material>("mine.mat");
    REQUIRE(material);

    temp.Write("mine.mat", MaterialWith("engine/shaders/S_Lit.hlsl", "[0, 1, 0, 1]"));

    // Not by itself, as nothing looked
    CHECK(assets.Get(material).Properties.at("Color").Numbers == std::vector{ 1.0f, 0.0f, 0.0f, 1.0f });

    AssetChangeReader<Material> materialChanges = assets.ReadChanges<Material>();
    std::ignore = materialChanges.Take();
    REQUIRE(assets.Reimport(material));

    CHECK(assets.Get(material).Properties.at("Color").Numbers == std::vector{ 0.0f, 1.0f, 0.0f, 1.0f });
    CHECK(materialChanges.Take().Changed == std::vector<MaterialID>{ material });
}

TEST_CASE("A reimport that fails keeps the asset as it was", "[assets]")
{
    const TempFolder temp;
    temp.Write("mine.mat", MaterialWith("engine/shaders/S_Lit.hlsl", "[1, 0, 0, 1]"));

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const MaterialID material = assets.Database().Find<Material>("mine.mat");
    const Material before = assets.Get(material);
    AssetChangeReader<Material> materialChanges = assets.ReadChanges<Material>();
    std::ignore = materialChanges.Take();

    temp.Write("mine.mat", "{ not json");

    const LogCounter errors(LogLevel::Error, "last version that did stays");
    CHECK_FALSE(assets.Reimport(material));
    CHECK(errors.Count() == 1);

    CHECK(assets.Get(material) == before);
    CHECK(materialChanges.Take().Changed.empty());
}

namespace
{
    // A scene that uses a mesh with a material that has a texture, and another scene it contains, next to files nothing uses
    struct UsedFiles
    {
        TempFolder Temp;

        UsedFiles()
        {
            Temp.Write("used.obj", kTriangleObj);
            Temp.Write("unused.obj", kTriangleObj);
            Temp.Write("image.bmp", MakeImage());
            Temp.Write("other.bmp", MakeImage());
            Temp.Write("used.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp" } })");
            Temp.Write("unused.mat", kValidMaterial);
            Temp.Write("inner.scene", R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-0000000000e1", "name": "Inner" } ] })");
            Temp.Write("level.scene", R"({ "version": 1, "entities": [
                { "id": "00000000-0000-4000-8000-0000000000e2", "name": "Mesh", "meshRenderer": { "mesh": "used.obj", "materials": [ "used.mat" ] } },
                { "id": "00000000-0000-4000-8000-0000000000e3", "name": "Instance", "instance": "inner.scene" } ] })");

            // Once, so every file has its meta and a project opened after is not new to anyone
            ProjectRuntime firstRuntime(GetEngineResources(), Temp.Path());
            AssetManager& first = firstRuntime.Assets();
        }
    };
}

TEST_CASE_METHOD(UsedFiles, "Opening a project imports nothing of what it has", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    for (const AssetInfo* info : assets.Database().ListAll())
        CHECK_FALSE(assets.Find(info->Id));

    CHECK(assets.ReadChanges<Texture>().Take().Added.empty());
    CHECK(assets.ReadChanges<Mesh>().Take().Added.empty());
    CHECK(assets.ReadChanges<Shader>().Take().Added.empty());
    CHECK(assets.ReadChanges<Material>().Take().Added.empty());
    CHECK(assets.ReadChanges<SceneAsset>().Take().Added.empty());
}

TEST_CASE_METHOD(UsedFiles, "Loading a scene loads what it uses, and nothing else", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const AssetDatabase& database = assets.Database();

    const SceneID level = assets.Load<SceneAsset>("level.scene");
    REQUIRE(level);

    CHECK(assets.Find(level));
    CHECK(assets.Find(database.Find<Mesh>("used.obj")));
    CHECK(assets.Find(database.Find<Material>("used.mat")));
    CHECK(assets.Find(database.Find<Texture>("image.bmp")));
    CHECK(assets.Find(database.Find<Shader>("engine/shaders/S_Lit.hlsl")));
    CHECK(assets.Find(database.Find<SceneAsset>("inner.scene")));

    CHECK_FALSE(assets.Find(database.Find<Mesh>("unused.obj")));
    CHECK_FALSE(assets.Find(database.Find<Material>("unused.mat")));
    CHECK_FALSE(assets.Find(database.Find<Texture>("other.bmp")));
    CHECK_FALSE(assets.Find(database.Find<Mesh>("engine/meshes/SM_Cube.obj")));

    SECTION("Loading again loads what the scene gained")
    {
        const TextureID other = database.Find<Texture>("other.bmp");
        CHECK_FALSE(assets.Find(other));

        // The scene is opened, changed and saved, as the editor does
        Scene live;
        live.Open(assets.Get(level), assets, level);
        live.GetEntity(live.Entities().GetRoots()[0]).Patch<MeshRendererComponent>([&](MeshRendererComponent& renderer)
        {
            renderer.MaterialAssets.push_back(database.Find<Material>("unused.mat"));
        });

        REQUIRE(tests::SaveScene(assets, level, live));

        CHECK(assets.Load(level));
        CHECK(assets.Find(database.Find<Material>("unused.mat")));
        CHECK_FALSE(assets.Find(other));
    }

    SECTION("An asset alone loads what it refers to")
    {
        ProjectRuntime otherRuntime(GetEngineResources(), Temp.Path());
        AssetManager& other = otherRuntime.Assets();

        REQUIRE(other.Load(other.Database().FindId("used.mat")));
        CHECK(other.Find(other.Database().Find<Texture>("image.bmp")));
        CHECK_FALSE(other.Find(other.Database().Find<Mesh>("used.obj")));
    }

    SECTION("What is gone, or isn't an asset, loads nothing")
    {
        CHECK_FALSE(assets.Load(AssetID{}));
        CHECK_FALSE(assets.Load(AssetID::Generate()));
    }
}

TEST_CASE_METHOD(UsedFiles, "A failed import isn't tried again by Load until a file changes", "[assets]")
{
    const fs::path file = Temp.Write("broken.mat", "{ not json");

    // A new file is loaded once to see what it makes, so it is found first, with its meta written
    {
        ProjectRuntime firstRuntime(GetEngineResources(), Temp.Path());
        const AssetManager& first = firstRuntime.Assets();
    }

    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const MaterialID id = assets.Database().Find<Material>("broken.mat");
    REQUIRE(id);

    {
        const LogCounter errors(LogLevel::Error, "");
        CHECK_FALSE(assets.Load(id));
        CHECK(errors.Count() > 0);
    }

    {
        const LogCounter errors(LogLevel::Error, "");
        CHECK_FALSE(assets.Load(id));
        CHECK_FALSE(assets.Load(id));
        CHECK(errors.Count() == 0);
    }

    // The file changed, so the manager reads it again
    Temp.Write("broken.mat", kValidMaterial);
    Touch(file);

    CHECK(Contains(assets.ReimportChanged(), AssetID(id)));
    CHECK(assets.Find(id));
}

TEST_CASE_METHOD(UsedFiles, "An edit marks an asset unsaved, and saving or importing again clears it", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const MaterialID id = assets.Database().Find<Material>("used.mat");
    REQUIRE(assets.Load(id));

    CHECK_FALSE(assets.IsUnsaved(id));
    CHECK_FALSE(assets.HasUnsaved());

    assets.Patch(id, [&](Material& asset) { asset.Settings.Cull = CullMode::None; });

    CHECK(assets.IsUnsaved(id));
    CHECK(assets.HasUnsaved());
    CHECK(assets.Unsaved() == std::vector<AssetID>{ id });

    SECTION("Editing it back leaves the mark, as it is only a mark")
    {
        assets.Patch(id, [&](Material& asset) { asset.Settings.Cull = CullMode::Back; });
        CHECK(assets.IsUnsaved(id));
    }

    SECTION("Whoever knows it is as saved again says so")
    {
        assets.MarkSaved(id);
        CHECK_FALSE(assets.IsUnsaved(id));
        CHECK_FALSE(assets.HasUnsaved());
    }

    SECTION("Saving")
    {
        REQUIRE(assets.Save(id));
        CHECK_FALSE(assets.IsUnsaved(id));
    }

    SECTION("Saving all")
    {
        REQUIRE(assets.SaveAll());
        CHECK_FALSE(assets.HasUnsaved());
    }

    SECTION("Importing it again")
    {
        REQUIRE(assets.Reimport(id));
        CHECK_FALSE(assets.IsUnsaved(id));
        CHECK(assets.Get(id).Settings.Cull == CullMode::Back);
    }

    SECTION("An asset that goes isn't unsaved any more")
    {
        REQUIRE(assets.Delete(id));
        CHECK_FALSE(assets.HasUnsaved());
    }
}

TEST_CASE_METHOD(UsedFiles, "Patching a texture's settings applies them to its meta and imports it again", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const TextureID id = assets.Database().Find<Texture>("image.bmp");
    REQUIRE(assets.Load(id));
    REQUIRE(assets.FindSettings<TextureImporter>(id)->FlipY == false);

    AssetChangeReader<Texture> textureChanges = assets.ReadChanges<Texture>();
    std::ignore = textureChanges.Take();

    REQUIRE(assets.PatchSettings<TextureImporter>(id, [](TextureImporter& settings) { settings.FlipY = true; }));
    CHECK(assets.FindSettings<TextureImporter>(id)->FlipY == true);

    // Applied, so the meta says so and nothing is left to save
    CHECK(assets.Database().GetInfo(id)->Settings.View().As<TextureImporter>().FlipY == true);
    CHECK_FALSE(assets.IsUnsaved(id));

    // The reimport is a change for whoever draws it
    CHECK(Contains(textureChanges.Take().Changed, id));
}

TEST_CASE_METHOD(UsedFiles, "Who may patch, patch the settings of and save an asset", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const AssetDatabase& database = assets.Database();
    LoadAll(assets);

    const AssetID material = database.FindId("used.mat");
    const AssetID image = database.FindId("image.bmp");
    const AssetID scene = database.FindId("level.scene");
    const AssetID engine = database.FindId("engine/shaders/S_Lit.hlsl");

    // A data asset of the project is patched and saved, an imported one has its settings changed, and a scene can't be copied
    CHECK(assets.CanPatch(material));
    CHECK_FALSE(assets.CanPatchSettings(material));
    CHECK(assets.CanSave(material));

    CHECK_FALSE(assets.CanPatch(image));
    CHECK(assets.CanPatchSettings(image));
    CHECK_FALSE(assets.CanSave(image));

    CHECK_FALSE(assets.CanPatch(scene));
    CHECK_FALSE(assets.CanPatchSettings(scene));
    CHECK(assets.CanSave(scene));

    // The engine's and what isn't there can't be changed or saved (a sub-asset is checked with its source's)
    for (const AssetID refused : { engine, AssetID::Generate(), AssetID{} })
    {
        CHECK_FALSE(assets.CanPatch(refused));
        CHECK_FALSE(assets.CanPatchSettings(refused));
        CHECK_FALSE(assets.CanSave(refused));
    }

    SECTION("A refused change doesn't run")
    {
        int ran = 0;

        CHECK_FALSE(assets.Patch(image, [&](MutAnyPtr) { ++ran; }));
        CHECK_FALSE(assets.Patch(engine, [&](MutAnyPtr) { ++ran; }));
        CHECK_FALSE(assets.PatchSettings(material, [&](MutAnyPtr) { ++ran; }));
        CHECK_FALSE(assets.PatchSettings<TextureImporter>(engine, [&](TextureImporter&) { ++ran; }));
        CHECK(ran == 0);
        CHECK_FALSE(assets.HasUnsaved());
    }

    SECTION("What the asset is, and what it is imported with, are found by the same id")
    {
        CHECK(assets.Find(material).Type() == &TypeOf<Material>());
        CHECK(assets.Find(image).Type() == &TypeOf<Texture>());
        CHECK_FALSE(assets.FindSettings(material));
        CHECK(assets.FindSettings(image).Type() == &TypeOf<TextureImporter>());
    }

    SECTION("A scene is saved, and can't be patched")
    {
        // It can't be copied for undo to keep what it was, so it doesn't compile
        constexpr auto patchable = []<typename T>(T*) { return requires(AssetManager& manager, TypedAssetID<T> id) { manager.Patch(id, [](T&) {}); }; };
        static_assert(patchable(static_cast<Material*>(nullptr)));
        static_assert(!patchable(static_cast<SceneAsset*>(nullptr)));
    }
}

TEST_CASE_METHOD(UsedFiles, "Settings that stay the same import nothing, and a source that isn't loaded has them", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const AssetID image = assets.Database().FindId("image.bmp");

    // Not loaded, and still has them, as they are the database's
    REQUIRE_FALSE(assets.Find(image));
    REQUIRE(assets.FindSettings<TextureImporter>(image));
    CHECK(*assets.FindSettings<TextureImporter>(image) == TextureImporter{});

    REQUIRE(assets.Load(image));
    AssetChangeReader<Texture> changes = assets.ReadChanges<Texture>();
    std::ignore = changes.Take();

    // The same settings are no change, and no import
    REQUIRE(assets.PatchSettings<TextureImporter>(image, [](TextureImporter& settings) { settings.FlipY = false; }));
    CHECK(changes.Take().Changed.empty());

    REQUIRE(assets.PatchSettings<TextureImporter>(image, [](TextureImporter& settings) { settings.FlipY = true; }));
    CHECK(Contains(changes.Take().Changed, assets.As<Texture>(image)));
    CHECK_FALSE(assets.IsUnsaved(image));
}

TEST_CASE_METHOD(UsedFiles, "ReadImports reports an import that isn't kept, which the readers of what is stored aren't told", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const TextureID id = assets.Database().Find<Texture>("image.bmp");
    REQUIRE_FALSE(assets.Find(id));

    AssetChangeReader<Texture> imports = assets.ReadImports<Texture>();
    AssetChangeReader<Texture> stored = assets.ReadChanges<Texture>();
    std::ignore = imports.Take();
    std::ignore = stored.Take();

    REQUIRE(assets.PatchSettings<TextureImporter>(id, [](TextureImporter& settings) { settings.FlipY = true; }));

    const AssetChanges<Texture> imported = imports.Take();
    CHECK(imported.Changed == std::vector{ id });
    CHECK(imported.Added.empty());
    CHECK(imported.Removed.empty());

    // Still not loaded, so nothing that is stored changed
    CHECK_FALSE(assets.Find(id));
    const AssetChanges<Texture> kept = stored.Take();
    CHECK(kept.Added.empty());
    CHECK(kept.Changed.empty());
    CHECK(kept.Removed.empty());
}

TEST_CASE("ReadImports reports a removal, loaded or not", "[assets]")
{
    using namespace crimson::tests::gltf;

    const TempFolder temp;
    temp.Write("image.bmp", MakeImage());

    Model model = Triangle();
    const int texture = AddTexture(model, MakeBmp(), "Albedo");
    model.Json["materials"] = nlohmann::json::array({ { { "name", "Paint" }, { "pbrMetallicRoughness", { { "baseColorTexture", { { "index", texture } } } } } } });
    model.Json["meshes"][0]["primitives"][0]["material"] = 0;
    temp.Write("model.glb", Glb(model));

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const AssetDatabase& database = assets.Database();
    const TextureID image = database.Find<Texture>("image.bmp");
    const SceneID scene = database.Find<SceneAsset>("model.glb");
    REQUIRE(assets.Load(scene));

    const TextureID albedo = database.As<Texture>(database.Output(scene, "Albedo"));
    const std::vector<ImportedOutput>& outputs = database.GetInfo(scene)->Outputs;
    const auto meshOutput = std::ranges::find(outputs, &TypeOf<Mesh>(), &ImportedOutput::Type);
    REQUIRE(meshOutput != outputs.end());
    const MeshID mesh = database.As<Mesh>(AssetID::FromName(scene, meshOutput->Name));

    AssetChangeReader<Texture> textures = assets.ReadImports<Texture>();
    AssetChangeReader<Mesh> meshes = assets.ReadImports<Mesh>();
    std::ignore = textures.Take();
    std::ignore = meshes.Take();

    // Never loaded
    REQUIRE_FALSE(assets.Find(image));
    REQUIRE(assets.Delete(image));
    CHECK(textures.Take().Removed == std::vector{ image });

    // Loaded, with what its import made
    REQUIRE(assets.Delete(scene));
    CHECK(textures.Take().Removed == std::vector{ albedo });
    CHECK(meshes.Take().Removed == std::vector{ mesh });
}

TEST_CASE_METHOD(UsedFiles, "ReadImports reports a file of an asset that isn't loaded changed on disk once Refresh finds it", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const TextureID id = assets.Database().Find<Texture>("image.bmp");

    AssetChangeReader<Texture> imports = assets.ReadImports<Texture>();
    std::ignore = imports.Take();

    // Green instead of blue
    std::string repainted = MakeImage();
    repainted[54] = 0;
    repainted[55] = static_cast<char>(255);
    Touch(Temp.Write("image.bmp", repainted));

    CHECK(imports.Take().Changed.empty());

    std::ignore = assets.Refresh();
    CHECK(imports.Take().Changed == std::vector{ id });
    CHECK_FALSE(assets.Find(id));
}

TEST_CASE_METHOD(UsedFiles, "ReadImports gives every asset the database has as added first, and a patch isn't an import", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const MaterialID material = assets.Database().Find<Material>("used.mat");
    REQUIRE(assets.Load(material));

    AssetChangeReader<Material> imports = assets.ReadImports<Material>();

    std::vector<AssetID> listed;
    for (const AssetInfo* info : assets.Database().List(TypeOf<Material>()))
        listed.push_back(info->Id);

    std::ranges::sort(listed, {}, [](AssetID id) { return id.Bytes; });

    const AssetChanges<Material> first = imports.Take();
    CHECK(std::vector<AssetID>(first.Added.begin(), first.Added.end()) == listed);

    REQUIRE(assets.Patch(material, [](Material& edited) { edited.Settings.Cull = CullMode::None; }));

    const AssetChanges<Material> next = imports.Take();
    CHECK(next.Added.empty());
    CHECK(next.Changed.empty());
    CHECK(next.Removed.empty());
}

TEST_CASE_METHOD(UsedFiles, "An import that fails isn't reported to the readers of imports", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    AssetChangeReader<Texture> imports = assets.ReadImports<Texture>();
    std::ignore = imports.Take();

    Touch(Temp.Write("image.bmp", "not an image"));

    const LogCounter errors(LogLevel::Error, "Failed to load image.bmp");
    std::ignore = assets.Refresh();
    CHECK(errors.Count() == 1);

    const AssetChanges<Texture> changes = imports.Take();
    CHECK(changes.Added.empty());
    CHECK(changes.Changed.empty());
    CHECK(changes.Removed.empty());
}

TEST_CASE_METHOD(UsedFiles, "Saving to a file that can't be written leaves the asset as it was", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const MaterialID id = assets.Database().Find<Material>("used.mat");
    REQUIRE(assets.Load(id));

    AssetChangeReader<Material> changes = assets.ReadChanges<Material>();
    std::ignore = changes.Take();

    // A folder where the file is written first
    fs::create_directory(Temp.Path() / "used.mat.saving");

    const LogCounter errors(LogLevel::Error, "Can't write");
    CHECK_FALSE(assets.Save(id, [](Material& material) { material.Settings.Cull = CullMode::None; }));

    CHECK(errors.Count() == 1);
    CHECK(assets.Get(id).Settings.Cull == CullMode::Back);
    CHECK(changes.Take().Changed.empty());
}

TEST_CASE_METHOD(UsedFiles, "What a value refers to is walked once, for loading and for counting", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const AssetDatabase& database = assets.Database();

    const SceneID level = database.Find<SceneAsset>("level.scene");
    REQUIRE(assets.Load(level));

    // Not loaded as a part of the scene's, so the value is what it was written as
    std::vector<AssetID> referred;
    assets.ForEachReference(ConstAnyPtr(&assets.Get(level)), [&](AssetID id) { referred.push_back(id); });
    CHECK(Contains(referred, AssetID(database.Find<Mesh>("used.obj"))));
    CHECK(Contains(referred, AssetID(database.Find<Material>("used.mat"))));
    CHECK_FALSE(Contains(referred, AssetID(database.Find<Material>("unused.mat"))));

    ProjectRuntime otherRuntime(GetEngineResources(), Temp.Path());
    AssetManager& other = otherRuntime.Assets();

    // Loading what a value refers to is loading each, and what they refer to
    other.LoadReferences(ConstAnyPtr(&assets.Get(level)));
    CHECK(other.Find(other.Database().Find<Mesh>("used.obj")));
    CHECK(other.Find(other.Database().Find<Texture>("image.bmp")));
    CHECK_FALSE(other.Find(other.Database().Find<Mesh>("unused.obj")));
}

namespace
{
    // Writes down what it is told, with what the asset was at the time
    struct RecordingObserver final : AssetObserver
    {
        explicit RecordingObserver(const AssetManager& assets) : Assets(assets) {}

        void BeforePatch(AssetID asset) override
        {
            Patched.push_back(asset);
            Cull = Assets.Find(Assets.As<Material>(asset))->Settings.Cull;
        }

        void BeforePatchSettings(AssetID source) override
        {
            Applied.push_back(source);
            FlipY = Assets.FindSettings<TextureImporter>(source)->FlipY;
        }

        const AssetManager& Assets;
        std::vector<AssetID> Patched;
        std::vector<AssetID> Applied;
        CullMode Cull = CullMode::None;
        bool FlipY = false;
    };
}

TEST_CASE_METHOD(UsedFiles, "The observer is told of each patch before it runs, and of nothing else", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MaterialID material = assets.Database().Find<Material>("used.mat");
    const AssetID image = assets.Database().FindId("image.bmp");
    const AssetID engine = engine_materials::Default(assets.Database());

    RecordingObserver observer(assets);
    assets.SetObserver(&observer);

    SECTION("A patch is told once, and the observer sees the value from before")
    {
        bool sawOld = false;
        REQUIRE(assets.Patch(material, [&](Material& asset) { sawOld = observer.Cull == CullMode::Back && asset.Settings.Cull == CullMode::Back; asset.Settings.Cull = CullMode::None; }));

        CHECK(sawOld);
        CHECK(observer.Patched == std::vector<AssetID>{ material });
        CHECK(observer.Applied.empty());
    }

    SECTION("Applying settings is told once, with the settings from before")
    {
        REQUIRE(assets.PatchSettings<TextureImporter>(image, [](TextureImporter& settings) { settings.FlipY = true; }));

        CHECK_FALSE(observer.FlipY);
        CHECK(observer.Applied == std::vector<AssetID>{ image });
        CHECK(observer.Patched.empty());
    }

    SECTION("A refused patch, an import, a reimport, a revert and a save tell no one")
    {
        CHECK_FALSE(assets.Patch(AssetID(engine), [](MutAnyPtr) {}));
        CHECK_FALSE(assets.Patch(image, [](MutAnyPtr) {}));
        CHECK_FALSE(assets.PatchSettings(AssetID(material), [](MutAnyPtr) {}));

        CHECK(assets.Reimport(material));
        CHECK(assets.Revert(image));
        CHECK(assets.Save(material));
        CHECK(assets.Save(material, [](Material& saved) { saved.Settings.Cull = CullMode::Front; }));

        const SceneID level = assets.Database().Find<SceneAsset>("level.scene");
        CHECK(assets.Save(level, [](SceneAsset&) {}));

        CHECK(observer.Patched.empty());
        CHECK(observer.Applied.empty());
    }

    assets.SetObserver(nullptr);
}

TEST_CASE_METHOD(UsedFiles, "A mesh that is new to the project has its sub-assets known when it is found", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    Temp.Write("thing.obj", "mtllib thing.mtl\nusemtl Paint\nv 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n");
    Temp.Write("thing.mtl", "newmtl Paint\nKd 1 0 0\n");

    assets.Refresh();

    const MeshID mesh = assets.Database().Find<Mesh>("thing.obj");
    REQUIRE(mesh);

    const AssetInfo* info = assets.Database().GetInfo(mesh);
    REQUIRE(info);
    REQUIRE(info->Outputs.size() == 1);
    CHECK(assets.Database().GetInfo(assets.Database().Output(mesh, "Paint")));

    // What else was found isn't imported
    CHECK_FALSE(assets.Find(assets.Database().Find<Mesh>("unused.obj")));
}

TEST_CASE_METHOD(UsedFiles, "Importing again only goes for what was imported", "[assets]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const MaterialID used = assets.Database().Find<Material>("used.mat");
    const MaterialID unused = assets.Database().Find<Material>("unused.mat");
    REQUIRE(assets.Load(used));

    Temp.Write("used.mat", kValidMaterial);
    Touch(Temp.Path() / "used.mat");
    Temp.Write("unused.mat", R"({ "shader": "engine/shaders/S_Unlit.hlsl" })");
    Touch(Temp.Path() / "unused.mat");

    const std::vector<AssetID> changed = assets.ReimportChanged();

    CHECK(Contains(changed, AssetID(used)));
    CHECK_FALSE(Contains(changed, AssetID(unused)));
    CHECK_FALSE(assets.Find(unused));
}
