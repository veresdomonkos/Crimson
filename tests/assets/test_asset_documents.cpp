#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/asset_references.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene_asset.hpp>

#include <crimson/types/type_builder.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "support/asset_loading.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace
{
    constexpr std::string_view kTriangleObj = "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n";
    constexpr std::string_view kLit = "engine/shaders/S_Lit.hlsl";

    // What the walk of a document gave to its visitor
    struct Visit
    {
        std::string Type;
        std::string Place;
        nlohmann::ordered_json Ref;
    };

    // Components of the test's own, with the references the scene walk has to find: one in a component of its own, and
    // one among the fields of the node itself, like a transform's
    struct Prop
    {
        MeshID Mesh;
        std::vector<MaterialID> Materials;
    };

    void Describe(ComponentBuilder<Prop>& prop)
    {
        prop.Named("prop", "Prop").Field("mesh", &Prop::Mesh).Field("materials", &Prop::Materials);
    }

    struct NodeLook
    {
        TextureID Image;
    };

    void Describe(ComponentBuilder<NodeLook>& nodeLook) { nodeLook.Named("look", "Look").InlineInFile().NotAddable().Field("image", &NodeLook::Image); }

    struct Fixture
    {
        TempFolder Temp;

        template <typename T>
        static std::vector<Visit> Visits(const AssetManager& assets, nlohmann::ordered_json& file)
        {
            std::vector<Visit> visits;

            documents::WalkReferences(TypeOf<T>(), file, assets.Types(), [&](nlohmann::ordered_json& ref, const TypeInfo& type, std::string_view place)
            {
                visits.push_back({ type.Name, std::string(place), ref });
                return false;
            });

            return visits;
        }

        // A scene file's text, with the ids its entities need
        static std::string SceneWith(std::string_view entities)
        {
            return R"({ "version": 1, "entities": [ )" + std::string(entities) + " ] }";
        }
    };

    // The JSON of a value as its type's fields write it, and the value as they read it
    template <typename T>
    nlohmann::ordered_json ToJson(const AssetManager& assets, const T& value)
    {
        return documents::Write(&value, assets.Database());
    }

    template <typename T>
    std::optional<T> ReadJson(const AssetManager& assets, const nlohmann::ordered_json& file, std::string_view name)
    {
        T value{};

        if (!documents::Read(file, &value, assets.Database(), name))
            return std::nullopt;

        return value;
    }

    nlohmann::ordered_json Parsed(std::string_view text)
    {
        return nlohmann::ordered_json::parse(text);
    }

    std::string ReadFileText(const std::filesystem::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }
}

TEST_CASE_METHOD(Fixture, "The material walk visits the shader and each texture, and nothing else", "[asset documents]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    nlohmann::ordered_json file = Parsed(R"({
        "shader": "engine/shaders/S_Lit.hlsl",
        "floats": { "Roughness": 0.5 },
        "vectors": { "Color": [1, 0, 0, 1] },
        "textures": { "ColorMap": "image.bmp", "NormalMap": { "path": "other.bmp" } }
    })");

    const std::vector<Visit> visits = Visits<Material>(assets, file);
    REQUIRE(visits.size() == 3);

    CHECK(visits[0].Type == "Shader");
    CHECK(visits[0].Place.empty());
    CHECK(visits[0].Ref == "engine/shaders/S_Lit.hlsl");

    CHECK(visits[1].Type == "Texture");
    CHECK(visits[1].Place == "ColorMap");
    CHECK(visits[1].Ref == "image.bmp");

    CHECK(visits[2].Type == "Texture");
    CHECK(visits[2].Place == "NormalMap");

    SECTION("Without them it visits nothing")
    {
        nlohmann::ordered_json bare = Parsed(R"({ "renderMode": "opaque", "textures": [ "image.bmp" ] })");
        CHECK(Visits<Material>(assets, bare).empty());
    }

    SECTION("It says whether a visit changed anything")
    {
        CHECK_FALSE(documents::WalkReferences(TypeOf<Material>(), file, assets.Types(), [](nlohmann::ordered_json&, const TypeInfo&, std::string_view) { return false; }));
        CHECK(documents::WalkReferences(TypeOf<Material>(), file, assets.Types(), [](nlohmann::ordered_json&, const TypeInfo& type, std::string_view) { return &type == &TypeOf<Shader>(); }));
    }
}

TEST_CASE_METHOD(Fixture, "The scene walk visits the asset fields of the registered components and every instance", "[asset documents]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    assetsRuntime.Types().Register<NodeLook>();
    assetsRuntime.Types().Register<Prop>();

    SECTION("In the node, its components, its instance and its children")
    {
        nlohmann::ordered_json file = Parsed(SceneWith(R"({
            "image": "look.bmp",
            "prop": { "mesh": "a.obj", "materials": [ "a.mat", "b.mat" ] },
            "unknown": { "mesh": "unknown.obj" },
            "instance": "crate.scene",
            "children": [ { "prop": { "mesh": "child.obj" } } ]
        })"));

        const std::vector<Visit> visits = Visits<SceneAsset>(assets, file);
        REQUIRE(visits.size() == 6);

        const std::vector<std::pair<std::string, nlohmann::ordered_json>> expected = {
            { "Texture", "look.bmp" }, { "Mesh", "a.obj" }, { "Material", "a.mat" },
            { "Material", "b.mat" }, { "Scene", "crate.scene" }, { "Mesh", "child.obj" } };

        // A component that isn't registered is left out, as its fields can't be told from other values
        for (size_t i = 0; i < expected.size(); ++i)
        {
            CHECK(visits[i].Type == expected[i].first);
            CHECK(visits[i].Ref == expected[i].second);
            CHECK(visits[i].Place.empty());
        }
    }

    SECTION("Not in what isn't an array")
    {
        nlohmann::ordered_json notList = Parsed(SceneWith(R"({ "prop": { "materials": "a.mat" } })"));
        CHECK(Visits<SceneAsset>(assets, notList).empty());

        nlohmann::ordered_json notEntities = Parsed(R"({ "entities": { "prop": { "mesh": "a.obj" } } })");
        CHECK(Visits<SceneAsset>(assets, notEntities).empty());

        nlohmann::ordered_json notChildren = Parsed(SceneWith(R"({ "children": { "prop": { "mesh": "a.obj" } } })"));
        CHECK(Visits<SceneAsset>(assets, notChildren).empty());
    }
}

TEST_CASE_METHOD(Fixture, "Reading a document reads each reference to the asset it names", "[asset documents]")
{
    Temp.Write("image.bmp", "");
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const AssetDatabase& database = assets.Database();

    SECTION("By path alone, or by id and path")
    {
        const auto byPath = assets.ParseAsset<Material>(R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp" } })", "test.mat");
        REQUIRE(byPath);
        CHECK(byPath->Shader == database.Find<Shader>(kLit));
        CHECK(byPath->Textures.at("ColorMap") == database.Find<Texture>("image.bmp"));

        const auto byId = assets.ParseAsset<Material>(assets.WriteAsset<Material>(*byPath), "test.mat");
        REQUIRE(byId);
        CHECK(*byId == *byPath);
    }

    SECTION("An asset of another type than the slot's is dropped")
    {
        const LogCounter warnings(LogLevel::Warn, "isn't a Texture");
        const auto data = assets.ParseAsset<Material>(R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "engine/materials/M_Default.mat" } })", "test.mat");

        REQUIRE(data);
        CHECK(data->Textures.empty());
        CHECK(warnings.Count() == 1);
    }

    SECTION("A path alone to a file that isn't there is kept as the type the field expected")
    {
        const LogCounter warnings(LogLevel::Warn, "test.mat NormalMap: gone.bmp is missing");
        const auto data = assets.ParseAsset<Material>(R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "NormalMap": "gone.bmp" } })", "test.mat");

        // A texture's warning names its slot, the shader's has none to name
        CHECK(warnings.Count() == 1);

        REQUIRE(data);
        const TextureID gone = data->Textures.at("NormalMap");
        REQUIRE(gone);
        CHECK(database.IsMissing(gone));
        REQUIRE(database.GetMissing(gone));
        CHECK(database.GetMissing(gone)->Type == &TypeOf<Texture>());
        CHECK(database.GetMissing(gone)->Path == "gone.bmp");
    }
}

TEST_CASE_METHOD(Fixture, "UpdateMoved points only the references to moved paths at where they are now", "[asset documents]")
{
    Temp.Write("new.bmp", "");
    Temp.Write("keep.bmp", "");
    Temp.Write("elsewhere.bmp", "");
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const AssetDatabase& database = assets.Database();

    const AssetID moved = database.FindId("new.bmp");
    const AssetID elsewhere = database.FindId("elsewhere.bmp");
    REQUIRE(moved);
    REQUIRE(elsewhere);

    const std::unordered_map<std::string, AssetID> movedPaths = { { "old.bmp", moved } };
    const TypeInfo& type = TypeOf<Material>();

    nlohmann::ordered_json material = Parsed(R"({
        "shader": "engine/shaders/S_Lit.hlsl",
        "renderMode": "opaque",
        "vectors": { "Color": [ 1, 0, 0, 1 ] },
        "textures": { "ColorMap": "old.bmp", "NormalMap": "keep.bmp" }
    })");
    const std::string text = material.dump(2) + "\n";

    SECTION("What named the old path names the asset by id and path, and the rest of the text stays")
    {
        const auto updated = asset_references::UpdateMoved(type, text, movedPaths, database);
        REQUIRE(updated);

        material["textures"]["ColorMap"] = asset_references::Write(database, moved);
        CHECK(Parsed(*updated) == material);
        CHECK(Parsed(*updated)["textures"]["ColorMap"]["path"] == "new.bmp");

        // Nothing is left that moved
        CHECK_FALSE(asset_references::UpdateMoved(type, *updated, movedPaths, database));
    }

    SECTION("A reference whose id names another asset was about something else that used to be there")
    {
        material["textures"]["ColorMap"] = { { "guid", elsewhere.ToString() }, { "path", "old.bmp" } };
        CHECK_FALSE(asset_references::UpdateMoved(type, material.dump(2), movedPaths, database));
    }

    SECTION("Nothing moved, nothing to change")
    {
        const std::unordered_map<std::string, AssetID> other = { { "never.bmp", moved } };
        CHECK_FALSE(asset_references::UpdateMoved(type, text, other, database));
    }

    SECTION("Text that isn't an object")
    {
        CHECK_FALSE(asset_references::UpdateMoved(type, "{ not json", movedPaths, database));
        CHECK_FALSE(asset_references::UpdateMoved(type, R"([ "old.bmp" ])", movedPaths, database));
    }

    SECTION("A scene keeps its lists of numbers on one line")
    {
        const std::string scene = R"({
  "version": 1,
  "entities": [
    {
      "id": "00000000-0000-4000-8000-0000000000a1",
      "instance": "old.scene",
      "position": [1, 2, 3]
    }
  ]
})";

        Temp.Write("new.scene", SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000a2" })"));
        assets.Refresh();

        const AssetID target = database.FindId("new.scene");
        REQUIRE(target);

        const auto updated = asset_references::UpdateMoved(TypeOf<SceneAsset>(), scene, { { "old.scene", target } }, database);
        REQUIRE(updated);
        CHECK(updated->find("\"position\": [1, 2, 3]") != std::string::npos);
        CHECK(updated->find("old.scene") == std::string::npos);
    }
}

TEST_CASE_METHOD(Fixture, "What moved is followed in a scene's components, instances and children, and gets its guid in all of them", "[asset documents]")
{
    Temp.Write("new.obj", kTriangleObj);
    Temp.Write("new.scene", SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000a1" })"));
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    const AssetDatabase& database = assetsRuntime.Assets().Database();
    assetsRuntime.Types().Register<Prop>();

    const AssetID mesh = database.FindId("new.obj");
    const AssetID scene = database.FindId("new.scene");
    REQUIRE(mesh);
    REQUIRE(scene);

    const auto sceneOf = [](std::string_view meshPath, std::string_view scenePath)
    {
        return SceneWith(std::format(R"({{
            "id": "00000000-0000-4000-8000-0000000000b1",
            "prop": {{ "mesh": "{0}" }},
            "children": [ {{
                "id": "00000000-0000-4000-8000-0000000000b2",
                "instance": "{1}",
                "children": [ {{ "id": "00000000-0000-4000-8000-0000000000b3", "prop": {{ "mesh": "{0}" }} }} ]
            }} ]
        }})", meshPath, scenePath));
    };

    const auto check = [&](const std::optional<std::string>& text)
    {
        REQUIRE(text);
        const nlohmann::ordered_json file = Parsed(*text);
        const nlohmann::ordered_json& entity = file.at("entities")[0];
        const nlohmann::ordered_json& child = entity.at("children")[0];

        CHECK(entity.at("prop").at("mesh") == asset_references::Write(database, mesh));
        CHECK(child.at("instance") == asset_references::Write(database, scene));
        CHECK(child.at("children")[0].at("prop").at("mesh") == asset_references::Write(database, mesh));
    };

    check(asset_references::UpdateMoved(TypeOf<SceneAsset>(), sceneOf("old.obj", "old.scene"), { { "old.obj", mesh }, { "old.scene", scene } }, database));
    check(asset_references::FillMissing(TypeOf<SceneAsset>(), sceneOf("new.obj", "new.scene"), database, "test.scene"));
}

TEST_CASE_METHOD(Fixture, "FillMissing gives entities their ids and references their guids in one pass", "[asset documents]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000a1", "name": "Crate" })"));
    Temp.Write("thing.obj", kTriangleObj);
    Temp.Write("image.bmp", "");
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const AssetDatabase& database = assets.Database();

    SECTION("A scene")
    {
        const TypeInfo& type = TypeOf<SceneAsset>();
        const std::string text = SceneWith(R"({ "name": "A", "meshRenderer": { "mesh": "thing.obj" }, "children": [ { "name": "B", "instance": "crate.scene" } ] })");

        const auto filled = asset_references::FillMissing(type, text, database, "test.scene");
        REQUIRE(filled);

        const nlohmann::ordered_json j = Parsed(*filled);
        const nlohmann::ordered_json& entity = j.at("entities")[0];
        const nlohmann::ordered_json& child = entity.at("children")[0];

        CHECK(AssetID::FromString(entity.at("id").get<std::string>()));
        CHECK(AssetID::FromString(child.at("id").get<std::string>()));
        CHECK(entity.at("meshRenderer").at("mesh") == asset_references::Write(database, database.FindId("thing.obj")));
        CHECK(child.at("instance") == asset_references::Write(database, database.FindId("crate.scene")));

        SECTION("When nothing is missing it gives nothing")
        {
            CHECK_FALSE(asset_references::FillMissing(type, *filled, database, "test.scene"));
        }

        SECTION("When only a guid is")
        {
            CHECK(asset_references::FillMissing(type, SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000b1", "meshRenderer": { "mesh": "thing.obj" } })"), database, "test.scene"));
        }

        SECTION("When only an id is")
        {
            CHECK(asset_references::FillMissing(type, SceneWith(R"({ "name": "A" })"), database, "test.scene"));
        }
    }

    SECTION("A material gets guids and no ids")
    {
        const TypeInfo& type = TypeOf<Material>();
        const std::string text = R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp" } })";

        const LogCounter warnings(LogLevel::Warn, "");
        const auto filled = asset_references::FillMissing(type, text, database, "test.mat");
        REQUIRE(filled);
        CHECK(warnings.Count() == 0);

        const nlohmann::ordered_json j = Parsed(*filled);
        CHECK(j.at("shader") == asset_references::Write(database, database.FindId(kLit)));
        CHECK(j.at("textures").at("ColorMap") == asset_references::Write(database, database.FindId("image.bmp")));
        CHECK_FALSE(j.contains("id"));

        CHECK_FALSE(asset_references::FillMissing(type, *filled, database, "test.mat"));
    }

    SECTION("A stale guid warns with the slot it is in")
    {
        const std::string text = R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": { "guid": ")" + AssetID::Generate().ToString() + R"(", "path": "image.bmp" } } })";

        const LogCounter warnings(LogLevel::Warn, "test.mat ColorMap: stale guid");
        CHECK(asset_references::FillMissing(TypeOf<Material>(), text, database, "test.mat"));
        CHECK(warnings.Count() == 1);
    }

    SECTION("Text that isn't an object gives nothing")
    {
        CHECK_FALSE(asset_references::FillMissing(TypeOf<Material>(), "{ not json", database, "test.mat"));
        CHECK_FALSE(asset_references::FillMissing(TypeOf<SceneAsset>(), "[]", database, "test.scene"));
    }
}

TEST_CASE_METHOD(Fixture, "A document is written with references that have their id and path", "[asset documents]")
{
    Temp.Write("image.bmp", "");
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const AssetDatabase& database = assets.Database();

    const AssetID shader = database.FindId(kLit);
    const AssetID image = database.FindId("image.bmp");
    REQUIRE(shader);
    REQUIRE(image);

    Material material;
    material.Shader = database.Find<Shader>(kLit);
    material.Textures["ColorMap"] = database.Find<Texture>("image.bmp");

    const nlohmann::ordered_json written = ToJson<Material>(assets, material);

    // The guid first, as the files always had it
    CHECK(written.at("shader") == asset_references::Write(database, shader));
    CHECK(written.at("shader").dump() == R"({"guid":")" + shader.ToString() + R"(","path":"engine/shaders/S_Lit.hlsl"})");
    CHECK(written.at("textures").at("ColorMap") == asset_references::Write(database, image));

    SECTION("No asset is null")
    {
        CHECK(ToJson<Material>(assets, Material{}).at("shader").is_null());
    }

    SECTION("An id that is nowhere is nothing")
    {
        Material unknown;
        unknown.Shader = ShaderID{};

        CHECK(ToJson<Material>(assets, unknown).at("shader").is_null());
    }

    SECTION("One that is missing is written back as it was read")
    {
        const auto gone = assets.ParseAsset<Material>(R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "gone.bmp" } })", "test.mat");
        REQUIRE(gone);

        CHECK(ToJson<Material>(assets, *gone).at("textures").at("ColorMap") == "gone.bmp");
    }
}

TEST_CASE_METHOD(Fixture, "A document writes what it reads back", "[asset documents]")
{
    Temp.Write("image.bmp", "");
    Temp.Write("thing.obj", kTriangleObj);
    Temp.Write("thing.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const AssetDatabase& database = assets.Database();

    SECTION("A material")
    {
        Material data;
        data.Shader = database.Find<Shader>(kLit);
        data.RenderMode = MaterialRenderMode::Cutout;
        data.Cull = CullMode::None;
        data.Floats["Single"] = 0.5f;
        data.Vectors["Color"] = { 0.25f, 0.5f, 0.75f, 1.0f };
        data.Textures["ColorMap"] = database.Find<Texture>("image.bmp");

        const std::string text = assets.WriteAsset<Material>(data);
        CHECK(assets.ParseAsset<Material>(text, "test.mat") == data);

        // The references have their path too
        CHECK(Parsed(text).at("shader") == asset_references::Write(database, database.FindId(kLit)));
        CHECK(Parsed(text).at("textures").at("ColorMap") == asset_references::Write(database, database.FindId("image.bmp")));

        // The same dump as a scene's, which keeps the numbers of a vector together
        CHECK(text.find("\"Color\": [0.25, 0.5, 0.75, 1.0]") != std::string::npos);
        CHECK(text.find("\"Single\": 0.5") != std::string::npos);
        CHECK(text.back() == '\n');
    }

    SECTION("A material's keys are in the order the file has had them")
    {
        const std::string text = assets.WriteAsset<Material>(materials::New(database));
        const nlohmann::ordered_json written = Parsed(text);

        std::vector<std::string> keys;
        for (const auto& [key, value] : written.items())
            keys.push_back(key);

        CHECK(keys == std::vector<std::string>{ "shader", "renderMode", "cull", "vectors" });
        CHECK(written.at("renderMode") == "opaque");
        CHECK(written.at("cull") == "back");
    }

    SECTION("A scene, whose lists of numbers stay on one line")
    {
        SceneAsset scene;
        const auto add = [&](std::string name, Entity parent = {}) { return scene.Entities.Create(std::move(name), EntityID::Generate(), parent); };
        const Entity parent = add("Parent");
        parent.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.5f, -2.25f, 3.1f); });
        add("Child", parent);

        const Entity mesh = add("Mesh");
        mesh.Emplace<MeshRendererComponent>();
        mesh.Patch<MeshRendererComponent>([&](MeshRendererComponent& renderer)
        {
            renderer.MeshAsset = database.Find<Mesh>("thing.obj");
            renderer.MaterialAssets = { database.Find<Material>("thing.mat") };
        });

        scene.Environment = { .Ambient = Color{ glm::vec3(0.2f) }, .Exposure = 1.5f, .ToneMapper = ToneMapper::None };
        const std::string text = assets.WriteAsset<SceneAsset>(scene);
        CHECK(text.find("\"position\": [1.5, -2.25, 3.1]") != std::string::npos);

        const std::optional<SceneAsset> parsed = assets.ParseAsset<SceneAsset>(text, "test.scene");
        REQUIRE(parsed);
        CHECK(assets.WriteAsset<SceneAsset>(*parsed) == text);

        // The mesh and its material are written with their paths
        CHECK(text.find("\"path\": \"thing.obj\"") != std::string::npos);
        CHECK(text.find("\"path\": \"thing.mat\"") != std::string::npos);

        // And the scene's own keys as they were: the settings under "environment", and the camera only when there is one
        const nlohmann::ordered_json written = Parsed(text);
        CHECK(written.at("version") == 1);
        CHECK(written.at("environment").at("toneMapper") == "none");
        CHECK(written.at("environment").at("exposure") == 1.5);
        CHECK_FALSE(written.contains("mainCamera"));
    }

    SECTION("Import settings are documents too")
    {
        const TextureImporter texture{ .Srgb = false, .GenerateMips = false, .FlipY = true };
        CHECK(ReadJson<TextureImporter>(assets, ToJson<TextureImporter>(assets, texture), "test") == texture);
        CHECK(ToJson<TextureImporter>(assets, texture) == nlohmann::ordered_json{ { "srgb", false }, { "generateMips", false }, { "flipY", true } });

        const ObjImporter mesh{ .FlipV = false };
        CHECK(ReadJson<ObjImporter>(assets, ToJson<ObjImporter>(assets, mesh), "test") == mesh);

        CHECK(ToJson<ShaderImporter>(assets, ShaderImporter{}) == nlohmann::ordered_json::object());
    }

    SECTION("A key that is not there has the default")
    {
        CHECK(ReadJson<TextureImporter>(assets, nlohmann::ordered_json{ { "flipY", true } }, "test") == TextureImporter{ .FlipY = true });
        CHECK(ReadJson<Material>(assets, nlohmann::ordered_json::object(), "test") == Material{});

        const auto scene = ReadJson<SceneAsset>(assets, nlohmann::ordered_json::object(), "test");
        REQUIRE(scene);
        CHECK(scene->Environment == SceneEnvironment{});
        CHECK_FALSE(scene->MainCamera);
        CHECK(scene->Entities.GetRoots().empty());
    }

    SECTION("A key that no field has is warned about, and what is around it is read")
    {
        const LogCounter unknown(LogLevel::Warn, "isn't known, and is lost when the file is saved");
        const LogCounter properties(LogLevel::Warn, "'old.mat': 'properties' isn't known");
        const LogCounter settings(LogLevel::Warn, "'old.mat': 'settings' isn't known");

        // As materials were once saved
        const auto material = assets.ParseAsset<Material>(R"({ "shader": "engine/shaders/S_Lit.hlsl", "properties": { "Single": 0.5 }, "settings": {}, "cull": "none" })", "old.mat");
        REQUIRE(material);
        CHECK(material->Shader == database.Find<Shader>(kLit));
        CHECK(material->Cull == CullMode::None);
        CHECK(properties.Count() == 1);
        CHECK(settings.Count() == 1);
        CHECK(unknown.Count() == 2);
    }

    SECTION("A scene's file has no key that is unknown, its entities included")
    {
        const LogCounter unknown(LogLevel::Warn, "isn't known, and is lost when the file is saved");

        SceneAsset scene;
        scene.MainCamera = scene.Entities.Create("Camera", EntityID::Generate(), Entity{}).Get<IdComponent>().Id;

        CHECK(assets.ParseAsset<SceneAsset>(assets.WriteAsset<SceneAsset>(scene), "test.scene"));
        CHECK(unknown.Count() == 0);
    }

    SECTION("An environment that isn't an object fails the scene")
    {
        const LogCounter errors(LogLevel::Error, "'environment' isn't an object");

        CHECK_FALSE(assets.ParseAsset<SceneAsset>(R"({ "version": 1, "environment": 3, "entities": [] })", "test.scene"));
        CHECK(errors.Count() == 1);
    }

    SECTION("Text that isn't an object reads as nothing, and says so once")
    {
        const LogCounter notJson(LogLevel::Error, "Invalid JSON in 'test'");
        const LogCounter notObject(LogLevel::Error, "'test': expected an object");

        CHECK_FALSE(assets.ParseAsset<Material>("{ not json", "test"));
        CHECK_FALSE(assets.ParseAsset<SceneAsset>("{ not json", "test"));
        CHECK(notJson.Count() == 2);

        CHECK_FALSE(assets.ParseAsset<Material>("[]", "test"));
        CHECK_FALSE(assets.ParseAsset<SceneAsset>("5", "test"));
        CHECK(notObject.Count() == 2);
    }

    SECTION("A scene without a version is read, and one of a newer version isn't")
    {
        const LogCounter errors(LogLevel::Error, "reads up to");

        CHECK(assets.ParseAsset<SceneAsset>(R"({})", "test"));
        CHECK_FALSE(assets.ParseAsset<SceneAsset>(R"({ "version": 999 })", "test"));
        CHECK(errors.Count() == 1);
    }
}

TEST_CASE_METHOD(Fixture, "A new file holds what its kind starts as", "[asset documents]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const AssetDatabase& database = assets.Database();

    SECTION("A material is on the lit shader, with a white color")
    {
        const Material material = materials::New(database);
        CHECK(material.Shader == database.Find<Shader>(kLit));
        CHECK(material.Vectors.at("Color") == glm::vec4(1.0f, 1.0f, 1.0f, 1.0f));
        CHECK(material.Textures.empty());

        const MaterialID made = assets.Create<Material>("new.mat", material);
        REQUIRE(made);
        CHECK(Parsed(ReadFileText(Temp.Path() / "new.mat")).at("shader") == asset_references::Write(database, database.FindId(kLit)));
    }

    SECTION("A scene is the engine's template, with ids of its own each time")
    {
        const SceneID templateId = database.Find<SceneAsset>("engine/scenes/internal/SC_NewScene.scene");
        REQUIRE(templateId);

        const auto one = scene_files::New(assets);
        const auto two = scene_files::New(assets);
        REQUIRE(one);
        REQUIRE(two);

        // It is read from its file, so it stays as unloaded as it was
        CHECK_FALSE(assets.Find(templateId));

        REQUIRE(one->Entities.GetRoots().size() == 1);
        REQUIRE(two->Entities.GetRoots().size() == 1);

        const auto idOf = [](const SceneAsset& scene) { return scene.Entities.Get<IdComponent>(scene.Entities.GetRoots()[0]).Id; };
        const auto nameOf = [](const SceneAsset& scene) { return scene.Entities.Get<NameComponent>(scene.Entities.GetRoots()[0]).Name; };

        CHECK(idOf(*one));
        CHECK(idOf(*two));
        CHECK(idOf(*one) != idOf(*two));
        CHECK(nameOf(*one) == nameOf(*two));
    }

    SECTION("A shader is the new shader source")
    {
        CHECK_FALSE(shaders::kNewSource.empty());
        CHECK(shaders::kNewSource.find("VSMain") != std::string_view::npos);
    }
}

TEST_CASE_METHOD(Fixture, "A kind with fields has them in the documents, and one without has none", "[asset documents]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    const AssetDatabase& database = assets.Database();

    CHECK(TypeOf<TextureImporter>().Fields.size() == 3);
    CHECK(TypeOf<ObjImporter>().Fields.size() == 2);
    CHECK(TypeOf<ShaderImporter>().Fields.empty());
    CHECK(TypeOf<Material>().Fields.size() == 6);
    CHECK(TypeOf<SceneAsset>().Fields.size() == 3);

    // What the Inspector shows for an import setting
    const std::vector<FieldInfo>& texture = TypeOf<TextureImporter>().Fields;
    CHECK(texture[0].Key == "srgb");
    CHECK(texture[0].Hints.Label == "sRGB");
    CHECK_FALSE(texture[0].Hints.Tooltip.empty());

    // Each field's value can be made and copied
    for (const FieldInfo& field : texture)
        CHECK(field.Type->Object.Clone);
}
