#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/assets/meta_file.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/shader.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>


#include "support/asset_loading.hpp"
#include "support/gltf_files.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using crimson::tests::LoadAll;
using crimson::tests::LogCounter;
using crimson::tests::SaveImportSettings;
using crimson::tests::TempFolder;
using crimson::tests::UnderRoot;

namespace fs = std::filesystem;

namespace
{
    constexpr std::string_view kMainMaterial = R"({ "shader": "engine/shaders/S_Lit.hlsl", "vectors": { "Color": [0.1, 0.2, 0.3, 1.0] } })";
    constexpr std::string_view kTriangleObj = "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n";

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

    struct Fixture
    {
        TempFolder Temp;
    };

    // What the file of a material says, as the stored document
    std::optional<Material> FromFile(const AssetManager& assets, MaterialID id)
    {
        return assets.SavedAsset(id);
    }

    bool Contains(const std::vector<AssetID>& ids, AssetID id)
    {
        return std::ranges::find(ids, id) != ids.end();
    }
}

constexpr std::string_view kShaderHeader = R"(
#include "crimson/bindings.hlsli"
#include "helper.hlsli"

cbuffer MaterialBlock : register(b0, space1)
{
    float Amount; // @default 0.25
)";

constexpr std::string_view kShaderFooter = R"(
};

float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return Amount * HELPER_VALUE; }
)";

// The file times can be too coarse to tell two quick saves apart, so the change is made to look later.
// Saves in a row have to be pushed different amounts, or they end up at the same time again.
static void Touch(const fs::path& file, std::chrono::seconds ahead = std::chrono::seconds(2))
{
    fs::last_write_time(file, fs::last_write_time(file) + ahead);
}

namespace
{
    // Three slots: one with textures as Sponza writes them, one with values only, and a see-through one with a texture
    // that isn't there
    constexpr std::string_view kSlotsObj = "mtllib model.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl textured\nf 1 2 3\nusemtl plain\nf 1 2 3\nusemtl glass\nf 1 2 3\n";
    constexpr std::string_view kSlotsMtl = R"(newmtl textured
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

    // The material an import of the mesh made for one of its slots, which is a sub-asset of it
    MaterialID MeshMaterial(const AssetManager& assets, MeshID mesh, std::string_view slot)
    {
        return assets.Database().As<Material>(assets.Database().Output(mesh, slot));
    }

    struct SlotFixture : Fixture
    {
        SlotFixture()
        {
            Temp.Write("model/model.obj", kSlotsObj);
            Temp.Write("model/model.mtl", kSlotsMtl);
            Temp.Write("model/textures/color.bmp", MakeImage());
            Temp.Write("model/textures/color_ddn.bmp", MakeImage());
        }

        std::string ReadMaterial(std::string_view slot) const
        {
            return ReadFile(Temp.Path() / "model/materials" / (std::string(slot) + ".mat"));
        }
    };
}

TEST_CASE_METHOD(Fixture, "Material data survives being written and read back", "[asset editing]")
{
    Temp.Write("image.bmp", MakeImage());
    Temp.Write("mine.mat", kMainMaterial);
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    Material data;
    data.Shader = assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl");
    data.RenderMode = MaterialRenderMode::Transparent;
    data.Cull = CullMode::Front;
    data.Floats["Single"] = 0.5f;
    data.Vectors["Color"] = { 0.25f, 0.5f, 0.75f, 1.0f };
    data.Textures["ColorMap"] = assets.Database().Find<Texture>("image.bmp");

    const auto parsed = assets.ParseAsset<Material>(assets.WriteAsset<Material>(data), "test");

    REQUIRE(parsed);
    CHECK(*parsed == data);
}

TEST_CASE_METHOD(Fixture, "Materials written by hand keep working", "[asset editing]")
{
    Temp.Write("image.bmp", MakeImage());
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const auto data = assets.ParseAsset<Material>(R"({
        "shader": "engine/shaders/S_Lit.hlsl",
        "floats": { "Number": 2 },
        "vectors": { "Color": [1, 0, 0, 1] },
        "textures": { "ColorMap": "image.bmp", "Gone": "no/such.bmp" }
    })", "test");

    REQUIRE(data);
    CHECK(data->Shader == assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl"));
    CHECK(data->RenderMode == MaterialRenderMode::Opaque);
    CHECK(data->Cull == CullMode::Back);
    CHECK(data->Floats.at("Number") == 2.0f);
    CHECK(data->Vectors.at("Color") == glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
    CHECK(data->Textures.at("ColorMap") == assets.Database().Find<Texture>("image.bmp"));

    // A texture that isn't there is kept, and written back as it was
    REQUIRE(data->Textures.contains("Gone"));
    CHECK(assets.Database().IsMissing(data->Textures.at("Gone")));
    CHECK(assets.WriteAsset<Material>(*data).find(R"("Gone": "no/such.bmp")") != std::string::npos);

    // A vector has four numbers, whatever the property it is for has
    const LogCounter errors(LogLevel::Error, "'Color' isn't a list of 4 numbers");
    CHECK_FALSE(assets.ParseAsset<Material>(R"({ "shader": "engine/shaders/S_Lit.hlsl", "vectors": { "Color": [1, 0, 0] } })", "test"));
    CHECK(errors.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "A material keeps its references to missing files", "[asset editing]")
{
    const fs::path textureFile = Temp.Write("image.bmp", MakeImage());
    const fs::path shaderFile = Temp.Write("own.hlsl", R"(
#include "crimson/bindings.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)");
    const fs::path materialFile = Temp.Write("mine.mat", R"({ "shader": "own.hlsl", "textures": { "ColorMap": "image.bmp" } })");

    TextureID texture;
    ShaderID shader;

    // Saved once, for the references to have their guids
    {
        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);
        texture = assets.Database().Find<Texture>("image.bmp");
        shader = assets.Database().Find<Shader>("own.hlsl");

        const MaterialID material = assets.Database().Find<Material>("mine.mat");
        REQUIRE(assets.Save(material, assets.Get(material)));
    }

    const std::string saved = ReadFile(materialFile);

    // Moved away with their meta files, as if they were missing for a while
    std::vector<fs::path> moved;
    for (const fs::path& file : { textureFile, shaderFile })
    {
        moved.push_back(file);
        moved.push_back(meta::PathFor(file));
    }

    for (const fs::path& file : moved)
        fs::rename(file, fs::path(file) += ".away");

    {
        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);
        const MaterialID material = assets.Database().Find<Material>("mine.mat");

        const Material* data = assets.Find(material);
        REQUIRE(data);
        CHECK(data->Shader == shader);
        CHECK(data->Textures.at("ColorMap") == texture);
        CHECK(assets.Database().IsMissing(shader));
        CHECK(assets.Database().GetMissing(texture)->Path == "image.bmp");

        REQUIRE(assets.Save(material, *data));
        CHECK(ReadFile(materialFile) == saved);
    }

    for (const fs::path& file : moved)
        fs::rename(fs::path(file) += ".away", file);

    {
        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);
        const MaterialID material = assets.Database().Find<Material>("mine.mat");

        CHECK(assets.Find(material));
        CHECK(assets.Get(material).Textures.at("ColorMap") == texture);
        CHECK_FALSE(assets.Database().IsMissing(texture));
    }
}

TEST_CASE_METHOD(Fixture, "A saved reference survives its file being renamed", "[asset editing]")
{
    Temp.Write("old.bmp", MakeImage());
    Temp.Write("mine.mat", kMainMaterial);
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MaterialID material = assets.Database().Find<Material>("mine.mat");
    const TextureID texture = assets.Database().Find<Texture>("old.bmp");

    Material data = assets.Get(material);
    data.Textures["ColorMap"] = texture;
    REQUIRE(assets.Save(material, data));

    REQUIRE(assets.Rename(texture, "folder/new.bmp"));

    const auto read = FromFile(assets, material);
    REQUIRE(read);
    CHECK(read->Textures.at("ColorMap") == texture);
}

TEST_CASE_METHOD(Fixture, "Moving a texture updates the materials referencing it", "[asset editing]")
{
    Temp.Write("old.bmp", MakeImage());
    const fs::path file = Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "old.bmp" } })");
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const TextureID texture = assets.Database().Find<Texture>("old.bmp");

    SECTION("A reference by path alone")
    {
        REQUIRE(assets.Rename(texture, "folder/new.bmp"));

        const std::string text = ReadFile(file);
        CHECK(text.find("folder/new.bmp") != std::string::npos);
        CHECK(text.find(texture.ToString()) != std::string::npos);
        CHECK(text.find("old.bmp") == std::string::npos);

        ProjectRuntime reopenedRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& reopened = reopenedRuntime.Assets();
        const auto read = FromFile(reopened, reopened.Database().Find<Material>("mine.mat"));
        REQUIRE(read);
        CHECK(read->Textures.at("ColorMap") == texture);
    }

    SECTION("A reference with an id gets the new path too")
    {
        const MaterialID material = assets.Database().Find<Material>("mine.mat");
        REQUIRE(assets.Save(material, assets.Get(material)));
        REQUIRE(ReadFile(file).find("\"old.bmp\"") != std::string::npos);

        REQUIRE(assets.Rename(texture, "folder/new.bmp"));

        const std::string text = ReadFile(file);
        CHECK(text.find("folder/new.bmp") != std::string::npos);
        CHECK(text.find("old.bmp") == std::string::npos);
    }

    SECTION("Moving it again follows it")
    {
        REQUIRE(assets.Rename(texture, "a.bmp"));
        REQUIRE(assets.Rename(texture, "b.bmp"));

        const std::string text = ReadFile(file);
        CHECK(text.find("b.bmp") != std::string::npos);
        CHECK(text.find("a.bmp") == std::string::npos);
    }
}

TEST_CASE_METHOD(Fixture, "Updating the references in a file doesn't hide a change made outside", "[asset editing]")
{
    Temp.Write("old.bmp", MakeImage());
    const fs::path file = Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "old.bmp" } })");
    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const TextureID texture = assets.Database().Find<Texture>("old.bmp");
    const MaterialID material = assets.Database().Find<Material>("mine.mat");

    // As read an hour ago, as the times of writes this close together can be the same
    Touch(file, -std::chrono::hours(1));
    REQUIRE(assets.ReimportChanged().Imported == std::vector<AssetID>{ material });

    const auto changeOutside = [&]
    {
        Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "floats": { "Roughness": 0.25 }, "textures": { "ColorMap": "old.bmp" } })");
    };

    SECTION("The change is read, with the new path")
    {
        changeOutside();
        REQUIRE(assets.Rename(texture, "new.bmp"));

        CHECK(assets.ReimportChanged().Imported == std::vector<AssetID>{ material });
        CHECK(assets.Get(material).Floats.at("Roughness") == 0.25f);
        CHECK(assets.Get(material).Textures.at("ColorMap") == texture);
        CHECK(ReadFile(file).find("new.bmp") != std::string::npos);
    }

    SECTION("The change is reported for an asset that is to be kept")
    {
        changeOutside();
        REQUIRE(assets.Rename(texture, "new.bmp"));

        const std::vector<AssetID> keep{ material };
        CHECK(assets.ReimportChanged(keep).Ignored == keep);
    }

    SECTION("Without one there is nothing to read")
    {
        REQUIRE(assets.Rename(texture, "new.bmp"));
        CHECK(assets.ReimportChanged().Imported.empty());
    }
}

TEST_CASE_METHOD(Fixture, "Moving a shader updates the materials referencing it", "[asset editing]")
{
    Temp.Write("old.hlsl", "");
    const fs::path file = Temp.Write("mine.mat", R"({ "shader": "old.hlsl" })");
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const ShaderID shader = assets.Database().Find<Shader>("old.hlsl");
    REQUIRE(assets.Rename(shader, "shaders/new.hlsl"));

    ProjectRuntime reopenedRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& reopened = reopenedRuntime.Assets();
    const auto read = FromFile(reopened, reopened.Database().Find<Material>("mine.mat"));
    REQUIRE(read);
    CHECK(read->Shader == shader);
}

TEST_CASE_METHOD(Fixture, "A renamed folder keeps the references inside it working", "[asset editing]")
{
    Temp.Write("sponza/textures/arch.bmp", MakeImage());
    Temp.Write("sponza/materials/arch.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "sponza/textures/arch.bmp" } })");
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const TextureID texture = assets.Database().Find<Texture>("sponza/textures/arch.bmp");

    fs::rename(Temp.Path() / "sponza", Temp.Path() / "renamed");
    CHECK(assets.Refresh().empty());
    LoadAll(assets);

    ProjectRuntime reopenedRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& reopened = reopenedRuntime.Assets();
    const auto read = FromFile(reopened, reopened.Database().Find<Material>("renamed/materials/arch.mat"));
    REQUIRE(read);
    CHECK(read->Textures.at("ColorMap") == texture);
}

TEST_CASE_METHOD(Fixture, "A file moved outside the editor updates the materials referencing it", "[asset editing]")
{
    const fs::path image = Temp.Write("old.bmp", MakeImage());
    Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "old.bmp" } })");
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const TextureID texture = assets.Database().Find<Texture>("old.bmp");

    fs::create_directories(Temp.Path() / "folder");
    fs::rename(image, Temp.Path() / "folder/new.bmp");
    fs::rename(meta::PathFor(image), meta::PathFor(Temp.Path() / "folder/new.bmp"));
    CHECK(assets.Refresh().empty());
    LoadAll(assets);

    ProjectRuntime reopenedRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& reopened = reopenedRuntime.Assets();
    const auto read = FromFile(reopened, reopened.Database().Find<Material>("mine.mat"));
    REQUIRE(read);
    CHECK(read->Textures.at("ColorMap") == texture);
}

TEST_CASE_METHOD(Fixture, "A file moved with its meta to an extension of another importer is what that one makes", "[asset editing]")
{
    const fs::path image = Temp.Write("old.bmp", MakeImage());
    Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "old.bmp" } })");
    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = runtime.Assets();
    LoadAll(assets);

    const TextureID texture = assets.Database().Find<Texture>("old.bmp");
    const std::string material = ReadFile(Temp.Path() / "mine.mat");
    REQUIRE(assets.Find(texture));

    fs::remove(image);
    fs::rename(meta::PathFor(image), meta::PathFor(Temp.Path() / "new.obj"));
    Temp.Write("new.obj", kTriangleObj);

    // One refresh finds both, that the picture is gone and that there is a mesh with its id
    CHECK(assets.Refresh() == std::vector<AssetID>{ texture });

    const MeshID mesh = assets.Database().Find<Mesh>("new.obj");
    REQUIRE(mesh);
    CHECK(AssetID(mesh) == AssetID(texture));
    CHECK(assets.FindSettings<ObjImporter>(mesh));
    CHECK(assets.Load(mesh));
    CHECK(assets.Find(mesh));

    // The picture is gone, and what used it isn't pointed at the mesh
    CHECK_FALSE(assets.Find(texture));
    CHECK(ReadFile(Temp.Path() / "mine.mat") == material);
}

TEST_CASE_METHOD(Fixture, "Moving a file leaves everything else in materials alone", "[asset editing]")
{
    Temp.Write("old.bmp", MakeImage());
    Temp.Write("other.bmp", MakeImage());

    SECTION("Files with no reference to it stay exactly as they were")
    {
        constexpr std::string_view kOther = R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "other.bmp" } })";
        constexpr std::string_view kBroken = "{ not json";

        const fs::path other = Temp.Write("other.mat", kOther);
        const fs::path broken = Temp.Write("broken.mat", kBroken);
        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);

        // Opening wrote the guids of what the files name by path
        const std::string opened = ReadFile(other);

        REQUIRE(assets.Rename(assets.Database().Find<Texture>("old.bmp"), "new.bmp"));

        CHECK(ReadFile(other) == opened);
        CHECK(ReadFile(broken) == kBroken);
    }

    SECTION("A rewritten file only changes the reference")
    {
        const fs::path file = Temp.Write("mine.mat", R"({
            "shader": "engine/shaders/S_Lit.hlsl",
            "floats": { "Roughness": 0.8 },
            "textures": { "ColorMap": "old.bmp", "NormalMap": "other.bmp", "Gone": "no/such.bmp" }
        })");
        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);

        REQUIRE(assets.Rename(assets.Database().Find<Texture>("old.bmp"), "new.bmp"));

        const std::string text = ReadFile(file);
        CHECK(text.find("new.bmp") != std::string::npos);
        CHECK(text.find("Roughness") != std::string::npos);
        CHECK(text.find("\"engine/shaders/S_Lit.hlsl\"") != std::string::npos);
        CHECK(text.find("\"other.bmp\"") != std::string::npos);
        CHECK(text.find("no/such.bmp") != std::string::npos);
        CHECK(text.find("renderMode") == std::string::npos);
        CHECK(text.find("cull") == std::string::npos);
    }

    SECTION("An edit that wasn't saved stays")
    {
        Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "floats": { "Roughness": 0.8 }, "textures": { "ColorMap": "old.bmp" } })");
        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);
        const MaterialID material = assets.Database().Find<Material>("mine.mat");

        REQUIRE(assets.Find(material));

        Material edited = assets.Get(material);
        edited.Floats["Roughness"] = 0.2f;
        assets.Patch(material, [&](Material& asset) { asset = edited; });

        REQUIRE(assets.Rename(assets.Database().Find<Texture>("old.bmp"), "new.bmp"));

        CHECK(assets.Get(material) == edited);

        const auto read = FromFile(assets, material);
        REQUIRE(read);
        CHECK(read->Floats.at("Roughness") == 0.8f);
    }
}

TEST_CASE_METHOD(Fixture, "A missing reference keeps the type it was read as", "[asset editing]")
{
    const fs::path textureFile = Temp.Write("image.bmp", MakeImage());
    Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp", "NormalMap": "no/such.bmp" } })");
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MaterialID material = assets.Database().Find<Material>("mine.mat");
    const TextureID gone = assets.Get(material).Textures.at("NormalMap");

    CHECK(assets.Database().IsMissing(gone));
    CHECK(assets.Database().TryAs<Texture>(gone) == std::optional(gone));
    CHECK_FALSE(assets.Database().TryAs<Mesh>(gone));

    SECTION("And so does one whose file went away")
    {
        const TextureID texture = assets.Database().Find<Texture>("image.bmp");
        REQUIRE(assets.Find(material));

        fs::remove(textureFile);
        assets.Refresh();
        LoadAll(assets);

        CHECK(assets.Database().IsMissing(texture));
        CHECK(assets.Database().As<Texture>(texture) == texture);
        CHECK(assets.Get(material).Textures.at("ColorMap") == texture);
    }
}

TEST_CASE_METHOD(Fixture, "A reference to an asset of the wrong type is dropped", "[asset editing]")
{
    Temp.Write("other.mat", kMainMaterial);
    Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "other.mat" } })");
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const Material* data = assets.Find(assets.Database().Find<Material>("mine.mat"));
    REQUIRE(data);
    CHECK(data->Textures.empty());
}

TEST_CASE_METHOD(Fixture, "Loading a material writes the guids of what it finds by path", "[asset editing]")
{
    const fs::path file = Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp" } })");
    Temp.Write("image.bmp", MakeImage());
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MaterialID material = assets.Database().Find<Material>("mine.mat");
    const TextureID texture = assets.Database().Find<Texture>("image.bmp");
    REQUIRE(material);
    REQUIRE(texture);

    REQUIRE(assets.Find(material));

    const std::string text = ReadFile(file);
    CHECK_THAT(text, Catch::Matchers::ContainsSubstring(texture.ToString()));
    CHECK_THAT(text, Catch::Matchers::ContainsSubstring(assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl").ToString()));

    const auto data = assets.Find(material);
    const auto read = FromFile(assets, material);
    REQUIRE(data);
    REQUIRE(read);
    CHECK(*data == *read);
}

TEST_CASE_METHOD(Fixture, "A material's unreadable or stale guid warns once and is repaired from its path", "[asset editing]")
{
    Temp.Write("image.bmp", MakeImage());
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const TextureID texture = assets.Database().Find<Texture>("image.bmp");
    REQUIRE(texture);

    std::string guid;
    std::string warning;

    SECTION("Unreadable")
    {
        guid = "not a guid";
        warning = "unreadable guid";
    }

    SECTION("Stale")
    {
        guid = AssetID::Generate().ToString();
        warning = "stale guid";
    }

    const LogCounter warnings(LogLevel::Warn, warning);

    const fs::path file = Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": { "guid": ")" + guid + R"(", "path": "image.bmp" } } })");
    assets.Refresh();
    LoadAll(assets);

    const MaterialID material = assets.Database().Find<Material>("mine.mat");
    REQUIRE(material);

    REQUIRE(assets.Find(material));
    const auto read = FromFile(assets, material);

    REQUIRE(read);
    CHECK(warnings.Count() == 1);
    CHECK(read->Textures.at("ColorMap") == texture);
    CHECK_THAT(ReadFile(file), Catch::Matchers::ContainsSubstring(texture.ToString()));
}

TEST_CASE_METHOD(Fixture, "A material's reference to a missing file is left as it was read", "[asset editing]")
{
    const std::string text = R"({ "textures": { "Gone": "no/such.bmp", "Other": { "guid": ")"
        + AssetID::Generate().ToString() + R"(", "path": "also/gone.bmp" } } })";
    const fs::path file = Temp.Write("mine.mat", text);
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const std::string before = ReadFile(file);
    std::ignore = assets.Find(assets.Database().Find<Material>("mine.mat"));
    CHECK(ReadFile(file) == before);
}

TEST_CASE_METHOD(Fixture, "A reference that was path-only survives a move while nothing runs", "[asset editing]")
{
    const fs::path image = Temp.Write("old.bmp", MakeImage());
    Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "old.bmp" } })");

    TextureID texture;

    {
        ProjectRuntime firstRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& first = firstRuntime.Assets();
        texture = first.Database().Find<Texture>("old.bmp");
        REQUIRE(first.Load(first.Database().Find<Material>("mine.mat")));
    }

    fs::create_directories(Temp.Path() / "folder");
    fs::rename(image, Temp.Path() / "folder/new.bmp");
    fs::rename(meta::PathFor(image), meta::PathFor(Temp.Path() / "folder/new.bmp"));

    ProjectRuntime secondRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    const AssetManager& second = secondRuntime.Assets();
    const auto read = FromFile(second, second.Database().Find<Material>("mine.mat"));
    REQUIRE(read);
    CHECK(read->Textures.at("ColorMap") == texture);
    CHECK_FALSE(second.Database().IsMissing(read->Textures.at("ColorMap")));
}

TEST_CASE_METHOD(Fixture, "Refreshing finds what changed on disk", "[asset editing]")
{
    Temp.Write("stays.obj", kTriangleObj);
    const fs::path moved = Temp.Write("moved.obj", kTriangleObj);
    const fs::path gone = Temp.Write("gone.obj", kTriangleObj);

    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MeshID staysId = assets.Database().Find<Mesh>("stays.obj");
    const MeshID movedId = assets.Database().Find<Mesh>("moved.obj");
    const MeshID goneId = assets.Database().Find<Mesh>("gone.obj");

    SECTION("Nothing, when nothing did")
    {
        CHECK(assets.Refresh().empty());
        LoadAll(assets);
        CHECK(assets.Database().Find<Mesh>("stays.obj") == staysId);
    }

    SECTION("A new file is imported")
    {
        AssetChangeReader<Mesh> meshChanges = assets.ReadChanges<Mesh>();
        std::ignore = meshChanges.Take();

        Temp.Write("new/file.obj", kTriangleObj);
        CHECK(assets.Refresh().empty());
        LoadAll(assets);

        const MeshID added = assets.Database().Find<Mesh>("new/file.obj");
        REQUIRE(added);
        CHECK(assets.Find(added));
        CHECK(meshChanges.Take().Added == std::vector<MeshID>{ added });
    }

    SECTION("A file moved with its meta keeps its id")
    {
        fs::create_directories(Temp.Path() / "elsewhere");
        fs::rename(moved, Temp.Path() / "elsewhere/moved.obj");
        fs::rename(fs::path(moved) += ".meta", Temp.Path() / "elsewhere/moved.obj.meta");

        CHECK(assets.Refresh().empty());
        LoadAll(assets);
        CHECK(assets.Database().Find<Mesh>("elsewhere/moved.obj") == movedId);
        CHECK_FALSE(assets.Database().Find<Mesh>("moved.obj"));
        CHECK(assets.Database().GetInfo(movedId)->Path == "elsewhere/moved.obj");

        // Still imported, and still watched where it is now
        CHECK(assets.Find(movedId));
        Temp.Write("elsewhere/moved.obj", "v 0 0 0\nv 3 0 0\nv 0 2 0\nf 1 2 3\n");
        Touch(Temp.Path() / "elsewhere/moved.obj");
        CHECK(assets.ReimportChanged().Imported == std::vector<AssetID>{ movedId });
        CHECK(assets.Get(movedId).Bounds.Max.x == 3.0f);
    }

    SECTION("A deleted file is removed, and its asset is gone")
    {
        REQUIRE(assets.Find(goneId));
        AssetChangeReader<Mesh> meshChanges = assets.ReadChanges<Mesh>();
        std::ignore = meshChanges.Take();

        fs::remove(gone);

        const std::vector<AssetID> removed = assets.Refresh();
        LoadAll(assets);

        CHECK(removed == std::vector<AssetID>{ goneId });
        CHECK(assets.Database().GetInfo(goneId) == nullptr);
        CHECK_FALSE(assets.Database().Find<Mesh>("gone.obj"));
        CHECK(assets.Find(goneId) == nullptr);
        CHECK(meshChanges.Take().Removed == std::vector<MeshID>{ goneId });
    }

    SECTION("A lost meta is written again with the same id")
    {
        fs::remove(fs::path(moved) += ".meta");

        CHECK(assets.Refresh().empty());
        LoadAll(assets);
        CHECK(assets.Database().Find<Mesh>("moved.obj") == movedId);
        CHECK(fs::exists(fs::path(moved) += ".meta"));
    }

    SECTION("A copy with the same meta gets its own id")
    {
        fs::copy_file(moved, Temp.Path() / "copy.obj");
        fs::copy_file(fs::path(moved) += ".meta", Temp.Path() / "copy.obj.meta");

        CHECK(assets.Refresh().empty());
        LoadAll(assets);
        CHECK(assets.Database().Find<Mesh>("copy.obj"));
        CHECK(assets.Database().Find<Mesh>("copy.obj") != movedId);
        CHECK(assets.Database().Find<Mesh>("moved.obj") == movedId);
    }

    SECTION("Engine assets stay")
    {
        CHECK(assets.Refresh().empty());
        LoadAll(assets);
        CHECK(assets.Database().Find<Material>("engine/materials/M_Default.mat"));
    }
}

TEST_CASE_METHOD(Fixture, "Removing what a material uses leaves the material safe", "[asset editing]")
{
    const fs::path textureFile = Temp.Write("image.bmp", MakeImage());
    Temp.Write("own.hlsl", R"(
#include "crimson/bindings.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)");
    Temp.Write("textured.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp" } })");
    Temp.Write("own.mat", R"({ "shader": "own.hlsl" })");

    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MaterialID textured = assets.Database().Find<Material>("textured.mat");
    const MaterialID own = assets.Database().Find<Material>("own.mat");
    REQUIRE(assets.Find(textured));
    REQUIRE(assets.Find(own));

    SECTION("A texture: the material keeps the reference")
    {
        const AssetID texture = assets.Database().FindId("image.bmp");

        fs::remove(textureFile);
        assets.Refresh();
        LoadAll(assets);

        REQUIRE(assets.Find(textured));
        CHECK(assets.Get(textured).Textures.at("ColorMap") == texture);
        CHECK(assets.Database().IsMissing(texture));

        // Back, next to its meta file, it is the same asset again
        Temp.Write("image.bmp", MakeImage());
        assets.Refresh();
        LoadAll(assets);
        CHECK_FALSE(assets.Database().IsMissing(texture));
        CHECK(assets.Find(assets.As<Texture>(texture)));
    }

    SECTION("A shader: the material is still there, and still names it")
    {
        const ShaderID shader = assets.Database().Find<Shader>("own.hlsl");
        REQUIRE(assets.Delete(shader));

        REQUIRE(assets.Find(own));
        CHECK(assets.Get(own).Shader == shader);
        CHECK(assets.Database().IsMissing(shader));
        CHECK(assets.Find(shader) == nullptr);
    }
}

TEST_CASE_METHOD(Fixture, "New materials", "[asset editing]")
{
    Temp.Write("taken.mat", kMainMaterial);
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    SECTION("Work right away, on the engine's shader")
    {
        const MaterialID id = assets.Create<Material>("folder/new.mat", materials::New(assets.Database()));

        REQUIRE(id);
        CHECK(fs::exists(Temp.Path() / "folder/new.mat"));
        CHECK(fs::exists(Temp.Path() / "folder/new.mat.meta"));
        CHECK(assets.Database().GetInfo(id)->Type == &TypeOf<Material>());
        REQUIRE(assets.Find(id));
        CHECK(assets.Get(id).Shader == assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl"));
        CHECK(assets.Get(id).Vectors.at("Color") == glm::vec4(1.0f, 1.0f, 1.0f, 1.0f));
        CHECK(assets.Get(id) == assets.SavedAsset(id));
    }

    SECTION("Refuse bad places")
    {
        const std::string before = ReadFile(Temp.Path() / "taken.mat");
        const Material material = materials::New(assets.Database());

        CHECK_FALSE(assets.Create<Material>("taken.mat", material));
        CHECK_FALSE(assets.Create<Material>("engine/mine.mat", material));
        CHECK_FALSE(assets.Create<Material>("../outside.mat", material));
        CHECK_FALSE(assets.Create<Material>("no_extension", material));

        CHECK(ReadFile(Temp.Path() / "taken.mat") == before);
        CHECK_FALSE(fs::exists(Temp.Path().parent_path() / "outside.mat"));
    }
}

TEST_CASE_METHOD(Fixture, "New shaders", "[asset editing]")
{
    Temp.Write("taken.hlsl", "// mine");
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    SECTION("Compile right away, with properties to set")
    {
        const ShaderID id = assets.CreateFile<Shader>("folder/new.hlsl", shaders::kNewSource);

        REQUIRE(id);
        CHECK(fs::exists(Temp.Path() / "folder/new.hlsl.meta"));
        CHECK(assets.Database().GetInfo(id)->Type == &TypeOf<Shader>());

        const Shader* shader = assets.Find(id);
        REQUIRE(shader);
        CHECK(shader->Interface.Properties.contains(PropertyId("Color")));
        CHECK(shader->Interface.Properties.contains(PropertyId("Roughness")));
        CHECK(shader->Interface.Textures.contains(PropertyId("ColorMap")));
    }

    SECTION("Refuse bad places")
    {
        CHECK_FALSE(assets.CreateFile<Shader>("taken.hlsl", shaders::kNewSource));
        CHECK_FALSE(assets.CreateFile<Shader>("engine/mine.hlsl", shaders::kNewSource));
        CHECK_FALSE(assets.CreateFile<Shader>("wrong.mat", shaders::kNewSource));

        CHECK(ReadFile(Temp.Path() / "taken.hlsl") == "// mine");
    }
}

TEST_CASE_METHOD(Fixture, "Only some types can be made as a document", "[asset editing]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    // The extension has to be one of the type
    const SceneAsset scene;
    CHECK_FALSE(assets.Create<SceneAsset>("x.mat", scene));
    CHECK_FALSE(fs::exists(Temp.Path() / "x.mat"));

    CHECK_FALSE(assets.Create<Material>("x.scene", materials::New(assets.Database())));
    CHECK_FALSE(fs::exists(Temp.Path() / "x.scene"));
}

TEST_CASE_METHOD(Fixture, "A scene is saved from its live copy, which is a save and no edit", "[asset editing]")
{
    Temp.Write("level.scene", R"({ "version": 1, "entities": [ { "name": "Old" } ] })");
    Temp.Write("model.glb", crimson::tests::gltf::Glb(crimson::tests::gltf::Triangle()));
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const SceneID id = assets.Database().Find<SceneAsset>("level.scene");
    REQUIRE(id);

    SECTION("It writes the file, stores the asset and tells the readers")
    {
        AssetChangeReader<SceneAsset> reader = assets.ReadChanges<SceneAsset>();
        (void)reader.Take();

        SceneAsset scene;
        scene.Entities.Create("New", EntityID::Generate(), scene.Entities.GetRoot());
        REQUIRE(assets.Save(id, std::move(scene)));

        // It is the whole asset
        CHECK(UnderRoot(assets.Get(id).Entities).size() == 1);
        CHECK(ReadFile(Temp.Path() / "level.scene").find("New") != std::string::npos);
        CHECK(ReadFile(Temp.Path() / "level.scene").find("Old") == std::string::npos);
        CHECK(reader.Take().Changed.size() == 1);
    }

    SECTION("A file that can't be written leaves the asset as it was, and tells no one")
    {
        AssetChangeReader<SceneAsset> reader = assets.ReadChanges<SceneAsset>();
        (void)reader.Take();

        // A folder where the file is first written to
        fs::create_directory(Temp.Path() / "level.scene.saving");

        const LogCounter errors(LogLevel::Error, "Can't write");
        CHECK_FALSE(assets.Save(id, SceneAsset{}));

        CHECK(errors.Count() == 1);
        CHECK(UnderRoot(assets.Get(id).Entities).size() == 1);
        CHECK(reader.Take().Changed.empty());
        CHECK(ReadFile(Temp.Path() / "level.scene").find("Old") != std::string::npos);
    }

    SECTION("What isn't a file of the project's own is refused")
    {
        const LogCounter errors(LogLevel::Error, "can't be saved");

        // The engine's, one that is imported by an importer, and an unknown id
        CHECK_FALSE(assets.Save(assets.Database().Find<SceneAsset>("engine/scenes/internal/SC_NewScene.scene"), SceneAsset{}));
        CHECK_FALSE(assets.Save(assets.Database().Find<SceneAsset>("model.glb"), SceneAsset{}));
        CHECK_FALSE(assets.Save(SceneID{}, SceneAsset{}));
        CHECK(errors.Count() == 3);
    }
}

TEST_CASE_METHOD(Fixture, "A save that fails leaves the file as it was", "[asset editing]")
{
    Temp.Write("mine.mat", kMainMaterial);
    Temp.Write("level.scene", R"({ "version": 1, "entities": [ { "name": "Old" } ] })");

    // Opened once, for the files to have the guids and ids that opening writes
    {
        ProjectRuntime first(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        LoadAll(first.Assets());
    }

    // A folder in the temporary file's place makes the write fail
    fs::create_directories(Temp.Path() / "mine.mat.saving");
    fs::create_directories(Temp.Path() / "level.scene.saving");

    const LogCounter errors(LogLevel::Error, "Can't write");
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const std::string materialBefore = ReadFile(Temp.Path() / "mine.mat");
    const std::string sceneBefore = ReadFile(Temp.Path() / "level.scene");
    const int atStart = errors.Count();

    SECTION("A material")
    {
        const MaterialID id = assets.Database().Find<Material>("mine.mat");
        CHECK_FALSE(assets.Save(id, Material{}));
        CHECK(errors.Count() == atStart + 1);
        CHECK(ReadFile(Temp.Path() / "mine.mat") == materialBefore);
    }

    SECTION("A scene")
    {
        const SceneID id = assets.Database().Find<SceneAsset>("level.scene");
        CHECK_FALSE(assets.Save(id, SceneAsset{}));
        CHECK(errors.Count() == atStart + 1);
        CHECK(ReadFile(Temp.Path() / "level.scene") == sceneBefore);
    }

    SECTION("An edit that can't be saved stays")
    {
        const MaterialID id = assets.Database().Find<Material>("mine.mat");
        assets.Patch(id, [&](Material& asset) { asset.Vectors["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f }; });

        CHECK_FALSE(assets.Save(id));
        CHECK(assets.Get(id).Vectors.at("Color") == glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
        CHECK(ReadFile(Temp.Path() / "mine.mat") == materialBefore);
    }
}

TEST_CASE_METHOD(Fixture, "Saving leaves no temporary file", "[asset editing]")
{
    Temp.Write("mine.mat", kMainMaterial);
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const MaterialID id = assets.Database().Find<Material>("mine.mat");

    Material data = assets.Get(id);
    data.Vectors["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };

    REQUIRE(assets.Save(id, data));
    CHECK_FALSE(fs::exists(Temp.Path() / "mine.mat.saving"));
    CHECK(assets.SavedAsset(id).Vectors.at("Color") == data.Vectors.at("Color"));
    CHECK(assets.Get(id).Vectors.at("Color") == data.Vectors.at("Color"));
}

TEST_CASE_METHOD(Fixture, "Renaming moves the file and its meta", "[asset editing]")
{
    Temp.Write("a.obj", kTriangleObj);
    Temp.Write("taken.obj", kTriangleObj);
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const MeshID id = assets.Database().Find<Mesh>("a.obj");

    SECTION("To a new folder")
    {
        REQUIRE(assets.Rename(id, "deep/down/b.obj"));

        CHECK(assets.Database().Find<Mesh>("deep/down/b.obj") == id);
        CHECK_FALSE(assets.Database().Find<Mesh>("a.obj"));
        CHECK(fs::exists(Temp.Path() / "deep/down/b.obj"));
        CHECK(fs::exists(Temp.Path() / "deep/down/b.obj.meta"));
        CHECK_FALSE(fs::exists(Temp.Path() / "a.obj"));
        CHECK_FALSE(fs::exists(Temp.Path() / "a.obj.meta"));
        CHECK(assets.Find(id));
    }

    SECTION("It is the same asset to a new manager")
    {
        REQUIRE(assets.Rename(id, "b.obj"));
        CHECK(ProjectRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path()).Assets().Database().Find<Mesh>("b.obj") == id);
    }

    SECTION("Refuses what would break something")
    {
        CHECK_FALSE(assets.Rename(id, "taken.obj"));
        CHECK_FALSE(assets.Rename(id, "b.mat"));
        CHECK_FALSE(assets.Rename(id, "engine/b.obj"));
        CHECK_FALSE(assets.Rename(id, "../b.obj"));
        CHECK_FALSE(assets.Rename(id, ""));
        CHECK(assets.Database().Find<Mesh>("a.obj") == id);
    }
}

TEST_CASE_METHOD(Fixture, "Deleting removes the file, its meta and what it imported", "[asset editing]")
{
    const fs::path file = Temp.Write("a.obj", kTriangleObj);
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const MeshID id = assets.Database().Find<Mesh>("a.obj");
    REQUIRE(assets.Find(id));

    REQUIRE(assets.Delete(id));

    CHECK_FALSE(fs::exists(file));
    CHECK_FALSE(fs::exists(fs::path(file) += ".meta"));
    CHECK(assets.Database().GetInfo(id) == nullptr);
    CHECK(assets.Find(id) == nullptr);
}

TEST_CASE_METHOD(Fixture, "Engine assets can't be changed", "[asset editing]")
{
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const MaterialID id = engine_materials::Default(assets.Database());

    REQUIRE(assets.Database().GetInfo(id)->ReadOnly);
    CHECK(assets.Database().GetFilePath(id).empty());
    CHECK_FALSE(assets.Rename(id, "mine.mat"));
    CHECK_FALSE(assets.Delete(id));
    CHECK_FALSE(assets.Save(id, Material{}));
    CHECK_FALSE(assets.Save(id));
    CHECK(assets.Database().GetInfo(id));
}

TEST_CASE_METHOD(Fixture, "Editing a material changes it in memory, and not its file", "[asset editing]")
{
    const fs::path file = Temp.Write("mine.mat", kMainMaterial);
    Temp.Write("image.bmp", MakeImage());

    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const MaterialID id = assets.Database().Find<Material>("mine.mat");
    const std::string fileBefore = ReadFile(file);
    AssetChangeReader<Material> materialChanges = assets.ReadChanges<Material>();
    std::ignore = materialChanges.Take();

    Material data = assets.Get(id);

    SECTION("Settings, properties and textures")
    {
        data.Cull = CullMode::None;
        data.Vectors["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
        data.Textures["ColorMap"] = assets.Database().Find<Texture>("image.bmp");

        assets.Patch(id, [&](Material& asset) { asset = data; });

        CHECK(assets.Get(id) == data);
        CHECK(assets.Get(id).Cull == CullMode::None);
        CHECK(ReadFile(file) == fileBefore);
        CHECK(materialChanges.Take().Changed == std::vector<MaterialID>{ id });
    }

    SECTION("The file still says what was saved")
    {
        data.Vectors["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
        assets.Patch(id, [&](Material& asset) { asset = data; });

        CHECK(assets.SavedAsset(id).Vectors.at("Color") != data.Vectors.at("Color"));
    }

    SECTION("Saving is what a new manager sees")
    {
        data.Vectors["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
        assets.Patch(id, [&](Material& asset) { asset = data; });
        REQUIRE(assets.Save(id));

        ProjectRuntime reopenedRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
        AssetManager& reopened = reopenedRuntime.Assets();
        LoadAll(reopened);
        CHECK(reopened.Get(id).Vectors.at("Color") == data.Vectors.at("Color"));
    }

    SECTION("Importing it again gets back what was saved")
    {
        data.Vectors["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
        assets.Patch(id, [&](Material& asset) { asset = data; });

        REQUIRE(assets.Revert(id));
        CHECK(assets.Get(id) == assets.SavedAsset(id));
    }
}

TEST_CASE_METHOD(Fixture, "Importing a texture again takes the settings from its meta", "[asset editing]")
{
    const fs::path file = Temp.Write("image.bmp", MakeImage());
    Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp" } })");

    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const TextureID id = assets.Database().Find<Texture>("image.bmp");

    SECTION("Saved settings are kept for next time")
    {
        REQUIRE(SaveImportSettings(assets, id, TextureImporter{ .FlipY = true }));

        CHECK(assets.FindSettings<TextureImporter>(id)->FlipY);
        CHECK(ProjectRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path()).Assets().FindSettings<TextureImporter>(id)->FlipY);
    }

    SECTION("A file that can no longer be read keeps the old one")
    {
        const Texture before = assets.Get(id);
        Temp.Write("image.bmp", "not an image");

        CHECK_FALSE(assets.Reimport(id));
        CHECK(assets.Get(id).Pixels == before.Pixels);
    }

    SECTION("What uses it keeps naming it")
    {
        REQUIRE(SaveImportSettings(assets, id, TextureImporter{ .Srgb = false }));
        CHECK(assets.Get(assets.Database().Find<Material>("mine.mat")).Textures.at("ColorMap") == id);
    }
}

TEST_CASE_METHOD(Fixture, "A shader that failed to import works once it is fixed", "[asset editing]")
{
    const fs::path shaderFile = Temp.Write("mine.hlsl", "this does not compile");
    Temp.Write("helper.hlsli", "#define HELPER_VALUE 1.0\n");
    Temp.Write("mine.mat", R"({ "shader": "mine.hlsl" })");

    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);
    const ShaderID shader = assets.Database().Find<Shader>("mine.hlsl");

    REQUIRE_FALSE(assets.Find(shader));

    Temp.Write("mine.hlsl", std::string(kShaderHeader) + std::string(kShaderFooter));
    Touch(shaderFile);

    CHECK(Contains(assets.ReimportChanged().Imported, AssetID(shader)));

    const Shader* fixed = assets.Find(shader);
    REQUIRE(fixed);
    CHECK(fixed->Interface.Properties.contains(PropertyId("Amount")));
}

TEST_CASE_METHOD(Fixture, "A cutout material is written back as a cutout", "[asset editing]")
{
    Temp.Write("leaves.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "renderMode": "cutout", "floats": { "AlphaCutoff": 0.3 } })");
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MaterialID id = assets.Database().Find<Material>("leaves.mat");
    CHECK(assets.Get(id).RenderMode == MaterialRenderMode::Cutout);
    CHECK(assets.Get(id).Floats.at("AlphaCutoff") == 0.3f);
    CHECK(assets.WriteAsset<Material>(assets.Get(id)).find(R"("renderMode": "cutout")") != std::string::npos);
}

TEST_CASE_METHOD(SlotFixture, "An .mtl alpha mask makes a cutout material", "[asset editing]")
{
    Temp.Write("model/model.mtl", std::string(kSlotsMtl) + "\nnewmtl leaves\nmap_Kd textures/color.bmp\nmap_d textures/color_mask.bmp\n");
    Temp.Write("model/model.obj", std::string(kSlotsObj) + "usemtl leaves\nf 1 2 3\n");
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& assets = assetsRuntime.Assets();
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    REQUIRE(assets.Database().SubAssetsOf(mesh).size() == 4);

    CHECK(assets.Get(MeshMaterial(assets, mesh, "leaves")).RenderMode == MaterialRenderMode::Cutout);
    CHECK(assets.Get(MeshMaterial(assets, mesh, "plain")).RenderMode == MaterialRenderMode::Opaque);
}
