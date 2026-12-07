#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/asset_manager/asset_references.hpp>
#include <crimson/asset_manager/formats/file_format.hpp>
#include <crimson/asset_manager/formats/material_format.hpp>
#include <crimson/asset_manager/formats/scene_format.hpp>
#include <crimson/asset_manager/importers/mesh_importer.hpp>
#include <crimson/asset_manager/importers/mesh_asset.hpp>
#include <crimson/asset_manager/importers/mesh_importer.hpp>
#include <crimson/asset_manager/importers/scene_asset.hpp>
#include <crimson/asset_manager/importers/shader_asset.hpp>
#include <crimson/asset_manager/importers/shader_importer.hpp>
#include <crimson/asset_manager/importers/texture_asset.hpp>
#include <crimson/asset_manager/importers/texture_importer.hpp>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/scene_serializer.hpp>

#include "support/fake_gpu.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::FakeGpuResourceManager;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace
{
    constexpr std::string_view kTriangleObj = "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n";
    constexpr std::string_view kLit = "engine/shaders/S_Lit.hlsl";

    // What the walk of a format gave to its visitor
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

    struct NodeLook
    {
        TextureID Image;
    };

    // Counts the walks, as one is what each operation is allowed
    class CountingWalk final : public ReferenceWalk
    {
    public:
        bool Walk(nlohmann::ordered_json& file, const RefVisitor& visit) const override
        {
            ++Walks;
            return visit(file.at("ref"), AssetType::Of<TextureAsset>(), "slot");
        }

        mutable int Walks = 0;
    };

    // A type that doesn't load, with nothing in its files
    struct NoteAsset
    {
        using Data = NoAssetData;

        static constexpr std::string_view Name = "Note";
        static constexpr std::array<AssetType, 0> Uses{};
    };

    struct OtherAsset
    {
        using Data = NoAssetData;

        static constexpr std::string_view Name = "Other";
        static constexpr std::array<AssetType, 0> Uses{};
    };

    // A type made from a template of its own, as a scene is from the engine's, with one reference the new file keeps
    struct StampAsset
    {
        using Data = NoAssetData;

        static constexpr std::string_view Name = "Stamp";
        static constexpr std::array<AssetType, 0> Uses{};
    };

    class StampFormat final : public AssetFormat, public ReferenceWalk
    {
    public:
        std::span<const std::string_view> Extensions() const override
        {
            static constexpr std::string_view exts[] = { ".stamp" };
            return exts;
        }

        nlohmann::json DefaultSettings() const override { return nlohmann::json::object(); }
        std::string_view NewFileTemplate() const override { return "template.stamp"; }

        // Writes the template's reference bare, as a format's ToJson does
        std::optional<std::string> NewFile(const nlohmann::ordered_json& templateFile, const ResolvedRefs& refs) const override
        {
            return Dump({ { "image", asset_references::Bare(refs.At(templateFile.at("image"))) } });
        }

        const ReferenceWalk* References() const override { return this; }

        bool Walk(nlohmann::ordered_json& file, const RefVisitor& visit) const override
        {
            const auto image = file.find("image");
            return image != file.end() && visit(*image, AssetType::Of<TextureAsset>(), std::string_view());
        }
    };

    struct Fixture
    {
        TempFolder Temp;
        FakeGpuResourceManager Gpu;

        template <typename T>
        static const ReferenceWalk& WalkOf(const AssetManager& assets)
        {
            const AssetFormat* format = assets.Formats().Find(AssetType::Of<T>());
            REQUIRE(format);
            REQUIRE(format->References());
            return *format->References();
        }

        static std::vector<Visit> Visits(const ReferenceWalk& walk, nlohmann::ordered_json& file)
        {
            std::vector<Visit> visits;

            walk.Walk(file, [&](nlohmann::ordered_json& ref, AssetType type, std::string_view place)
            {
                visits.push_back({ std::string(type.Name()), std::string(place), ref });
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

    nlohmann::ordered_json Parsed(std::string_view text)
    {
        return nlohmann::ordered_json::parse(text);
    }
}

TEST_CASE_METHOD(Fixture, "The material walk visits the shader and each texture, and nothing else", "[asset formats]")
{
    AssetManager assets(Gpu, Temp.Path());
    const ReferenceWalk& walk = WalkOf<MaterialAsset>(assets);

    nlohmann::ordered_json file = Parsed(R"({
        "shader": "engine/shaders/S_Lit.hlsl",
        "properties": { "Path": "image.bmp", "Color": [1, 0, 0, 1] },
        "textures": { "ColorMap": "image.bmp", "NormalMap": { "path": "other.bmp" } }
    })");

    const std::vector<Visit> visits = Visits(walk, file);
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
        CHECK(Visits(walk, bare).empty());
    }

    SECTION("It says whether a visit changed anything")
    {
        CHECK_FALSE(walk.Walk(file, [](nlohmann::ordered_json&, AssetType, std::string_view) { return false; }));
        CHECK(walk.Walk(file, [](nlohmann::ordered_json&, AssetType type, std::string_view) { return type.Is<ShaderAsset>(); }));
    }
}

TEST_CASE_METHOD(Fixture, "The scene walk visits the asset fields of the registered components and every instance", "[asset formats]")
{
    AssetManager assets(Gpu, Temp.Path());
    assets.Components().Register<NodeLook>("look", "Look").PartOfNode().Asset("image", "Image", &NodeLook::Image);
    assets.Components().Register<Prop>("prop", "Prop").Asset("mesh", "Mesh", &Prop::Mesh).AssetList("materials", "Materials", &Prop::Materials);

    const ReferenceWalk& walk = WalkOf<SceneAsset>(assets);

    SECTION("In the node, its components, its instance and its children")
    {
        nlohmann::ordered_json file = Parsed(SceneWith(R"({
            "image": "look.bmp",
            "prop": { "mesh": "a.obj", "materials": [ "a.mat", "b.mat" ] },
            "unknown": { "mesh": "unknown.obj" },
            "instance": "crate.scene",
            "children": [ { "prop": { "mesh": "child.obj" } } ]
        })"));

        const std::vector<Visit> visits = Visits(walk, file);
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
        CHECK(Visits(walk, notList).empty());

        nlohmann::ordered_json notEntities = Parsed(R"({ "entities": { "prop": { "mesh": "a.obj" } } })");
        CHECK(Visits(walk, notEntities).empty());

        nlohmann::ordered_json notChildren = Parsed(SceneWith(R"({ "children": { "prop": { "mesh": "a.obj" } } })"));
        CHECK(Visits(walk, notChildren).empty());
    }
}

TEST_CASE_METHOD(Fixture, "Resolve reads each reference the walk visits, once", "[asset formats]")
{
    Temp.Write("image.bmp", "");
    AssetManager assets(Gpu, Temp.Path());
    const AssetDatabase& database = assets.Database();

    SECTION("Once")
    {
        const CountingWalk walk;
        nlohmann::ordered_json file = Parsed(R"({ "ref": "image.bmp" })");

        const ResolvedRefs refs = asset_references::Resolve(walk, file, database, "test.thing");
        CHECK(walk.Walks == 1);
        CHECK(refs.At<TextureAsset>(file.at("ref")) == database.Find<TextureAsset>("image.bmp"));
    }

    SECTION("Each to the asset it names, found by where it is")
    {
        nlohmann::ordered_json file = Parsed(R"({
            "shader": "engine/shaders/S_Lit.hlsl",
            "textures": { "ColorMap": "image.bmp" },
            "renderMode": "opaque"
        })");

        const ResolvedRefs refs = asset_references::Resolve(WalkOf<MaterialAsset>(assets), file, database, "test.mat");

        CHECK(refs.At<ShaderAsset>(file.at("shader")) == database.Find<ShaderAsset>(kLit));
        CHECK(refs.At<TextureAsset>(file.at("textures").at("ColorMap")) == database.Find<TextureAsset>("image.bmp"));

        // Of the wrong type it is nothing, and what the walk didn't visit isn't there
        CHECK_FALSE(refs.At<MeshAsset>(file.at("shader")));
        CHECK_FALSE(refs.At(file.at("renderMode")));
    }

    SECTION("A path alone to a file that isn't there is kept as the type the walk expected")
    {
        nlohmann::ordered_json file = Parsed(R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "NormalMap": "gone.bmp" } })");

        const LogCounter warnings(LogLevel::Warn, "test.mat NormalMap: gone.bmp is missing");
        const ResolvedRefs refs = asset_references::Resolve(WalkOf<MaterialAsset>(assets), file, database, "test.mat");

        // A texture's warning names its slot, the shader's has none to name
        CHECK(warnings.Count() == 1);

        const TextureID gone = refs.At<TextureAsset>(file.at("textures").at("NormalMap"));
        REQUIRE(gone);
        CHECK(database.IsMissing(gone));
        REQUIRE(database.GetMissing(gone));
        CHECK(database.GetMissing(gone)->Type.Is<TextureAsset>());
        CHECK(database.GetMissing(gone)->Path == "gone.bmp");
    }
}

TEST_CASE_METHOD(Fixture, "UpdateMoved points only the references to moved paths at where they are now", "[asset formats]")
{
    Temp.Write("new.bmp", "");
    Temp.Write("keep.bmp", "");
    Temp.Write("elsewhere.bmp", "");
    AssetManager assets(Gpu, Temp.Path());
    const AssetDatabase& database = assets.Database();

    const AssetID moved = database.FindId("new.bmp");
    const AssetID elsewhere = database.FindId("elsewhere.bmp");
    REQUIRE(moved);
    REQUIRE(elsewhere);

    const std::unordered_map<std::string, AssetID> movedPaths = { { "old.bmp", moved } };
    const ReferenceWalk& walk = WalkOf<MaterialAsset>(assets);

    nlohmann::ordered_json material = Parsed(R"({
        "shader": "engine/shaders/S_Lit.hlsl",
        "renderMode": "opaque",
        "properties": { "Color": [ 1, 0, 0, 1 ] },
        "textures": { "ColorMap": "old.bmp", "NormalMap": "keep.bmp" }
    })");
    const std::string text = material.dump(2) + "\n";

    SECTION("What named the old path names the asset by id and path, and the rest of the text stays")
    {
        const auto updated = asset_references::UpdateMoved(walk, text, movedPaths, database);
        REQUIRE(updated);

        material["textures"]["ColorMap"] = asset_references::Write(database, moved);
        CHECK(*updated == material.dump(2) + "\n");
        CHECK(Parsed(*updated)["textures"]["ColorMap"]["path"] == "new.bmp");

        // Nothing is left that moved
        CHECK_FALSE(asset_references::UpdateMoved(walk, *updated, movedPaths, database));
    }

    SECTION("A reference whose id names another asset was about something else that used to be there")
    {
        material["textures"]["ColorMap"] = { { "guid", elsewhere.ToString() }, { "path", "old.bmp" } };
        CHECK_FALSE(asset_references::UpdateMoved(walk, material.dump(2), movedPaths, database));
    }

    SECTION("Nothing moved, nothing to change")
    {
        const std::unordered_map<std::string, AssetID> other = { { "never.bmp", moved } };
        CHECK_FALSE(asset_references::UpdateMoved(walk, text, other, database));
    }

    SECTION("Text that isn't an object")
    {
        CHECK_FALSE(asset_references::UpdateMoved(walk, "{ not json", movedPaths, database));
        CHECK_FALSE(asset_references::UpdateMoved(walk, R"([ "old.bmp" ])", movedPaths, database));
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

        const auto updated = asset_references::UpdateMoved(WalkOf<SceneAsset>(assets), scene, { { "old.scene", target } }, database);
        REQUIRE(updated);
        CHECK(updated->find("\"position\": [1, 2, 3]") != std::string::npos);
        CHECK(updated->find("old.scene") == std::string::npos);
    }
}

TEST_CASE_METHOD(Fixture, "FillMissing gives entities their ids and references their guids in one pass", "[asset formats]")
{
    Temp.Write("crate.scene", SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000a1", "name": "Crate" })"));
    Temp.Write("thing.obj", kTriangleObj);
    Temp.Write("image.bmp", "");
    AssetManager assets(Gpu, Temp.Path());
    const AssetDatabase& database = assets.Database();

    SECTION("A scene")
    {
        const ReferenceWalk& walk = WalkOf<SceneAsset>(assets);
        const std::string text = SceneWith(R"({ "name": "A", "meshRenderer": { "mesh": "thing.obj" }, "children": [ { "name": "B", "instance": "crate.scene" } ] })");

        const auto filled = asset_references::FillMissing(walk, text, database, "test.scene");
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
            CHECK_FALSE(asset_references::FillMissing(walk, *filled, database, "test.scene"));
        }

        SECTION("When only a guid is")
        {
            CHECK(asset_references::FillMissing(walk, SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000b1", "meshRenderer": { "mesh": "thing.obj" } })"), database, "test.scene"));
        }

        SECTION("When only an id is")
        {
            CHECK(asset_references::FillMissing(walk, SceneWith(R"({ "name": "A" })"), database, "test.scene"));
        }
    }

    SECTION("A material gets guids and no ids")
    {
        const ReferenceWalk& walk = WalkOf<MaterialAsset>(assets);
        const std::string text = R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp" } })";

        const LogCounter warnings(LogLevel::Warn, "");
        const auto filled = asset_references::FillMissing(walk, text, database, "test.mat");
        REQUIRE(filled);
        CHECK(warnings.Count() == 0);

        const nlohmann::ordered_json j = Parsed(*filled);
        CHECK(j.at("shader") == asset_references::Write(database, database.FindId(kLit)));
        CHECK(j.at("textures").at("ColorMap") == asset_references::Write(database, database.FindId("image.bmp")));
        CHECK_FALSE(j.contains("id"));

        CHECK_FALSE(asset_references::FillMissing(walk, *filled, database, "test.mat"));
    }

    SECTION("A stale guid warns with the slot it is in")
    {
        const std::string text = R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": { "guid": ")" + AssetID::Generate().ToString() + R"(", "path": "image.bmp" } } })";

        const LogCounter warnings(LogLevel::Warn, "test.mat ColorMap: stale guid");
        CHECK(asset_references::FillMissing(WalkOf<MaterialAsset>(assets), text, database, "test.mat"));
        CHECK(warnings.Count() == 1);
    }

    SECTION("Text that isn't an object gives nothing")
    {
        CHECK_FALSE(asset_references::FillMissing(WalkOf<MaterialAsset>(assets), "{ not json", database, "test.mat"));
        CHECK_FALSE(asset_references::FillMissing(WalkOf<SceneAsset>(assets), "[]", database, "test.scene"));
    }
}

TEST_CASE_METHOD(Fixture, "A data format reads and writes only the ids it is given", "[asset formats]")
{
    Temp.Write("image.bmp", "");
    AssetManager assets(Gpu, Temp.Path());
    const AssetDatabase& database = assets.Database();

    const AssetID shader = database.FindId(kLit);
    const AssetID image = database.FindId("image.bmp");
    REQUIRE(shader);
    REQUIRE(image);

    nlohmann::ordered_json file = Parsed(R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp" } })");

    // No database in the format: what it finds in its references is what was resolved for it
    const MaterialFormat format;
    const ResolvedRefs refs = asset_references::Resolve(format, file, database, "test.mat");

    const std::optional<MaterialData> data = format.FromJson(file, refs, "test.mat");
    REQUIRE(data);
    CHECK(AssetID(data->Shader) == shader);
    CHECK(AssetID(data->Textures.at("ColorMap")) == image);

    // And what it writes names them by id alone, for the references to be completed around it
    const nlohmann::ordered_json written = format.ToJson(*data);
    CHECK(written.at("shader") == asset_references::Bare(shader));
    CHECK(written.at("textures").at("ColorMap") == asset_references::Bare(image));
    CHECK(written.at("shader") == nlohmann::ordered_json{ { "guid", shader.ToString() } });

    SECTION("An id that isn't a reference's type is nothing")
    {
        CHECK_FALSE(refs.At<MeshAsset>(file.at("shader")));
    }

    SECTION("No asset is null")
    {
        CHECK(asset_references::Bare(AssetID{}).is_null());
        CHECK(format.ToJson(MaterialData{}).at("shader").is_null());
    }
}

TEST_CASE_METHOD(Fixture, "Expand writes the bare references of a file with their paths, and nothing else", "[asset formats]")
{
    Temp.Write("image.bmp", "");
    AssetManager assets(Gpu, Temp.Path());
    const AssetDatabase& database = assets.Database();

    const AssetID shader = database.FindId(kLit);
    const AssetID image = database.FindId("image.bmp");
    REQUIRE(shader);
    REQUIRE(image);

    nlohmann::ordered_json file = Parsed(R"({ "shader": null, "properties": { "Path": "image.bmp" }, "textures": { "ColorMap": null, "Empty": null } })");
    file["shader"] = asset_references::Bare(shader);
    file["textures"]["ColorMap"] = asset_references::Bare(image);

    asset_references::Expand(WalkOf<MaterialAsset>(assets), file, database);

    // The guid first, as the files always had it
    CHECK(file.at("shader") == asset_references::Write(database, shader));
    CHECK(file.at("shader").dump() == R"({"guid":")" + shader.ToString() + R"(","path":"engine/shaders/S_Lit.hlsl"})");
    CHECK(file.at("textures").at("ColorMap") == asset_references::Write(database, image));

    // What isn't a bare reference is left as it is
    CHECK(file.at("textures").at("Empty").is_null());
    CHECK(file.at("properties").at("Path") == "image.bmp");

    SECTION("An id that is nowhere is nothing")
    {
        nlohmann::ordered_json unknown = Parsed(R"({ "shader": null })");
        unknown["shader"] = asset_references::Bare(AssetID::Generate());

        asset_references::Expand(WalkOf<MaterialAsset>(assets), unknown, database);
        CHECK(unknown.at("shader").is_null());
    }

    SECTION("One that is missing is written back as it was read")
    {
        nlohmann::ordered_json gone = Parsed(R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "gone.bmp" } })");
        const ResolvedRefs refs = asset_references::Resolve(WalkOf<MaterialAsset>(assets), gone, database, "test.mat");

        gone["textures"]["ColorMap"] = asset_references::Bare(refs.At(gone.at("textures").at("ColorMap")));
        asset_references::Expand(WalkOf<MaterialAsset>(assets), gone, database);
        CHECK(gone.at("textures").at("ColorMap") == "gone.bmp");
    }
}

TEST_CASE_METHOD(Fixture, "A format writes data that it reads back", "[asset formats]")
{
    Temp.Write("image.bmp", "");
    Temp.Write("thing.obj", kTriangleObj);
    Temp.Write("thing.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");
    AssetManager assets(Gpu, Temp.Path());
    const AssetDatabase& database = assets.Database();

    SECTION("A material")
    {
        MaterialData data;
        data.Shader = database.Find<ShaderAsset>(kLit);
        data.Settings = { .RenderMode = MaterialRenderMode::Cutout, .Cull = CullMode::None };
        data.Properties["Single"] = { 0.5f };
        data.Properties["Color"] = { 0.25f, 0.5f, 0.75f, 1.0f };
        data.Textures["ColorMap"] = database.Find<TextureAsset>("image.bmp");

        const std::string text = assets.Loader().Write<MaterialAsset>(data);
        CHECK(assets.Loader().Parse<MaterialAsset>(text, "test.mat") == data);

        // The references have their path too
        CHECK(Parsed(text).at("shader") == asset_references::Write(database, database.FindId(kLit)));
        CHECK(Parsed(text).at("textures").at("ColorMap") == asset_references::Write(database, database.FindId("image.bmp")));

        // The default dump, which has no use for keeping numbers together
        CHECK(text.find("[\n") != std::string::npos);
        CHECK(text.back() == '\n');
    }

    SECTION("A scene, whose lists of numbers stay on one line")
    {
        Scene scene;
        const Entity parent = scene.CreateEntity("Parent");
        parent.GetComponent<TransformComponent>().Position = glm::vec3(1.5f, -2.25f, 3.1f);
        scene.CreateEntity("Child", parent);

        const Entity mesh = scene.CreateEntity("Mesh");
        auto& renderer = mesh.AddComponent<MeshRendererComponent>();
        renderer.MeshAsset = database.Find<MeshAsset>("thing.obj");
        renderer.MaterialAssets = { database.Find<MaterialAsset>("thing.mat") };

        const SceneSettings settings{ .Ambient = glm::vec3(0.2f), .PostProcessing = { .Exposure = 1.5f, .Mapper = ToneMapper::None } };
        const SceneData data = CaptureScene(scene, settings, assets.Components());

        const std::string text = assets.Loader().Write<SceneAsset>(data);
        CHECK(text.find("\"position\": [1.5, -2.25, 3.1]") != std::string::npos);
        CHECK(assets.Loader().Parse<SceneAsset>(text, "test.scene") == data);

        // The mesh and its material are written with their paths, though the scene format wrote only their ids
        CHECK(text.find("\"path\": \"thing.obj\"") != std::string::npos);
        CHECK(text.find("\"path\": \"thing.mat\"") != std::string::npos);
    }

    SECTION("Text that isn't an object reads as nothing, and says so once")
    {
        const LogCounter notJson(LogLevel::Error, "Invalid JSON in 'test'");
        const LogCounter notObject(LogLevel::Error, "'test': expected an object");

        CHECK_FALSE(assets.Loader().Parse<MaterialAsset>("{ not json", "test"));
        CHECK_FALSE(assets.Loader().Parse<SceneAsset>("{ not json", "test"));
        CHECK(notJson.Count() == 2);

        CHECK_FALSE(assets.Loader().Parse<MaterialAsset>("[]", "test"));
        CHECK_FALSE(assets.Loader().Parse<SceneAsset>("5", "test"));
        CHECK(notObject.Count() == 2);
    }
}

TEST_CASE_METHOD(Fixture, "A format says what a new file holds", "[asset formats]")
{
    AssetManager assets(Gpu, Temp.Path());
    const AssetDatabase& database = assets.Database();

    SECTION("A material is on the lit shader, with a white color")
    {
        const AssetFormat* format = assets.Formats().Find(AssetType::Of<MaterialAsset>());
        REQUIRE(format);
        CHECK(format->NewFileTemplate().empty());

        // The format names the shader by its path, as it knows no guids
        const std::optional<std::string> text = format->NewFile({}, {});
        REQUIRE(text);
        CHECK(Parsed(*text).at("shader") == kLit);

        // The manager completes it when it makes the file
        const MaterialID made = assets.Create<MaterialAsset>("new.mat");
        REQUIRE(made);

        const std::optional<std::string> saved = assets.Loader().ReadSource(made);
        REQUIRE(saved);
        CHECK(Parsed(*saved).at("shader") == asset_references::Write(database, database.FindId(kLit)));

        const auto data = assets.Loader().Read(made);
        REQUIRE(data);
        CHECK(data->Shader == database.Find<ShaderAsset>(kLit));
        CHECK(data->Properties.at("Color") == std::vector{ 1.0f, 1.0f, 1.0f, 1.0f });
    }

    SECTION("A scene is the engine's template, with ids of its own each time")
    {
        const AssetFormat* format = assets.Formats().Find(AssetType::Of<SceneAsset>());
        REQUIRE(format);

        const SceneID templateScene = database.Find<SceneAsset>(format->NewFileTemplate());
        REQUIRE(templateScene);

        // The format doesn't read the template, whoever makes the file gives it, with its references resolved
        const auto templateText = assets.Loader().ReadSource(templateScene);
        REQUIRE(templateText);

        nlohmann::ordered_json templateFile = Parsed(*templateText);
        const ResolvedRefs refs = asset_references::Resolve(WalkOf<SceneAsset>(assets), templateFile, database, "template");

        const auto first = format->NewFile(templateFile, refs);
        const auto second = format->NewFile(templateFile, refs);
        REQUIRE(first);
        REQUIRE(second);

        const auto original = assets.Loader().Read(templateScene);
        const auto one = assets.Loader().Parse<SceneAsset>(*first, "one");
        const auto two = assets.Loader().Parse<SceneAsset>(*second, "two");
        REQUIRE(original);
        REQUIRE(one);
        REQUIRE(two);

        REQUIRE_FALSE(original->Roots.empty());
        REQUIRE(one->Roots.size() == original->Roots.size());
        REQUIRE(two->Roots.size() == original->Roots.size());

        for (size_t i = 0; i < original->Roots.size(); ++i)
        {
            CHECK(one->Roots[i].Id != original->Roots[i].Id);
            CHECK(two->Roots[i].Id != original->Roots[i].Id);
            CHECK(one->Roots[i].Id != two->Roots[i].Id);
            CHECK(one->Roots[i].Name == original->Roots[i].Name);
        }

        SECTION("The manager makes it from the template")
        {
            const SceneID made = assets.Create<SceneAsset>("a.scene");
            const SceneID other = assets.Create<SceneAsset>("b.scene");
            const auto madeData = assets.Loader().Read(made);
            const auto otherData = assets.Loader().Read(other);
            REQUIRE(madeData);
            REQUIRE(otherData);
            REQUIRE(madeData->Roots.size() == original->Roots.size());
            CHECK(madeData->Roots[0].Id != otherData->Roots[0].Id);
        }

        SECTION("A template that can't be read gives nothing")
        {
            const LogCounter errors(LogLevel::Error, "Can't read engine/scenes/internal/SC_NewScene.scene");
            CHECK_FALSE(format->NewFile(Parsed(R"({ "version": 999 })"), {}));
            CHECK(errors.Count() == 1);
        }
    }

    SECTION("A shader is the new shader source")
    {
        const auto text = assets.Formats().Find(AssetType::Of<ShaderAsset>())->NewFile({}, {});
        REQUIRE(text);
        CHECK(*text == kShaderFormat.NewFile);
    }

    SECTION("Textures and meshes can't be made from nothing")
    {
        CHECK_FALSE(assets.Formats().Find(AssetType::Of<TextureAsset>())->NewFile({}, {}));
        CHECK_FALSE(assets.Formats().Find(AssetType::Of<MeshAsset>())->NewFile({}, {}));
    }

    SECTION("Only the formats of data have a walk")
    {
        CHECK(assets.Formats().Find(AssetType::Of<MaterialAsset>())->References());
        CHECK(assets.Formats().Find(AssetType::Of<SceneAsset>())->References());
        CHECK_FALSE(assets.Formats().Find(AssetType::Of<TextureAsset>())->References());
        CHECK_FALSE(assets.Formats().Find(AssetType::Of<ShaderAsset>())->References());
        CHECK_FALSE(assets.Formats().Find(AssetType::Of<MeshAsset>())->References());
    }
}

TEST_CASE_METHOD(Fixture, "A new file keeps the references of its template", "[asset formats]")
{
    Temp.Write("thing.obj", kTriangleObj);
    Temp.Write("image.bmp", "");
    Temp.Write("template.stamp", R"({ "image": "image.bmp" })");
    AssetManager assets(Gpu, Temp.Path());
    const AssetDatabase& database = assets.Database();

    SECTION("A scene format reads them from what was resolved, and writes them bare")
    {
        const AssetFormat* format = assets.Formats().Find(AssetType::Of<SceneAsset>());
        REQUIRE(format);

        nlohmann::ordered_json templateFile = Parsed(SceneWith(R"({ "id": "00000000-0000-4000-8000-0000000000a1", "meshRenderer": { "mesh": "thing.obj" } })"));
        const ResolvedRefs refs = asset_references::Resolve(WalkOf<SceneAsset>(assets), templateFile, database, "template");

        const std::optional<std::string> text = format->NewFile(templateFile, refs);
        REQUIRE(text);

        const nlohmann::ordered_json entity = Parsed(*text).at("entities").at(0);
        CHECK(entity.at("id") != "00000000-0000-4000-8000-0000000000a1");
        CHECK(entity.at("meshRenderer").at("mesh") == asset_references::Bare(database.FindId("thing.obj")));
    }

    SECTION("The manager resolves the template's and writes them with their paths")
    {
        REQUIRE(assets.RegisterType<StampAsset>(StampFormat{}));
        assets.Refresh();
        REQUIRE(database.FindId("template.stamp"));

        const TypedAssetID<StampAsset> made = assets.Create<StampAsset>("new.stamp");
        REQUIRE(made);

        const std::optional<std::string> saved = assets.Loader().ReadSource(made);
        REQUIRE(saved);
        CHECK(Parsed(*saved).at("image") == asset_references::Write(database, database.FindId("image.bmp")));
    }
}

TEST_CASE_METHOD(Fixture, "The registered file formats are the ones described next to their importers", "[asset formats]")
{
    AssetManager assets(Gpu, Temp.Path());

    const AssetFormat* texture = assets.Formats().Find(AssetType::Of<TextureAsset>());
    const AssetFormat* mesh = assets.Formats().Find(AssetType::Of<MeshAsset>());
    const AssetFormat* shader = assets.Formats().Find(AssetType::Of<ShaderAsset>());
    REQUIRE(texture);
    REQUIRE(mesh);
    REQUIRE(shader);

    CHECK(texture->DefaultSettings() == kTextureFormat.DefaultSettings);
    CHECK(texture->DefaultSettings().at("srgb") == true);
    CHECK(std::ranges::equal(texture->Extensions(), kTextureFormat.Extensions));

    CHECK(mesh->DefaultSettings() == kMeshFormat.DefaultSettings);
    CHECK(mesh->DefaultSettings().at("flipV") == true);
    CHECK(std::ranges::equal(mesh->Extensions(), kMeshFormat.Extensions));

    // Left out, the settings are an empty object
    CHECK(shader->DefaultSettings() == nlohmann::json::object());
    REQUIRE(shader->Extensions().size() == 1);
    CHECK(shader->Extensions()[0] == ".hlsl");
}

TEST_CASE_METHOD(Fixture, "Only data formats hold data", "[asset formats]")
{
    AssetManager assets(Gpu, Temp.Path());

    for (const AssetType type : { AssetType::Of<TextureAsset>(), AssetType::Of<MeshAsset>(), AssetType::Of<ShaderAsset>() })
        CHECK_FALSE(assets.Formats().Find(type)->HoldsData());

    for (const AssetType type : { AssetType::Of<MaterialAsset>(), AssetType::Of<SceneAsset>() })
        CHECK(assets.Formats().Find(type)->HoldsData());

    CHECK_FALSE(MakeAssetFormat(kTextureFormat)->HoldsData());
    CHECK_FALSE(MakeAssetFormat(kMeshFormat)->HoldsData());
    CHECK_FALSE(MakeAssetFormat(kShaderFormat)->HoldsData());
    CHECK(MaterialFormat().HoldsData());
}

TEST_CASE("A file format has the extensions and settings it was given", "[asset formats]")
{
    const std::unique_ptr<AssetFormat> format = MakeAssetFormat(FileFormat{ .Extensions = { ".note", ".memo" }, .DefaultSettings = { { "loud", true } }, .NewFile = "hello" });

    REQUIRE(format->Extensions().size() == 2);
    CHECK(format->Extensions()[0] == ".note");
    CHECK(format->Extensions()[1] == ".memo");
    CHECK(format->DefaultSettings() == nlohmann::json{ { "loud", true } });
    CHECK(format->NewFile({}, {}) == "hello");
    CHECK(format->NewFileTemplate().empty());
    CHECK(format->References() == nullptr);

    SECTION("Left out, there are no settings and no new file")
    {
        const std::unique_ptr<AssetFormat> bare = MakeAssetFormat(FileFormat{ .Extensions = { ".note" } });

        CHECK(bare->DefaultSettings() == nlohmann::json::object());
        CHECK_FALSE(bare->NewFile({}, {}));
    }
}

TEST_CASE_METHOD(Fixture, "A type registers with its format, and is refused when its extensions are taken", "[asset formats]")
{
    AssetManager assets(Gpu, Temp.Path());

    SECTION("A type that doesn't load needs no importer, and its files become assets")
    {
        CHECK(assets.RegisterType<NoteAsset>(FileFormat{ .Extensions = { ".note" }, .DefaultSettings = { { "loud", true } } }));

        const std::vector<AssetType> types = assets.Types();
        CHECK(std::ranges::find(types, AssetType::Of<NoteAsset>()) != types.end());
        CHECK(assets.Formats().Find(AssetType::Of<NoteAsset>()));

        Temp.Write("a.note", "text");
        assets.Refresh();

        const AssetInfo* info = assets.Database().GetInfo(assets.Database().FindId("a.note"));
        REQUIRE(info);
        CHECK(info->Type.Is<NoteAsset>());
        CHECK(info->Settings == nlohmann::json{ { "loud", true } });

        // With no importer or store, renaming, deleting and reloading leave it alone, and its format has no references to update
        CHECK(assets.Rename(info->Id, "b.note"));
        CHECK(assets.Loader().ReloadChanged().empty());
        CHECK(assets.Delete(assets.Database().FindId("b.note")));
    }

    SECTION("An extension that has a format already refuses the type, which stays unregistered")
    {
        const LogCounter errors(LogLevel::Error, ".mat files have a format already");
        CHECK_FALSE(assets.RegisterType<OtherAsset>(FileFormat{ .Extensions = { ".other", ".mat" } }));
        CHECK(errors.Count() == 1);

        const std::vector<AssetType> types = assets.Types();
        CHECK(std::ranges::find(types, AssetType::Of<OtherAsset>()) == types.end());
        CHECK_FALSE(assets.Formats().Find(AssetType::Of<OtherAsset>()));

        // Not even the extension before it was added
        Temp.Write("a.other", "");
        assets.Refresh();
        CHECK_FALSE(assets.Database().FindId("a.other"));
    }
}
