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

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/asset_manager/meta_file.hpp>
#include <crimson/asset_manager/assets/material.hpp>
#include <crimson/asset_manager/assets/mesh.hpp>
#include <crimson/asset_manager/assets/scene.hpp>
#include <crimson/asset_manager/assets/shader.hpp>
#include <crimson/asset_manager/assets/texture.hpp>


#include "support/asset_loading.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LoadAll;
using crimson::tests::LogCounter;
using crimson::tests::SaveDocument;
using crimson::tests::TempFolder;

namespace fs = std::filesystem;

namespace
{
    constexpr std::string_view kMainMaterial = R"({ "shader": "engine/shaders/S_Lit.hlsl", "properties": { "Color": [0.1, 0.2, 0.3, 1.0] } })";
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
        return assets.StoredDocument(id);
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

    // The material an import of the mesh made for one of its slots
    MaterialID Companion(const AssetManager& assets, MeshID mesh, std::string_view slot)
    {
        const AssetInfo* info = assets.Database().GetInfo(mesh);
        return info ? assets.Database().As<Material>(info->Companion(slot)) : MaterialID{};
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
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    Material data;
    data.Shader = assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl");
    data.Settings = { .RenderMode = MaterialRenderMode::Transparent, .Cull = CullMode::Front };
    data.Properties["Single"] = 0.5f;
    data.Properties["Color"] = { 0.25f, 0.5f, 0.75f, 1.0f };
    data.Textures["ColorMap"] = assets.Database().Find<Texture>("image.bmp");

    const auto parsed = assets.ParseDocument<Material>(assets.WriteDocument<Material>(data), "test");

    REQUIRE(parsed);
    CHECK(*parsed == data);
}

TEST_CASE_METHOD(Fixture, "Materials written by hand keep working", "[asset editing]")
{
    Temp.Write("image.bmp", MakeImage());
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    const auto data = assets.ParseDocument<Material>(R"({
        "shader": "engine/shaders/S_Lit.hlsl",
        "properties": { "Number": 2, "Color": [1, 0, 0, 1], "TooLong": [1, 2, 3, 4, 5] },
        "textures": { "ColorMap": "image.bmp", "Gone": "no/such.bmp" }
    })", "test");

    REQUIRE(data);
    CHECK(data->Shader == assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl"));
    CHECK(data->Settings == MaterialSettings{});
    CHECK(data->Properties.at("Number").Numbers == std::vector{ 2.0f });
    CHECK_FALSE(data->Properties.contains("TooLong"));
    CHECK(data->Textures.at("ColorMap") == assets.Database().Find<Texture>("image.bmp"));

    // A texture that isn't there is kept, and written back as it was
    REQUIRE(data->Textures.contains("Gone"));
    CHECK(assets.Database().IsMissing(data->Textures.at("Gone")));
    CHECK(assets.WriteDocument<Material>(*data).find(R"("Gone": "no/such.bmp")") != std::string::npos);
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
        AssetManager assets(Temp.Path());
        LoadAll(assets);
        texture = assets.Database().Find<Texture>("image.bmp");
        shader = assets.Database().Find<Shader>("own.hlsl");

        const MaterialID material = assets.Database().Find<Material>("mine.mat");
        REQUIRE(SaveDocument(assets, material, assets.Get(material)));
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
        AssetManager assets(Temp.Path());
        LoadAll(assets);
        const MaterialID material = assets.Database().Find<Material>("mine.mat");

        const Material* data = assets.Find(material);
        REQUIRE(data);
        CHECK(data->Shader == shader);
        CHECK(data->Textures.at("ColorMap") == texture);
        CHECK(assets.Database().IsMissing(shader));
        CHECK(assets.Database().GetMissing(texture)->Path == "image.bmp");

        REQUIRE(SaveDocument(assets, material, *data));
        CHECK(ReadFile(materialFile) == saved);
    }

    for (const fs::path& file : moved)
        fs::rename(fs::path(file) += ".away", file);

    {
        AssetManager assets(Temp.Path());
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
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    const MaterialID material = assets.Database().Find<Material>("mine.mat");
    const TextureID texture = assets.Database().Find<Texture>("old.bmp");

    Material data = assets.Get(material);
    data.Textures["ColorMap"] = texture;
    REQUIRE(SaveDocument(assets, material, data));

    REQUIRE(assets.Rename(texture, "folder/new.bmp"));

    const auto read = FromFile(assets, material);
    REQUIRE(read);
    CHECK(read->Textures.at("ColorMap") == texture);
}

TEST_CASE_METHOD(Fixture, "Moving a texture updates the materials referencing it", "[asset editing]")
{
    Temp.Write("old.bmp", MakeImage());
    const fs::path file = Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "old.bmp" } })");
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    const TextureID texture = assets.Database().Find<Texture>("old.bmp");

    SECTION("A reference by path alone")
    {
        REQUIRE(assets.Rename(texture, "folder/new.bmp"));

        const std::string text = ReadFile(file);
        CHECK(text.find("folder/new.bmp") != std::string::npos);
        CHECK(text.find(texture.ToString()) != std::string::npos);
        CHECK(text.find("old.bmp") == std::string::npos);

        AssetManager reopened(Temp.Path());
        const auto read = FromFile(reopened, reopened.Database().Find<Material>("mine.mat"));
        REQUIRE(read);
        CHECK(read->Textures.at("ColorMap") == texture);
    }

    SECTION("A reference with an id gets the new path too")
    {
        const MaterialID material = assets.Database().Find<Material>("mine.mat");
        REQUIRE(SaveDocument(assets, material, assets.Get(material)));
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

TEST_CASE_METHOD(Fixture, "Moving a shader updates the materials referencing it", "[asset editing]")
{
    Temp.Write("old.hlsl", "");
    const fs::path file = Temp.Write("mine.mat", R"({ "shader": "old.hlsl" })");
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    const ShaderID shader = assets.Database().Find<Shader>("old.hlsl");
    REQUIRE(assets.Rename(shader, "shaders/new.hlsl"));

    AssetManager reopened(Temp.Path());
    const auto read = FromFile(reopened, reopened.Database().Find<Material>("mine.mat"));
    REQUIRE(read);
    CHECK(read->Shader == shader);
}

TEST_CASE_METHOD(Fixture, "A renamed folder keeps the references inside it working", "[asset editing]")
{
    Temp.Write("sponza/textures/arch.bmp", MakeImage());
    Temp.Write("sponza/materials/arch.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "sponza/textures/arch.bmp" } })");
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    const TextureID texture = assets.Database().Find<Texture>("sponza/textures/arch.bmp");

    fs::rename(Temp.Path() / "sponza", Temp.Path() / "renamed");
    CHECK(assets.Refresh().empty());
    LoadAll(assets);

    AssetManager reopened(Temp.Path());
    const auto read = FromFile(reopened, reopened.Database().Find<Material>("renamed/materials/arch.mat"));
    REQUIRE(read);
    CHECK(read->Textures.at("ColorMap") == texture);
}

TEST_CASE_METHOD(Fixture, "A file moved outside the editor updates the materials referencing it", "[asset editing]")
{
    const fs::path image = Temp.Write("old.bmp", MakeImage());
    Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "old.bmp" } })");
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    const TextureID texture = assets.Database().Find<Texture>("old.bmp");

    fs::create_directories(Temp.Path() / "folder");
    fs::rename(image, Temp.Path() / "folder/new.bmp");
    fs::rename(meta::PathFor(image), meta::PathFor(Temp.Path() / "folder/new.bmp"));
    CHECK(assets.Refresh().empty());
    LoadAll(assets);

    AssetManager reopened(Temp.Path());
    const auto read = FromFile(reopened, reopened.Database().Find<Material>("mine.mat"));
    REQUIRE(read);
    CHECK(read->Textures.at("ColorMap") == texture);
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
        AssetManager assets(Temp.Path());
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
            "properties": { "Roughness": 0.8 },
            "textures": { "ColorMap": "old.bmp", "NormalMap": "other.bmp", "Gone": "no/such.bmp" }
        })");
        AssetManager assets(Temp.Path());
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

    SECTION("Unsaved changes stay unsaved")
    {
        Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "properties": { "Roughness": 0.8 }, "textures": { "ColorMap": "old.bmp" } })");
        AssetManager assets(Temp.Path());
        LoadAll(assets);
        const MaterialID material = assets.Database().Find<Material>("mine.mat");

        REQUIRE(assets.Find(material));

        Material edited = assets.Get(material);
        edited.Properties["Roughness"] = 0.2f;
        assets.Edit(material) = edited;

        REQUIRE(assets.Rename(assets.Database().Find<Texture>("old.bmp"), "new.bmp"));

        CHECK(assets.Get(material) == edited);

        const auto read = FromFile(assets, material);
        REQUIRE(read);
        CHECK(read->Properties.at("Roughness").Numbers == std::vector{ 0.8f });
    }
}

TEST_CASE_METHOD(SlotFixture, "Importing an .obj makes a material for each material of its .mtl", "[asset editing]")
{
    AssetManager assets(Temp.Path());
    LoadAll(assets);
    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");

    for (const char* slot : { "textured", "plain", "glass" })
    {
        const AssetID companion = Companion(assets, mesh, slot);
        REQUIRE(companion);
        CHECK(assets.Database().GetInfo(companion)->Path == std::string("model/materials/") + slot + ".mat");
    }

    // Kept in the mesh's meta, to be found again by name
    const std::optional<AssetInfo> written = meta::Read(meta::PathFor(Temp.Path() / "model/model.obj"), AssetType::Of<Mesh>());
    REQUIRE(written);
    CHECK(written->Companions.size() == 3);
    CHECK(written->Companion("plain") == AssetID(Companion(assets, mesh, "plain")));

    const AssetID color = assets.Database().FindId("model/textures/color.bmp");
    const AssetID normal = assets.Database().FindId("model/textures/color_ddn.bmp");

    SECTION("Textures, without the gray an exporter puts next to them")
    {
        const Material* textured = assets.Find(Companion(assets, mesh, "textured"));
        REQUIRE(textured);
        CHECK(textured->Shader == assets.Database().FindId("engine/shaders/S_Lit.hlsl"));
        CHECK(textured->Settings.RenderMode == MaterialRenderMode::Opaque);
        CHECK(textured->Textures.at("ColorMap") == color);
        CHECK(textured->Textures.at("NormalMap") == normal);
        CHECK_FALSE(textured->Properties.contains("Color"));
        CHECK(textured->Properties.at("Roughness").Numbers.at(0) == Catch::Approx(1.0f - std::sqrt(7.843137f / 1000.0f)));

        // A normal map holds directions, a color map colors
        CHECK_FALSE(assets.StoredDocument(assets.As<Texture>(normal)).Srgb);
        CHECK(assets.StoredDocument(assets.As<Texture>(color)).Srgb);
        CHECK_FALSE(assets.Get(assets.As<Texture>(normal)).Settings.Srgb);
    }

    SECTION("Values only")
    {
        const Material* plain = assets.Find(Companion(assets, mesh, "plain"));
        REQUIRE(plain);
        CHECK(plain->Textures.empty());
        CHECK(plain->Properties.at("Color").Numbers == std::vector{ 1.0f, 0.0f, 0.0f, 1.0f });
        CHECK(plain->Properties.at("Roughness").Numbers.at(0) == Catch::Approx(1.0f - std::sqrt(0.1f)));

        // Left out when they are the shader's own defaults
        CHECK_FALSE(plain->Properties.contains("Metallic"));
        CHECK_FALSE(plain->Properties.contains("EmissiveColor"));
    }

    SECTION("See-through, and a texture that isn't there is only left out")
    {
        const Material* glass = assets.Find(Companion(assets, mesh, "glass"));
        REQUIRE(glass);
        CHECK(glass->Settings.RenderMode == MaterialRenderMode::Transparent);
        CHECK(glass->Properties.at("Color").Numbers.at(3) == 0.5f);
        CHECK(glass->Textures.empty());
    }
}

TEST_CASE_METHOD(SlotFixture, "Reimporting keeps edited companions and doesn't make deleted ones again", "[asset editing]")
{
    AssetManager assets(Temp.Path());
    LoadAll(assets);
    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    const std::string normalMeta = ReadFile(meta::PathFor(Temp.Path() / "model/textures/color_ddn.bmp"));
    const AssetID plain = Companion(assets, mesh, "plain");
    REQUIRE(plain);

    Temp.Write("model/materials/textured.mat", kMainMaterial);
    REQUIRE(assets.Delete(plain));

    Temp.Write("model/model.mtl", std::string(kSlotsMtl) + "\nnewmtl wood\nKd 0 1 0\n");
    REQUIRE(assets.Reimport(mesh));

    CHECK(ReadMaterial("textured") == kMainMaterial);
    CHECK_FALSE(fs::exists(Temp.Path() / "model/materials/plain.mat"));
    CHECK(fs::exists(Temp.Path() / "model/materials/wood.mat"));
    CHECK(ReadFile(meta::PathFor(Temp.Path() / "model/textures/color_ddn.bmp")) == normalMeta);

    // The deleted one stays recorded, which is what keeps it from being made again
    const AssetInfo* info = assets.Database().GetInfo(mesh);
    CHECK(info->Companions.size() == 4);
    CHECK(info->Companion("plain") == plain);
    CHECK_FALSE(assets.Database().GetInfo(plain));
    CHECK(assets.Database().GetInfo(info->Companion("wood"))->Path == "model/materials/wood.mat");
}

TEST_CASE_METHOD(SlotFixture, "A file at a companion's path is adopted, not overwritten", "[asset editing]")
{
    Temp.Write("model/materials/plain.mat", kMainMaterial);
    AssetManager assets(Temp.Path());
    LoadAll(assets);
    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");

    // Its own, with the guids its import added
    CHECK(nlohmann::json::parse(ReadMaterial("plain")).at("properties") == nlohmann::json::parse(kMainMaterial).at("properties"));
    CHECK(AssetID(Companion(assets, mesh, "plain")) == assets.Database().FindId("model/materials/plain.mat"));
    CHECK(assets.Database().GetInfo(mesh)->Companions.size() == 3);
}

TEST_CASE_METHOD(Fixture, "Engine meshes have no companions", "[asset editing]")
{
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    const AssetID cube = assets.Database().FindId("engine/meshes/SM_Cube.obj");
    REQUIRE(cube);
    CHECK(assets.Database().GetInfo(cube)->Companions.empty());
    CHECK(AssetTraits<Mesh>::Companions(assets.Get(assets.As<Mesh>(cube)), *assets.Database().GetInfo(cube), assets).empty());

    for (const AssetInfo* info : assets.Database().ListAll())
        CHECK_FALSE(info->Path.starts_with("engine/meshes/materials/"));
}

TEST_CASE_METHOD(Fixture, "A missing reference keeps the type it was read as", "[asset editing]")
{
    const fs::path textureFile = Temp.Write("image.bmp", MakeImage());
    Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp", "NormalMap": "no/such.bmp" } })");
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    const MaterialID material = assets.Database().Find<Material>("mine.mat");
    const TextureID gone = assets.Get(material).Textures.at("NormalMap");

    CHECK(assets.Database().IsMissing(gone));
    CHECK(assets.Database().As<Texture>(gone) == gone);
    CHECK_FALSE(assets.Database().As<Mesh>(gone));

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
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    const Material* data = assets.Find(assets.Database().Find<Material>("mine.mat"));
    REQUIRE(data);
    CHECK(data->Textures.empty());
}

TEST_CASE_METHOD(Fixture, "Loading a material writes the guids of what it finds by path", "[asset editing]")
{
    const fs::path file = Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp" } })");
    Temp.Write("image.bmp", MakeImage());
    AssetManager assets(Temp.Path());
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
    AssetManager assets(Temp.Path());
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
    AssetManager assets(Temp.Path());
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
        AssetManager first(Temp.Path());
        texture = first.Database().Find<Texture>("old.bmp");
        REQUIRE(first.Find(first.Database().Find<Material>("mine.mat")));
    }

    fs::create_directories(Temp.Path() / "folder");
    fs::rename(image, Temp.Path() / "folder/new.bmp");
    fs::rename(meta::PathFor(image), meta::PathFor(Temp.Path() / "folder/new.bmp"));

    const AssetManager second(Temp.Path());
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

    AssetManager assets(Temp.Path());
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
        std::ignore = assets.TakeChanges<Mesh>();

        Temp.Write("new/file.obj", kTriangleObj);
        CHECK(assets.Refresh().empty());
        LoadAll(assets);

        const MeshID added = assets.Database().Find<Mesh>("new/file.obj");
        REQUIRE(added);
        CHECK(assets.Find(added));
        CHECK(assets.TakeChanges<Mesh>().Added == std::vector<MeshID>{ added });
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
        CHECK(assets.ReimportChanged() == std::vector<AssetID>{ movedId });
        CHECK(assets.Get(movedId).Bounds.Max.x == 3.0f);
    }

    SECTION("A deleted file is removed, and its asset is gone")
    {
        REQUIRE(assets.Find(goneId));
        std::ignore = assets.TakeChanges<Mesh>();

        fs::remove(gone);

        const std::vector<AssetID> removed = assets.Refresh();
        LoadAll(assets);

        CHECK(removed == std::vector<AssetID>{ goneId });
        CHECK(assets.Database().GetInfo(goneId) == nullptr);
        CHECK_FALSE(assets.Database().Find<Mesh>("gone.obj"));
        CHECK(assets.Find(goneId) == nullptr);
        CHECK(assets.TakeChanges<Mesh>().Removed == std::vector<MeshID>{ goneId });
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

    AssetManager assets(Temp.Path());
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
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    SECTION("Work right away, on the engine's shader")
    {
        const MaterialID id = assets.Create<Material>("folder/new.mat", materials::New(assets.Database()));

        REQUIRE(id);
        CHECK(fs::exists(Temp.Path() / "folder/new.mat"));
        CHECK(fs::exists(Temp.Path() / "folder/new.mat.meta"));
        CHECK(assets.Database().GetInfo(id)->Type.Is<Material>());
        REQUIRE(assets.Find(id));
        CHECK(assets.Get(id).Shader == assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl"));
        CHECK(assets.Get(id).Properties.at("Color").Numbers == std::vector{ 1.0f, 1.0f, 1.0f, 1.0f });
        CHECK(assets.Get(id) == assets.StoredDocument(id));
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
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    SECTION("Compile right away, with properties to set")
    {
        const ShaderID id = assets.CreateFile<Shader>("folder/new.hlsl", shaders::kNewSource);

        REQUIRE(id);
        CHECK(fs::exists(Temp.Path() / "folder/new.hlsl.meta"));
        CHECK(assets.Database().GetInfo(id)->Type.Is<Shader>());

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
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    // The extension has to be one of the type
    const Scene scene;
    CHECK_FALSE(assets.Create<Scene>("x.mat", scene));
    CHECK_FALSE(fs::exists(Temp.Path() / "x.mat"));

    CHECK_FALSE(assets.Create<Material>("x.scene", materials::New(assets.Database())));
    CHECK_FALSE(fs::exists(Temp.Path() / "x.scene"));
}

TEST_CASE_METHOD(Fixture, "A save that fails leaves the file as it was", "[asset editing]")
{
    Temp.Write("mine.mat", kMainMaterial);
    Temp.Write("level.scene", R"({ "version": 1, "entities": [ { "name": "Old" } ] })");

    // Opened once, for the files to have the guids and ids that opening writes
    { AssetManager first(Temp.Path()); }

    // A folder in the temporary file's place makes the write fail
    fs::create_directories(Temp.Path() / "mine.mat.saving");
    fs::create_directories(Temp.Path() / "level.scene.saving");

    const LogCounter errors(LogLevel::Error, "Can't write");
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    const std::string materialBefore = ReadFile(Temp.Path() / "mine.mat");
    const std::string sceneBefore = ReadFile(Temp.Path() / "level.scene");
    const int atStart = errors.Count();

    SECTION("A material")
    {
        const MaterialID id = assets.Database().Find<Material>("mine.mat");
        CHECK_FALSE(SaveDocument(assets, id, Material{}));
        CHECK(errors.Count() == atStart + 1);
        CHECK(ReadFile(Temp.Path() / "mine.mat") == materialBefore);
    }

    SECTION("A scene")
    {
        const SceneID id = assets.Database().Find<Scene>("level.scene");
        CHECK_FALSE(SaveDocument(assets, id, Scene{}));
        CHECK(errors.Count() == atStart + 1);
        CHECK(ReadFile(Temp.Path() / "level.scene") == sceneBefore);
    }

    SECTION("An edit that can't be saved stays unsaved")
    {
        const MaterialID id = assets.Database().Find<Material>("mine.mat");
        assets.Edit(id).Properties["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };

        CHECK_FALSE(assets.Save(id));
        CHECK(assets.IsUnsaved(id));

        // A failed write took the folder away with the temporary file it was in the way as
        fs::create_directories(Temp.Path() / "mine.mat.saving");
        CHECK_FALSE(assets.SaveAll());
        CHECK(assets.HasUnsaved());
        CHECK(ReadFile(Temp.Path() / "mine.mat") == materialBefore);
    }
}

TEST_CASE_METHOD(Fixture, "Saving leaves no temporary file", "[asset editing]")
{
    Temp.Write("mine.mat", kMainMaterial);
    AssetManager assets(Temp.Path());
    LoadAll(assets);
    const MaterialID id = assets.Database().Find<Material>("mine.mat");

    Material data = assets.Get(id);
    data.Properties["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };

    REQUIRE(SaveDocument(assets, id, data));
    CHECK_FALSE(fs::exists(Temp.Path() / "mine.mat.saving"));
    CHECK(assets.StoredDocument(id).Properties.at("Color") == data.Properties.at("Color"));
    CHECK(assets.Get(id).Properties.at("Color") == data.Properties.at("Color"));
}

TEST_CASE_METHOD(Fixture, "Renaming moves the file and its meta", "[asset editing]")
{
    Temp.Write("a.obj", kTriangleObj);
    Temp.Write("taken.obj", kTriangleObj);
    AssetManager assets(Temp.Path());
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
        CHECK(AssetManager(Temp.Path()).Database().Find<Mesh>("b.obj") == id);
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
    AssetManager assets(Temp.Path());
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
    AssetManager assets(Temp.Path());
    LoadAll(assets);
    const MaterialID id = engine_materials::Default(assets.Database());

    REQUIRE(assets.Database().GetInfo(id)->ReadOnly);
    CHECK(assets.Database().GetFilePath(id).empty());
    CHECK_FALSE(assets.Rename(id, "mine.mat"));
    CHECK_FALSE(assets.Delete(id));
    CHECK_FALSE(SaveDocument(assets, id, Material{}));
    CHECK_FALSE(assets.Save(id));
    CHECK(assets.Database().GetInfo(id));
}

TEST_CASE_METHOD(Fixture, "Editing a material changes it in memory, and not its file", "[asset editing]")
{
    const fs::path file = Temp.Write("mine.mat", kMainMaterial);
    Temp.Write("image.bmp", MakeImage());

    AssetManager assets(Temp.Path());
    LoadAll(assets);
    const MaterialID id = assets.Database().Find<Material>("mine.mat");
    const std::string fileBefore = ReadFile(file);
    std::ignore = assets.TakeChanges<Material>();

    Material data = assets.Get(id);

    SECTION("Settings, properties and textures")
    {
        data.Settings.Cull = CullMode::None;
        data.Properties["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
        data.Textures["ColorMap"] = assets.Database().Find<Texture>("image.bmp");

        assets.Edit(id) = data;

        CHECK(assets.Get(id) == data);
        CHECK(assets.Get(id).Settings.Cull == CullMode::None);
        CHECK(ReadFile(file) == fileBefore);
        CHECK(assets.TakeChanges<Material>().Changed == std::vector<MaterialID>{ id });
    }

    SECTION("The file still says what was saved")
    {
        data.Properties["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
        assets.Edit(id) = data;

        CHECK(assets.StoredDocument(id).Properties.at("Color") != data.Properties.at("Color"));
    }

    SECTION("Saving is what a new manager sees")
    {
        data.Properties["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
        assets.Edit(id) = data;
        REQUIRE(assets.Save(id));

        AssetManager reopened(Temp.Path());
        LoadAll(reopened);
        CHECK(reopened.Get(id).Properties.at("Color") == data.Properties.at("Color"));
    }

    SECTION("Importing it again gets back what was saved")
    {
        data.Properties["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
        assets.Edit(id) = data;

        REQUIRE(assets.Revert(id));
        CHECK(assets.Get(id) == assets.StoredDocument(id));
        CHECK_FALSE(assets.IsUnsaved(id));
    }
}

TEST_CASE_METHOD(Fixture, "Importing a texture again takes the settings from its meta", "[asset editing]")
{
    const fs::path file = Temp.Write("image.bmp", MakeImage());
    Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "image.bmp" } })");

    AssetManager assets(Temp.Path());
    LoadAll(assets);
    const TextureID id = assets.Database().Find<Texture>("image.bmp");

    SECTION("Saved settings are kept for next time")
    {
        REQUIRE(SaveDocument(assets, id, TextureSettings{ .FlipY = true }));

        CHECK(assets.Database().GetInfo(id)->Settings.at("flipY") == true);
        CHECK(AssetManager(Temp.Path()).Database().GetInfo(id)->Settings.at("flipY") == true);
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
        REQUIRE(SaveDocument(assets, id, TextureSettings{ .Srgb = false }));
        CHECK(assets.Get(assets.Database().Find<Material>("mine.mat")).Textures.at("ColorMap") == id);
    }
}

TEST_CASE_METHOD(Fixture, "A shader that failed to import works once it is fixed", "[asset editing]")
{
    const fs::path shaderFile = Temp.Write("mine.hlsl", "this does not compile");
    Temp.Write("helper.hlsli", "#define HELPER_VALUE 1.0\n");
    Temp.Write("mine.mat", R"({ "shader": "mine.hlsl" })");

    AssetManager assets(Temp.Path());
    LoadAll(assets);
    const ShaderID shader = assets.Database().Find<Shader>("mine.hlsl");

    REQUIRE_FALSE(assets.Find(shader));

    Temp.Write("mine.hlsl", std::string(kShaderHeader) + std::string(kShaderFooter));
    Touch(shaderFile);

    CHECK(Contains(assets.ReimportChanged(), AssetID(shader)));

    const Shader* fixed = assets.Find(shader);
    REQUIRE(fixed);
    CHECK(fixed->Interface.Properties.contains(PropertyId("Amount")));
}

TEST_CASE_METHOD(Fixture, "A cutout material is written back as a cutout", "[asset editing]")
{
    Temp.Write("leaves.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "renderMode": "cutout", "properties": { "AlphaCutoff": 0.3 } })");
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    const MaterialID id = assets.Database().Find<Material>("leaves.mat");
    CHECK(assets.Get(id).Settings.RenderMode == MaterialRenderMode::Cutout);
    CHECK(assets.Get(id).Properties.at("AlphaCutoff").Numbers == std::vector{ 0.3f });
    CHECK(assets.WriteDocument<Material>(assets.Get(id)).find(R"("renderMode": "cutout")") != std::string::npos);
}

TEST_CASE_METHOD(SlotFixture, "An .mtl alpha mask makes a cutout material", "[asset editing]")
{
    Temp.Write("model/model.mtl", std::string(kSlotsMtl) + "\nnewmtl leaves\nmap_Kd textures/color.bmp\nmap_d textures/color_mask.bmp\n");
    Temp.Write("model/model.obj", std::string(kSlotsObj) + "usemtl leaves\nf 1 2 3\n");
    AssetManager assets(Temp.Path());
    LoadAll(assets);

    const MeshID mesh = assets.Database().Find<Mesh>("model/model.obj");
    REQUIRE(assets.Database().GetInfo(mesh)->Companions.size() == 4);

    CHECK(assets.Get(Companion(assets, mesh, "leaves")).Settings.RenderMode == MaterialRenderMode::Cutout);
    CHECK(assets.Get(Companion(assets, mesh, "plain")).Settings.RenderMode == MaterialRenderMode::Opaque);
}
