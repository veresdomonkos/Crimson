#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/asset_manager/import_cache.hpp>
#include <crimson/asset_manager/meta_file.hpp>
#include <crimson/project/project_runtime.hpp>
#include <crimson/scene/component_types.hpp>

#include "support/asset_loading.hpp"
#include "support/engine_resources.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LoadAll;
using crimson::tests::LogCounter;
using crimson::tests::SaveImportSettings;
using crimson::tests::TempFolder;

namespace fs = std::filesystem;

namespace
{
    // Three slots: one with textures as Sponza writes them, one with values only, and a see-through one with a texture
    // that isn't there
    constexpr std::string_view kObj = "mtllib model.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl textured\nf 1 2 3\nusemtl plain\nf 1 2 3\nusemtl glass\nf 1 2 3\n";
    constexpr std::string_view kMtl = R"(newmtl textured
Ns 7.843137
Kd 0.470400 0.470400 0.470400
d 0.000000
map_Kd textures\color.bmp
map_Disp textures/color_ddn.bmp
map_Ka textures/color.bmp

newmtl plain
Ns 100
Kd 1 0 0

newmtl glass
d 0.5
map_Kd textures/gone.bmp
)";

    std::string MakeImage()
    {
        constexpr std::array<unsigned char, 58> kBytes = {
            'B', 'M', 58, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,
            40, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 24, 0, 0, 0, 0, 0, 4, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            255, 0, 0, 0
        };
        return std::string(reinterpret_cast<const char*>(kBytes.data()), kBytes.size());
    }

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

    struct Fixture
    {
        TempFolder Temp;

        Fixture()
        {
            Temp.Write("model/model.obj", kObj);
            Temp.Write("model/model.mtl", kMtl);
            Temp.Write("model/textures/color.bmp", MakeImage());
            Temp.Write("model/textures/color_ddn.bmp", MakeImage());
        }
    };

    MaterialID Sub(const AssetManager& assets, MeshID mesh, std::string_view name)
    {
        return assets.Database().As<Material>(assets.Database().Output(mesh, name));
    }

    // What the mesh renderers of a loaded scene use, in the order they and their slots are
    std::vector<AssetID> MaterialsOf(const AssetManager& assets, SceneID scene)
    {
        std::vector<AssetID> materials;

        for (const auto [handle, component] : assets.Get(scene).GetRegistry().view<const MeshRendererComponent>().each())
        {
            for (const MaterialID material : component.MaterialAssets)
                materials.push_back(material);
        }

        return materials;
    }

    // A scene with a mesh renderer that uses the sub-assets, written as the editor does, by id and path
    std::string SceneUsing(std::initializer_list<std::pair<AssetID, std::string_view>> materials)
    {
        nlohmann::json list = nlohmann::json::array();
        for (const auto& [id, name] : materials)
            list.push_back({ { "guid", id.ToString() }, { "path", std::string("model/model.obj#") + std::string(name) } });

        const nlohmann::json scene = { { "version", 1 }, { "entities", nlohmann::json::array({ { { "id", "00000000-0000-4000-8000-000000000001" }, { "name", "A" }, { "meshRenderer", { { "materials", list } } } } }) } };
        return scene.dump(2);
    }

    // The ids and paths a saved scene's mesh renderer names its materials by
    nlohmann::json SavedMaterials(const fs::path& file)
    {
        return nlohmann::json::parse(ReadFile(file))["entities"][0]["meshRenderer"]["materials"];
    }

    // The same as Fixture, for the tests that look at what the import cache keeps: the project is a folder of its own, and the
    // cache another, which only has what the importers made
    struct CachedFixture
    {
        TempFolder Temp;
        fs::path Root = Temp.Path() / "assets";
        fs::path Cache = Temp.Path() / "cache";

        CachedFixture()
        {
            Temp.Write("assets/model/model.obj", kObj);
            Temp.Write("assets/model/model.mtl", kMtl);
            Temp.Write("assets/model/textures/color.bmp", MakeImage());
            Temp.Write("assets/model/textures/color_ddn.bmp", MakeImage());
        }

        // The meshes the cache kept, which is one for each different way an .obj was read
        [[nodiscard]] size_t MeshEntries() const
        {
            const fs::path folder = Cache / "obj";
            return fs::exists(folder) ? static_cast<size_t>(std::distance(fs::directory_iterator(folder), fs::directory_iterator())) : 0;
        }
    };

    // What the asset is called by the .mtl that names a texture that isn't in the project yet
    constexpr std::string_view kWoodObj = "mtllib wood.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl wood\nf 1 2 3\n";
    constexpr std::string_view kWoodMtl = "newmtl wood\nKd 1 1 1\nmap_Kd textures/wood.bmp\n";
}

TEST_CASE_METHOD(Fixture, "Importing an .obj makes a sub-asset for each material of its .mtl", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    REQUIRE(mesh);

    for (const char* name : { "textured", "plain", "glass" })
    {
        const MaterialID material = Sub(assets, mesh, name);
        REQUIRE(material);

        const AssetInfo* info = assets.Database().GetInfo(material);
        CHECK(info->Path == std::string("model/model.obj#") + name);
        CHECK(info->IsSubAsset());
        CHECK(info->Source == AssetID(mesh));
        CHECK(info->SubName == name);
        CHECK(AssetID(material) == AssetID::FromName(mesh, name));

        // No file was made for it
        CHECK_FALSE(fs::exists(Temp.Path() / "model/materials"));
    }

    CHECK(assets.Database().SubAssetsOf(mesh).size() == 3);

    // Kept in the mesh's meta by name and type, as the id comes from them
    const nlohmann::json written = nlohmann::json::parse(ReadFile(meta::PathFor(Temp.Path() / "model/model.obj")));
    REQUIRE(written.contains("outputs"));
    REQUIRE(written["outputs"].size() == 3);
    CHECK(written["outputs"][1] == nlohmann::json{ { "name", "plain" }, { "type", "Material" } });
    CHECK_FALSE(written.contains("subAssets"));
    CHECK_FALSE(written.contains("remap"));

    const AssetID color = assets.Database().FindId("model/textures/color.bmp");
    const AssetID normal = assets.Database().FindId("model/textures/color_ddn.bmp");

    SECTION("Textures, without the gray an exporter puts next to them")
    {
        const Material* textured = assets.Find(Sub(assets, mesh, "textured"));
        REQUIRE(textured);
        CHECK(textured->Shader == assets.Database().FindId("engine/shaders/S_Lit.hlsl"));
        CHECK(textured->Settings.RenderMode == MaterialRenderMode::Opaque);
        CHECK(textured->Textures.at("ColorMap") == color);
        CHECK(textured->Textures.at("NormalMap") == normal);
        CHECK_FALSE(textured->Properties.contains("Color"));
        CHECK(textured->Properties.at("Roughness").Numbers.at(0) == Catch::Approx(1.0f - std::sqrt(7.843137f / 1000.0f)));
    }

    SECTION("Values only")
    {
        const Material* plain = assets.Find(Sub(assets, mesh, "plain"));
        REQUIRE(plain);
        CHECK(plain->Textures.empty());
        CHECK(plain->Properties.at("Color").Numbers == std::vector{ 1.0f, 0.0f, 0.0f, 1.0f });

        // Left out when they are the shader's own defaults
        CHECK_FALSE(plain->Properties.contains("Metallic"));
        CHECK_FALSE(plain->Properties.contains("EmissiveColor"));
    }

    SECTION("See-through, and a texture that isn't there is only left out")
    {
        const Material* glass = assets.Find(Sub(assets, mesh, "glass"));
        REQUIRE(glass);
        CHECK(glass->Settings.RenderMode == MaterialRenderMode::Transparent);
        CHECK(glass->Textures.empty());
    }
}

TEST_CASE_METHOD(Fixture, "Sub-assets have the same ids on every import and in every run", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const AssetID plain = Sub(assets, mesh, "plain");
    REQUIRE(plain);

    REQUIRE(assets.Reimport(mesh));
    CHECK(AssetID(Sub(assets, mesh, "plain")) == plain);
    CHECK(assets.Find(Sub(assets, mesh, "plain")));

    // A new run reads them from the meta, before anything is imported
    ProjectRuntime again(tests::GetEngineResources(), Temp.Path());
    const MeshID reopened = again.Assets().Database().Find<Mesh>("model/model.obj");
    CHECK(AssetID(Sub(again.Assets(), reopened, "plain")) == plain);
    CHECK_FALSE(again.Assets().Find(Sub(again.Assets(), reopened, "plain")));

    // Without the meta they are the same, as the id comes from the source's and the name
    fs::remove(meta::PathFor(Temp.Path() / "model/model.obj"));
    ProjectRuntime lost(tests::GetEngineResources(), Temp.Path());
    const MeshID found = lost.Assets().Database().Find<Mesh>("model/model.obj");
    CHECK(found != mesh);
    CHECK(AssetID(Sub(lost.Assets(), found, "plain")) == AssetID::FromName(found, "plain"));
}

TEST_CASE_METHOD(Fixture, "A material the .mtl no longer has goes, and a reference to it is missing", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const MaterialID glass = Sub(assets, mesh, "glass");
    REQUIRE(glass);
    std::ignore = assets.TakeChanges<Material>();

    Temp.Write("model/model.mtl", std::string(kMtl).substr(0, std::string(kMtl).find("newmtl glass")) + "\nnewmtl wood\nKd 0 1 0\n");
    REQUIRE(assets.Reimport(mesh));

    CHECK_FALSE(assets.Database().GetInfo(glass));
    CHECK_FALSE(assets.Find(glass));
    CHECK(assets.Database().IsMissing(glass));
    CHECK(assets.Database().GetMissing(glass)->Path == "model/model.obj#glass");
    CHECK(assets.Database().Output(mesh, "wood"));
    CHECK(assets.Database().SubAssetsOf(mesh).size() == 3);

    const AssetChanges<Material> changes = assets.TakeChanges<Material>();
    CHECK(std::ranges::find(changes.Removed, glass) != changes.Removed.end());
}

TEST_CASE_METHOD(Fixture, "A sub-asset can't be edited, renamed or deleted", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const AssetID plain = Sub(assets, mesh, "plain");

    // It can be looked at, and nothing changes it
    CHECK(assets.StoredObject(plain));
    CHECK_FALSE(assets.EditStored(plain));
    CHECK(assets.Database().GetFilePath(plain).empty());
    CHECK(assets.Database().GetInfo(plain)->ReadOnly == false);
    CHECK_FALSE(CanEdit(*assets.Database().GetInfo(plain)));

    const LogCounter errors(LogLevel::Error, "part of its source");

    CHECK_FALSE(assets.Rename(plain, "model/other.mat"));
    CHECK_FALSE(assets.Delete(plain));
    CHECK_FALSE(assets.Save(plain));
    CHECK_FALSE(assets.Reimport(plain));
    CHECK(errors.Count() == 2);
}

TEST_CASE_METHOD(Fixture, "Extracting copies the sub-asset to a file, which the model hands out from then on", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const MaterialID plain = Sub(assets, mesh, "plain");
    const Material before = assets.Get(plain);

    const AssetID extracted = assets.Extract(plain, "model/plain.mat");
    REQUIRE(extracted);

    SECTION("It is a file like any other, in the source's folder")
    {
        CHECK(assets.Database().GetInfo(extracted)->Path == "model/plain.mat");
        CHECK(fs::exists(Temp.Path() / "model/plain.mat"));
        CHECK(assets.As<Material>(extracted));
        CHECK(assets.Get(assets.As<Material>(extracted)) == before);
    }

    SECTION("The sub-asset stays as it is, listed and loaded, and the model hands out the file")
    {
        CHECK(assets.Database().GetInfo(plain));
        CHECK(assets.Find(plain));
        CHECK(assets.Get(plain) == before);
        CHECK(assets.Database().Redirect(plain) == AssetID(plain));
        CHECK(assets.Database().Output(mesh, "plain") == extracted);
        CHECK(assets.Database().Replacement(mesh, "plain") == extracted);
        CHECK_FALSE(assets.Database().Replacement(mesh, "glass"));

        const std::span<const ImportedOutput> outputs = assets.Database().OutputsOf(mesh);
        CHECK(std::ranges::any_of(outputs, [](const ImportedOutput& output) { return output.Name == "plain"; }));
        CHECK(std::ranges::any_of(assets.Database().SubAssetsOf(mesh), [](const AssetInfo* sub) { return sub->SubName == "plain"; }));
        CHECK(assets.Database().SubAssetsOf(mesh).size() == 3);

        // It is the Materials row of the import settings, which the meta has
        CHECK(assets.ImportSettings<ObjImporter>(mesh)->Materials.Assets.at("plain") == assets.As<Material>(extracted));
        CHECK(assets.SavedImportSettings<ObjImporter>(mesh).Materials.Assets.at("plain") == assets.As<Material>(extracted));
    }

    SECTION("What is edited in the file stays through an import")
    {
        const MaterialID file = assets.As<Material>(extracted);
        assets.Edit(file).Properties["Roughness"] = 0.123f;
        REQUIRE(assets.Save(file));

        REQUIRE(assets.Reimport(mesh));
        CHECK(assets.Get(file).Properties.at("Roughness").Numbers == std::vector{ 0.123f });
        CHECK(fs::exists(Temp.Path() / "model/plain.mat"));
        CHECK(assets.Database().SubAssetsOf(mesh).size() == 3);
        CHECK(assets.Get(plain) == before);
    }

    SECTION("A new run keeps it too")
    {
        ProjectRuntime again(tests::GetEngineResources(), Temp.Path());
        const MeshID reopened = again.Assets().Database().Find<Mesh>("model/model.obj");

        CHECK(again.Assets().Database().Output(reopened, "plain") == extracted);
        CHECK(again.Assets().Database().Redirect(plain) == AssetID(plain));
        CHECK(again.Assets().Database().GetInfo(plain));
    }

    SECTION("Removing the row gets back the state before, and the sub-asset was never unloaded")
    {
        const std::string meta = ReadFile(meta::PathFor(Temp.Path() / "model/model.obj"));
        REQUIRE(nlohmann::json::parse(meta)["settings"]["materials"].contains("plain"));

        REQUIRE(assets.ChangeImportSettings<ObjImporter>(mesh, [](ObjImporter& settings) { settings.Materials.Assets.clear(); }));

        const nlohmann::json written = nlohmann::json::parse(ReadFile(meta::PathFor(Temp.Path() / "model/model.obj")));
        CHECK_FALSE(written["settings"].contains("materials"));
        CHECK(assets.Database().Output(mesh, "plain") == AssetID(plain));
        CHECK_FALSE(assets.Database().Replacement(mesh, "plain"));
        CHECK(assets.Find(plain));
        CHECK(fs::exists(Temp.Path() / "model/plain.mat"));
    }
}

TEST_CASE_METHOD(Fixture, "A reference to a sub-asset stays on it when it is extracted", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const MaterialID plain = Sub(assets, mesh, "plain");

    const fs::path scene = Temp.Write("level.scene", std::string(R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-000000000001", "name": "A", "meshRenderer": { "materials": [ { "guid": ")")
        + plain.ToString() + R"(" } ] } } ] })");
    assets.Refresh();

    const std::string text = ReadFile(scene);

    const SceneID level = assets.Database().Find<Scene>("level.scene");
    REQUIRE(assets.Load(level));

    const AssetID extracted = assets.Extract(plain, "model/plain.mat");
    REQUIRE(extracted);

    SECTION("The scene that is open and its file are as they were")
    {
        CHECK(MaterialsOf(assets, level) == std::vector{ AssetID(plain) });
        CHECK_FALSE(assets.IsUnsaved(level));
        CHECK(ReadFile(scene) == text);
    }

    SECTION("Saving it writes the sub-asset")
    {
        REQUIRE(assets.Save(level));

        const nlohmann::json materials = SavedMaterials(scene);
        CHECK(materials[0]["guid"] == AssetID(plain).ToString());
        CHECK(materials[0]["path"] == "model/model.obj#plain");
    }

    SECTION("Read again, it names the sub-asset")
    {
        REQUIRE(assets.Reimport(level));
        CHECK(MaterialsOf(assets, level) == std::vector{ AssetID(plain) });
    }
}

TEST_CASE_METHOD(Fixture, "A reference to a sub-asset is written as itself, whatever its row says", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const AssetID plain = Sub(assets, mesh, "plain");

    CHECK(asset_references::Write(assets.Database(), plain)["path"] == "model/model.obj#plain");

    const AssetID extracted = assets.Extract(plain, "model/plain.mat");
    REQUIRE(extracted);

    CHECK(asset_references::Write(assets.Database(), plain) == nlohmann::ordered_json{ { "guid", plain.ToString() }, { "path", "model/model.obj#plain" } });
    CHECK(asset_references::Write(assets.Database(), extracted) == nlohmann::ordered_json{ { "guid", extracted.ToString() }, { "path", "model/plain.mat" } });
}

TEST_CASE_METHOD(Fixture, "A material picked for an output is what the model hands out for it, and the sub-asset stays", "[sub-assets]")
{
    Temp.Write("own.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");

    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const MaterialID own = assets.Database().Find<Material>("own.mat");
    const MaterialID plain = Sub(assets, mesh, "plain");
    REQUIRE(plain);

    REQUIRE(assets.ChangeImportSettings<ObjImporter>(mesh, [&](ObjImporter& settings) { settings.Materials.Assets["plain"] = own; }));

    CHECK(assets.Database().GetInfo(plain));
    CHECK(assets.Find(plain));
    CHECK(assets.Database().Output(mesh, "plain") == AssetID(own));
    CHECK(assets.Database().Redirect(plain) == AssetID(plain));

    SECTION("Removed, the model hands out the sub-asset again")
    {
        REQUIRE(assets.ChangeImportSettings<ObjImporter>(mesh, [](ObjImporter& settings) { settings.Materials.Assets.clear(); }));

        CHECK(assets.Database().GetInfo(plain));
        CHECK(assets.Find(plain));
        CHECK(assets.Database().Output(mesh, "plain") == AssetID(plain));
        CHECK(assets.Database().Redirect(plain) == AssetID(plain));
    }

    SECTION("None hands out nothing, and the sub-asset still exists")
    {
        REQUIRE(assets.ChangeImportSettings<ObjImporter>(mesh, [](ObjImporter& settings) { settings.Materials.Assets["plain"] = {}; }));

        CHECK(assets.Database().Replacement(mesh, "plain") == AssetID{});
        CHECK_FALSE(assets.Database().Output(mesh, "plain"));
        CHECK(assets.Database().GetInfo(plain));
        CHECK(assets.Find(plain));
        CHECK(assets.Database().SubAssetsOf(mesh).size() == 3);

        // The row is a null in the meta, and it is still there in a new run
        const nlohmann::json written = nlohmann::json::parse(ReadFile(meta::PathFor(Temp.Path() / "model/model.obj")));
        REQUIRE(written["settings"]["materials"].contains("plain"));
        CHECK(written["settings"]["materials"]["plain"].is_null());

        ProjectRuntime again(tests::GetEngineResources(), Temp.Path());
        const MeshID reopened = again.Assets().Database().Find<Mesh>("model/model.obj");
        CHECK(again.Assets().Database().Replacement(reopened, "plain") == AssetID{});
        CHECK_FALSE(again.Assets().Database().Output(reopened, "plain"));
        CHECK(again.Assets().Database().GetInfo(plain));
    }
}

TEST_CASE_METHOD(Fixture, "A row that is null in the meta makes a slot empty when a mesh is assigned", "[sub-assets]")
{
    {
        ProjectRuntime first(tests::GetEngineResources(), Temp.Path());
        REQUIRE(first.Assets().Database().Find<Mesh>("model/model.obj"));
    }

    const fs::path metaFile = meta::PathFor(Temp.Path() / "model/model.obj");
    nlohmann::json meta = nlohmann::json::parse(ReadFile(metaFile));
    meta["settings"]["materials"] = { { "plain", nullptr } };
    Temp.Write("model/model.obj.meta", meta.dump(2));

    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    CHECK_FALSE(assets.Database().Output(mesh, "plain"));
    CHECK(assets.Database().Output(mesh, "glass") == AssetID::FromName(mesh, "glass"));

    const TypeRegistration* renderer = runtime.Types().Find("meshRenderer");
    REQUIRE(renderer);
    const FieldRef spawn = FindSpawnField(runtime.Types(), AssetType::Of<Mesh>());
    REQUIRE(spawn);

    Scene world;
    const Entity thing = world.CreateEntity("Thing");
    renderer->Component->Add(thing);
    REQUIRE(AssignAsset(*renderer, spawn.Field, thing, mesh, assets));

    const std::vector<MaterialID>& materials = thing.GetComponent<MeshRendererComponent>().MaterialAssets;
    REQUIRE(materials.size() == 3);

    const Mesh& imported = assets.Get(mesh);
    const auto slot = [&](std::string_view name) { return static_cast<size_t>(std::ranges::find(imported.MaterialSlots, name) - imported.MaterialSlots.begin()); };
    CHECK_FALSE(materials[slot("plain")]);
    CHECK(materials[slot("glass")] == Sub(assets, mesh, "glass"));
}

TEST_CASE_METHOD(Fixture, "Changing a row leaves the renderers that were assigned before as they are", "[sub-assets]")
{
    Temp.Write("own.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");

    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const MaterialID own = assets.Database().Find<Material>("own.mat");
    const MaterialID plain = Sub(assets, mesh, "plain");

    const TypeRegistration* renderer = runtime.Types().Find("meshRenderer");
    REQUIRE(renderer);
    const FieldRef spawn = FindSpawnField(runtime.Types(), AssetType::Of<Mesh>());
    REQUIRE(spawn);

    Scene world;
    const Entity before = world.CreateEntity("Before");
    renderer->Component->Add(before);
    REQUIRE(AssignAsset(*renderer, spawn.Field, before, mesh, assets));

    const auto slotOf = [&](const Entity entity)
    {
        const Mesh& imported = assets.Get(mesh);
        const size_t slot = static_cast<size_t>(std::ranges::find(imported.MaterialSlots, "plain") - imported.MaterialSlots.begin());
        return entity.GetComponent<MeshRendererComponent>().MaterialAssets.at(slot);
    };

    CHECK(slotOf(before) == plain);

    REQUIRE(assets.ChangeImportSettings<ObjImporter>(mesh, [&](ObjImporter& settings) { settings.Materials.Assets["plain"] = own; }));

    const Entity after = world.CreateEntity("After");
    renderer->Component->Add(after);
    REQUIRE(AssignAsset(*renderer, spawn.Field, after, mesh, assets));

    CHECK(slotOf(before) == plain);
    CHECK(slotOf(after) == own);
}

TEST_CASE_METHOD(Fixture, "Extracting while the settings have an unsaved edit keeps the row when the edit is saved", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const AssetID plain = Sub(assets, mesh, "plain");

    const MutableStoredRef edited = assets.EditStored(mesh);
    REQUIRE(edited);
    static_cast<ObjImporter*>(edited.Object)->FlipV = false;

    const AssetID extracted = assets.Extract(plain, "model/plain.mat");
    REQUIRE(extracted);
    CHECK(assets.IsUnsaved(mesh));

    REQUIRE(assets.Save(mesh));

    const ObjImporter saved = assets.SavedImportSettings<ObjImporter>(mesh);
    CHECK_FALSE(saved.FlipV);
    CHECK(saved.Materials.Assets.at("plain") == assets.As<Material>(extracted));
    CHECK(assets.Database().Output(mesh, "plain") == extracted);
}

TEST_CASE_METHOD(Fixture, "Loading a scene that refers to a sub-asset imports its source", "[sub-assets]")
{
    Temp.Write("level.scene", R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-000000000001", "name": "A", "meshRenderer": { "mesh": "model/model.obj", "materials": [ "model/model.obj#textured" ] } } ] })");

    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const MaterialID textured = Sub(assets, mesh, "textured");
    REQUIRE(textured);

    // Not imported, and loading the scene that uses the material imports the mesh it is a part of
    CHECK_FALSE(assets.Find(textured));
    REQUIRE(assets.Load(assets.Database().Find<Scene>("level.scene")));
    CHECK(assets.Find(textured));
    CHECK(assets.Find(mesh));
    CHECK(assets.Find(assets.As<Texture>(assets.Database().FindId("model/textures/color.bmp"))));
}

TEST_CASE_METHOD(Fixture, "Removing the source removes its sub-assets, and the files extracted from it stay", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const AssetID plain = Sub(assets, mesh, "plain");
    const AssetID glass = Sub(assets, mesh, "glass");

    Temp.Write("level.scene", SceneUsing({ { plain, "plain" } }));
    assets.Refresh();

    const SceneID level = assets.Database().Find<Scene>("level.scene");
    REQUIRE(assets.Load(level));

    const AssetID extracted = assets.Extract(plain, "model/plain.mat");
    REQUIRE(extracted);

    REQUIRE(assets.Delete(mesh));

    CHECK_FALSE(assets.Database().GetInfo(glass));
    CHECK_FALSE(assets.Find(assets.As<Material>(glass)));
    CHECK(assets.Database().IsMissing(glass));
    CHECK(assets.Database().GetInfo(extracted));
    CHECK(fs::exists(Temp.Path() / "model/plain.mat"));

    // The scene names the sub-asset, which goes with its source, and the file is the model's to hand out no more
    REQUIRE(assets.Reimport(level));
    CHECK(MaterialsOf(assets, level) == std::vector{ AssetID(plain) });
    CHECK(assets.Database().IsMissing(plain));
}

TEST_CASE_METHOD(Fixture, "Engine meshes make no sub-assets", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const AssetID cube = assets.Database().FindId("engine/meshes/SM_Cube.obj");
    REQUIRE(cube);
    CHECK(assets.Database().OutputsOf(cube).empty());
    CHECK(assets.Database().SubAssetsOf(cube).empty());
}

TEST_CASE_METHOD(Fixture, "Only what is saved whole, from the project's files, can be extracted", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const AssetID plain = Sub(assets, mesh, "plain");

    const LogCounter errors(LogLevel::Error, "");

    // A file isn't a sub-asset, and a path can't go under the engine's
    CHECK_FALSE(assets.Extract(AssetID(mesh), "model/x.mat"));
    CHECK_FALSE(assets.Extract(plain, "engine/x.mat"));
    CHECK(assets.Database().GetInfo(plain));
    CHECK(errors.Count() == 2);
}

TEST_CASE("Opening a project imports only the sources that are new or changed, and loads none", "[sub-assets]")
{
    const TempFolder temp;
    const fs::path root = temp.Path() / "assets";
    const fs::path cache = temp.Path() / "cache";
    temp.Write("assets/model/model.obj", kObj);
    temp.Write("assets/model/model.mtl", kMtl);

    // Each run as a new process, which only has the cache's folder, as a runtime has a cache of its own
    const auto open = [&] { return std::make_unique<ProjectRuntime>(tests::GetEngineResources(), root, cache); };

    ImportCacheStats before = ImportCache::Stats();

    {
        const auto runtime = open();
        const AssetManager& assets = runtime->Assets();
        const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");

        // New, so imported for what it makes, which the meta keeps, and nothing of it is loaded
        CHECK(assets.Database().SubAssetsOf(mesh).size() == 3);
        CHECK(nlohmann::json::parse(ReadFile(meta::PathFor(root / "model/model.obj"))).contains("outputs"));
        CHECK_FALSE(assets.Find(mesh));
        CHECK_FALSE(assets.Find(Sub(assets, mesh, "plain")));
        CHECK(ImportCache::Stats().Stores > before.Stores);
    }

    SECTION("Unchanged, nothing is imported again")
    {
        before = ImportCache::Stats();
        const auto runtime = open();
        const MeshID mesh = runtime->Assets().Database().Find<Mesh>("model/model.obj");

        CHECK(runtime->Assets().Database().SubAssetsOf(mesh).size() == 3);
        CHECK(ImportCache::Stats().Stores == before.Stores);
    }

    SECTION("A changed .mtl imports it again")
    {
        temp.Write("assets/model/model.mtl", std::string(kMtl) + "\nnewmtl wood\nKd 0 1 0\n");

        const auto runtime = open();
        const MeshID mesh = runtime->Assets().Database().Find<Mesh>("model/model.obj");
        CHECK(runtime->Assets().Database().Output(mesh, "wood"));
    }

    SECTION("Loading it then reads what the import made from the cache")
    {
        const auto runtime = open();
        AssetManager& assets = runtime->Assets();
        const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");

        before = ImportCache::Stats();
        REQUIRE(assets.Load(mesh));
        CHECK(assets.Find(Sub(assets, mesh, "plain")));
        CHECK(ImportCache::Stats().Hits > before.Hits);
        CHECK(ImportCache::Stats().Stores == before.Stores);
    }

    SECTION("A source that Refresh finds is imported for what it makes too")
    {
        const auto runtime = open();
        AssetManager& assets = runtime->Assets();

        temp.Write("assets/other/other.obj", kObj);
        temp.Write("assets/other/model.mtl", kMtl);
        assets.Refresh();

        const MeshID other = assets.Database().Find<Mesh>("other/other.obj");
        CHECK(assets.Database().SubAssetsOf(other).size() == 3);
        CHECK_FALSE(assets.Find(other));
    }
}

TEST_CASE_METHOD(CachedFixture, "Extracting every material of an .obj builds its mesh cache once", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Root, Cache);
    AssetManager& assets = runtime.Assets();

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    REQUIRE(assets.Load(mesh));
    CHECK(MeshEntries() == 1);

    const AssetID textured = Sub(assets, mesh, "textured");
    const AssetID plain = Sub(assets, mesh, "plain");
    const AssetID glass = Sub(assets, mesh, "glass");
    const ImportCacheStats before = ImportCache::Stats();

    SECTION("In one batch")
    {
        const std::array extractions = { SubAssetExtraction{ textured, "model/textured.mat" }, SubAssetExtraction{ plain, "model/plain.mat" }, SubAssetExtraction{ glass, "model/glass.mat" } };
        const std::vector<AssetID> made = assets.Extract(extractions);

        REQUIRE(made.size() == 3);
        CHECK(std::ranges::all_of(made, [](AssetID id) { return static_cast<bool>(id); }));
    }

    SECTION("One at a time")
    {
        CHECK(assets.Extract(textured, "model/textured.mat"));
        CHECK(assets.Extract(plain, "model/plain.mat"));
        CHECK(assets.Extract(glass, "model/glass.mat"));
    }

    // The rows that hand out the materials aren't what the .obj is read with, so no extraction reads it again
    CHECK(MeshEntries() == 1);
    CHECK(ImportCache::Stats().Stores == before.Stores);
    CHECK(assets.Database().SubAssetsOf(mesh).size() == 3);
}

TEST_CASE_METHOD(CachedFixture, "The mesh cache is hit on a reimport, and missed when what it is made of changes", "[sub-assets]")
{
    Temp.Write("assets/own.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");

    ProjectRuntime runtime(tests::GetEngineResources(), Root, Cache);
    AssetManager& assets = runtime.Assets();

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    REQUIRE(assets.Load(mesh));
    REQUIRE(MeshEntries() == 1);

    const ImportCacheStats before = ImportCache::Stats();

    SECTION("An unchanged source is read from it")
    {
        REQUIRE(assets.Reimport(mesh));

        CHECK(ImportCache::Stats().Hits > before.Hits);
        CHECK(ImportCache::Stats().Stores == before.Stores);
        CHECK(MeshEntries() == 1);
    }

    SECTION("A material picked for an output is no reason to read the .obj again")
    {
        const MaterialID own = assets.Database().Find<Material>("own.mat");
        REQUIRE(assets.ChangeImportSettings<ObjImporter>(mesh, [&](ObjImporter& settings) { settings.Materials.Assets["plain"] = own; }));

        CHECK(ImportCache::Stats().Hits > before.Hits);
        CHECK(ImportCache::Stats().Stores == before.Stores);
        CHECK(MeshEntries() == 1);
    }

    SECTION("A setting it is read with is")
    {
        REQUIRE(assets.ChangeImportSettings<ObjImporter>(mesh, [](ObjImporter& settings) { settings.FlipV = !settings.FlipV; }));

        CHECK(ImportCache::Stats().Stores == before.Stores + 1);
        CHECK(MeshEntries() == 2);
    }

    SECTION("A changed .mtl is")
    {
        Temp.Write("assets/model/model.mtl", std::string(kMtl) + "\nnewmtl wood\nKd 0 1 0\n");
        Touch(Root / "model/model.mtl");
        assets.Refresh();

        const std::vector<AssetID> changed = assets.ReimportChanged();
        REQUIRE(std::ranges::find(changed, AssetID(mesh)) != changed.end());

        // The .mtl is part of its key, so it is a new entry, and the old one stays until nothing uses it for a month
        CHECK(ImportCache::Stats().Stores == before.Stores + 1);
        CHECK(MeshEntries() == 2);
    }
}

TEST_CASE_METHOD(CachedFixture, "A texture the .mtl names that is added later reaches its material, without building the mesh again", "[sub-assets]")
{
    Temp.Write("assets/wood/wood.obj", kWoodObj);
    Temp.Write("assets/wood/wood.mtl", kWoodMtl);

    ProjectRuntime runtime(tests::GetEngineResources(), Root, Cache);
    AssetManager& assets = runtime.Assets();

    const MeshID mesh = assets.Database().Find<Mesh>("wood/wood.obj");
    REQUIRE(assets.Load(mesh));

    const MaterialID wood = Sub(assets, mesh, "wood");
    REQUIRE(wood);
    CHECK_FALSE(assets.Get(wood).Textures.contains("ColorMap"));

    // Reading the .obj again says so, which keeping the mesh in the cache is for avoiding
    const LogCounter parsed(LogLevel::Info, "[ObjImporter] 'wood/wood.obj'");
    const size_t entries = MeshEntries();

    // As the editor finds what changed, with the files that were rewritten in the same instant as the ones they replace
    // made newer, for the time to tell them apart
    const auto reimported = [&](AssetID id, std::initializer_list<fs::path> rewritten = {})
    {
        assets.Refresh();

        for (const fs::path& file : rewritten)
            Touch(file);

        const std::vector<AssetID> changed = assets.ReimportChanged();
        return std::ranges::find(changed, id) != changed.end();
    };

    Temp.Write("assets/wood/textures/wood.bmp", MakeImage());
    REQUIRE(reimported(mesh));

    const TextureID texture = assets.Database().Find<Texture>("wood/textures/wood.bmp");
    REQUIRE(texture);
    CHECK(assets.Get(Sub(assets, mesh, "wood")).Textures.at("ColorMap") == AssetID(texture));

    // Found again in the cache, as nothing the .obj is read from changed
    CHECK(MeshEntries() == entries);
    CHECK(parsed.Count() == 0);

    SECTION("Taken away, it is gone from the material again")
    {
        REQUIRE(assets.Delete(texture));
        REQUIRE(reimported(mesh));

        CHECK_FALSE(assets.Get(Sub(assets, mesh, "wood")).Textures.contains("ColorMap"));
        CHECK(parsed.Count() == 0);
    }

    SECTION("Back under another id, the material has that")
    {
        REQUIRE(assets.Delete(texture));
        Temp.Write("assets/wood/textures/wood.bmp", MakeImage());
        REQUIRE(reimported(mesh, { meta::PathFor(Root / "wood/textures/wood.bmp") }));

        const TextureID again = assets.Database().Find<Texture>("wood/textures/wood.bmp");
        REQUIRE(again);
        CHECK(again != texture);
        CHECK(assets.Get(Sub(assets, mesh, "wood")).Textures.at("ColorMap") == AssetID(again));
        CHECK(parsed.Count() == 0);
    }

    SECTION("Only the image changing makes the material no different, so nothing is imported again")
    {
        std::string image = MakeImage();
        image.back() = 7;
        Temp.Write("assets/wood/textures/wood.bmp", image);

        CHECK_FALSE(reimported(mesh, { Root / "wood/textures/wood.bmp" }));
        CHECK(parsed.Count() == 0);
    }
}

TEST_CASE_METHOD(Fixture, "Extracting every material at once", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const AssetID textured = Sub(assets, mesh, "textured");
    const AssetID plain = Sub(assets, mesh, "plain");
    const AssetID glass = Sub(assets, mesh, "glass");

    SECTION("Each is copied to a file, and the source keeps its sub-assets")
    {
        const std::array extractions = { SubAssetExtraction{ glass, "model/glass.mat" }, SubAssetExtraction{ textured, "model/textured.mat" }, SubAssetExtraction{ plain, "model/plain.mat" } };
        const std::vector<AssetID> made = assets.Extract(extractions);
        REQUIRE(made.size() == 3);

        // In the order they were given
        CHECK(assets.Database().GetInfo(made[0])->Path == "model/glass.mat");
        CHECK(assets.Database().GetInfo(made[1])->Path == "model/textured.mat");
        CHECK(assets.Database().GetInfo(made[2])->Path == "model/plain.mat");

        for (const char* name : { "glass", "textured", "plain" })
            CHECK(fs::exists(Temp.Path() / "model" / (std::string(name) + ".mat")));

        CHECK(assets.Database().SubAssetsOf(mesh).size() == 3);
        CHECK(assets.Database().Output(mesh, "glass") == made[0]);
        CHECK(assets.Database().Output(mesh, "textured") == made[1]);
        CHECK(assets.Database().Output(mesh, "plain") == made[2]);
        CHECK(assets.Find(assets.As<Material>(glass)));

        // The three are rows of one settings write
        const ObjImporter saved = assets.SavedImportSettings<ObjImporter>(mesh);
        CHECK(saved.Materials.Assets.size() == 3);
        CHECK(saved.Materials.Assets.at("plain") == assets.As<Material>(made[2]));

        const nlohmann::json meta = nlohmann::json::parse(ReadFile(meta::PathFor(Temp.Path() / "model/model.obj")));
        CHECK(meta["settings"]["materials"].size() == 3);
    }

    SECTION("One that can't be extracted is left out, and the rest go on")
    {
        const LogCounter errors(LogLevel::Error, "");

        const std::array extractions = { SubAssetExtraction{ glass, "model/glass.mat" }, SubAssetExtraction{ AssetID(mesh), "model/mesh.mat" }, SubAssetExtraction{ plain, "model/plain.mat" } };
        const std::vector<AssetID> made = assets.Extract(extractions);
        REQUIRE(made.size() == 3);

        CHECK(made[0]);
        CHECK_FALSE(made[1]);
        CHECK(made[2]);
        CHECK(errors.Count() == 1);

        CHECK(assets.Database().Output(mesh, "glass") == made[0]);
        CHECK(assets.Database().Output(mesh, "plain") == made[2]);
        CHECK(assets.Database().Output(mesh, "textured") == AssetID::FromName(mesh, "textured"));
        CHECK(assets.Database().SubAssetsOf(mesh).size() == 3);
    }

    SECTION("Nothing to extract is nothing done")
    {
        CHECK(assets.Extract(std::span<const SubAssetExtraction>()).empty());
        CHECK(assets.Database().SubAssetsOf(mesh).size() == 3);
    }
}

TEST_CASE_METHOD(Fixture, "Extracting many while the settings have an unsaved edit keeps every row", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const AssetID plain = Sub(assets, mesh, "plain");
    const AssetID glass = Sub(assets, mesh, "glass");

    const MutableStoredRef edited = assets.EditStored(mesh);
    REQUIRE(edited);
    static_cast<ObjImporter*>(edited.Object)->FlipV = false;

    const std::array extractions = { SubAssetExtraction{ plain, "model/plain.mat" }, SubAssetExtraction{ glass, "model/glass.mat" } };
    const std::vector<AssetID> made = assets.Extract(extractions);
    REQUIRE((made[0] && made[1]));
    CHECK(assets.IsUnsaved(mesh));

    REQUIRE(assets.Save(mesh));

    const ObjImporter saved = assets.SavedImportSettings<ObjImporter>(mesh);
    CHECK_FALSE(saved.FlipV);
    CHECK(saved.Materials.Assets.size() == 2);
    CHECK(saved.Materials.Assets.at("plain") == assets.As<Material>(made[0]));
    CHECK(saved.Materials.Assets.at("glass") == assets.As<Material>(made[1]));
}

TEST_CASE_METHOD(Fixture, "Extracting rewrites nothing that names the sub-assets", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const AssetID plain = Sub(assets, mesh, "plain");
    const AssetID glass = Sub(assets, mesh, "glass");

    const std::string text = SceneUsing({ { plain, "plain" }, { glass, "glass" } });
    const fs::path level = Temp.Write("level.scene", text);
    const fs::path other = Temp.Write("other.scene", text);
    assets.Refresh();

    const SceneID open = assets.Database().Find<Scene>("level.scene");
    REQUIRE(assets.Load(open));

    const LogCounter updated(LogLevel::Info, "Updated the references in");

    const std::array extractions = { SubAssetExtraction{ plain, "model/plain.mat" }, SubAssetExtraction{ glass, "model/glass.mat" } };
    const std::vector<AssetID> made = assets.Extract(extractions);
    REQUIRE((made[0] && made[1]));

    for (const fs::path& file : { level, other })
        CHECK(ReadFile(file) == text);

    CHECK(updated.Count() == 0);

    // What the manager holds is the same, and is what the files say
    CHECK(MaterialsOf(assets, open) == std::vector{ plain, glass });
    CHECK_FALSE(assets.IsUnsaved(open));
    CHECK(assets.Find(assets.As<Material>(plain)));
    CHECK(assets.Find(assets.As<Material>(glass)));
}

TEST_CASE_METHOD(Fixture, "A material picked for an output rewrites nothing that names the sub-asset", "[sub-assets]")
{
    Temp.Write("own.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");

    ProjectRuntime runtime(tests::GetEngineResources(), Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const MaterialID own = assets.Database().Find<Material>("own.mat");
    const AssetID plain = Sub(assets, mesh, "plain");

    const fs::path level = Temp.Write("level.scene", SceneUsing({ { plain, "plain" } }));
    assets.Refresh();

    const std::string text = ReadFile(level);

    const SceneID open = assets.Database().Find<Scene>("level.scene");
    REQUIRE(assets.Load(open));

    REQUIRE(assets.ChangeImportSettings<ObjImporter>(mesh, [&](ObjImporter& settings) { settings.Materials.Assets["plain"] = own; }));

    CHECK(ReadFile(level) == text);
    CHECK(MaterialsOf(assets, open) == std::vector{ plain });
    CHECK_FALSE(assets.IsUnsaved(open));

    // Removing the row changes nothing that names it either
    REQUIRE(assets.ChangeImportSettings<ObjImporter>(mesh, [](ObjImporter& settings) { settings.Materials.Assets.clear(); }));
    CHECK(ReadFile(level) == text);
    CHECK(MaterialsOf(assets, open) == std::vector{ plain });
}

TEST_CASE_METHOD(CachedFixture, "Renaming an .obj hits its mesh cache and writes no new entry", "[sub-assets]")
{
    {
        ProjectRuntime runtime(tests::GetEngineResources(), Root, Cache);
        REQUIRE(runtime.Assets().Load(runtime.Assets().Database().Find<Mesh>("model/model.obj")));
    }

    REQUIRE(MeshEntries() == 1);

    fs::rename(Root / "model/model.obj", Root / "model/renamed.obj");
    fs::rename(meta::PathFor(Root / "model/model.obj"), meta::PathFor(Root / "model/renamed.obj"));

    const ImportCacheStats before = ImportCache::Stats();

    ProjectRuntime runtime(tests::GetEngineResources(), Root, Cache);
    const MeshID mesh = runtime.Assets().Database().Find<Mesh>("model/renamed.obj");
    REQUIRE(runtime.Assets().Load(mesh));

    CHECK(ImportCache::Stats().Hits > before.Hits);
    CHECK(ImportCache::Stats().Stores == before.Stores);
    CHECK(MeshEntries() == 1);
}

TEST_CASE_METHOD(CachedFixture, "Moving an .obj next to a different .mtl builds its mesh again", "[sub-assets]")
{
    {
        ProjectRuntime runtime(tests::GetEngineResources(), Root, Cache);
        REQUIRE(runtime.Assets().Load(runtime.Assets().Database().Find<Mesh>("model/model.obj")));
    }

    fs::create_directories(Root / "other");
    Temp.Write("assets/other/model.mtl", std::string(kMtl) + "\nnewmtl wood\nKd 0 1 0\n");
    fs::rename(Root / "model/model.obj", Root / "other/model.obj");
    fs::rename(meta::PathFor(Root / "model/model.obj"), meta::PathFor(Root / "other/model.obj"));

    const ImportCacheStats before = ImportCache::Stats();

    ProjectRuntime runtime(tests::GetEngineResources(), Root, Cache);
    REQUIRE(runtime.Assets().Load(runtime.Assets().Database().Find<Mesh>("other/model.obj")));

    CHECK(ImportCache::Stats().Stores == before.Stores + 1);
    CHECK(MeshEntries() == 2);
}

TEST_CASE_METHOD(CachedFixture, "Switching a setting and back finds the first mesh cache entry", "[sub-assets]")
{
    ProjectRuntime runtime(tests::GetEngineResources(), Root, Cache);
    AssetManager& assets = runtime.Assets();

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    REQUIRE(assets.Load(mesh));

    const auto flip = [&] { return assets.ChangeImportSettings<ObjImporter>(mesh, [](ObjImporter& settings) { settings.FlipV = !settings.FlipV; }); };

    REQUIRE(flip());
    REQUIRE(MeshEntries() == 2);

    const ImportCacheStats before = ImportCache::Stats();
    REQUIRE(flip());

    CHECK(ImportCache::Stats().Hits > before.Hits);
    CHECK(ImportCache::Stats().Stores == before.Stores);
    CHECK(MeshEntries() == 2);
}

TEST_CASE_METHOD(CachedFixture, "Two copies of an .obj share one mesh cache entry", "[sub-assets]")
{
    Temp.Write("assets/copy/model.obj", kObj);
    Temp.Write("assets/copy/model.mtl", kMtl);
    Temp.Write("assets/copy/textures/color.bmp", MakeImage());
    Temp.Write("assets/copy/textures/color_ddn.bmp", MakeImage());

    ProjectRuntime runtime(tests::GetEngineResources(), Root, Cache);
    AssetManager& assets = runtime.Assets();

    const MeshID original = assets.Database().Find<Mesh>("model/model.obj");
    const MeshID copy = assets.Database().Find<Mesh>("copy/model.obj");
    REQUIRE(original);
    REQUIRE(copy);
    CHECK(original != copy);

    REQUIRE(assets.Load(original));
    REQUIRE(assets.Load(copy));
    CHECK(MeshEntries() == 1);
}
