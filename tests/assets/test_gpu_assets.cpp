#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/assets/gpu/gpu_assets.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>

#include "support/asset_loading.hpp"
#include "support/fake_gpu.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::FakeGpuResourceManager;
using crimson::tests::LoadAll;
using crimson::tests::SaveImportSettings;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace fs = std::filesystem;

namespace
{
    constexpr std::string_view kTriangleObj = "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n";
    constexpr std::string_view kLitMaterial = R"({ "shader": "engine/shaders/S_Lit.hlsl" })";

    // A shader with a property and a texture with defaults of their own
    constexpr std::string_view kAnnotatedShader = R"(
#include "crimson/bindings.hlsli"

cbuffer MaterialBlock : register(b0, space1)
{
    float Amount; // @default 0.25
    float Other; // @default 0.75
};

Texture2D Bumps : register(t0, space1); // @default normal

float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return Amount * Other * Bumps.Sample(LinearWrap, float2(0, 0)); }
)";

    // A vector, an int and a float, each with a default
    constexpr std::string_view kTypedShader = R"(
#include "crimson/bindings.hlsli"

cbuffer MaterialBlock : register(b0, space1)
{
    float4 Tint; // @default 1 1 1 1
    int Count; // @default 2
    float Amount; // @default 0.25
    float2 Tiling; // @default 1 1
    float3 Edge; // @default 1 1 1
    float3x3 Turn;
};

float4 VSMain(float3 position : POSITION) : SV_Position { return float4(mul(Turn, position), 1.0); }
float4 PSMain() : SV_Target { return Tint * Count * Amount * Tiling.x * Edge.x; }
)";

    constexpr std::string_view kOwnShader = R"(
#include "crimson/bindings.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)";

    // A 1x1 uncompressed BMP, as PNGs are hard to write out by hand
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

    // The file times can be too coarse to tell two quick saves apart, so the change is made to look later
    void Touch(const fs::path& file, std::chrono::seconds ahead = std::chrono::seconds(2))
    {
        fs::last_write_time(file, fs::last_write_time(file) + ahead);
    }

    float FloatProperty(const FakeGpuResourceManager& gpu, MaterialHandle material, const std::string& name)
    {
        const std::span<const std::byte> bytes = gpu.Materials.at(material.GetRaw()).Property(name);
        REQUIRE(bytes.size() == sizeof(float));

        float value = 0.0f;
        std::memcpy(&value, bytes.data(), sizeof(float));
        return value;
    }

    // The files of the project, there before the assets are scanned
    struct ProjectFiles
    {
        TempFolder Temp;

        ProjectFiles()
        {
            Temp.Write("image.bmp", MakeImage());
            Temp.Write("tri.obj", kTriangleObj);
            Temp.Write("mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "vectors": { "Color": [1, 0, 0, 1] }, "textures": { "ColorMap": "image.bmp" } })");
            Temp.Write("plain.mat", kLitMaterial);
            Temp.Write("annotated.hlsl", kAnnotatedShader);
            Temp.Write("bumped.mat", R"({ "shader": "annotated.hlsl", "floats": { "Other": 0.5 } })");
        }
    };

    struct Fixture : ProjectFiles
    {
        FakeGpuResourceManager Gpu;
        ProjectRuntime Runtime{ GetEngineResources(), RegisterEngineTypes, Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        GpuAssets Resources{ Assets, Gpu };

        TextureID Image = Assets.Database().Find<Texture>("image.bmp");
        MeshID Triangle = Assets.Database().Find<Mesh>("tri.obj");
        MaterialID Mine = Assets.Database().Find<Material>("mine.mat");
        MaterialID Plain = Assets.Database().Find<Material>("plain.mat");
        MaterialID Bumped = Assets.Database().Find<Material>("bumped.mat");

        // Drawing and the GPU copies never load, so the cases load what the project has
        Fixture() { LoadAll(Assets); }

        [[nodiscard]] const FakeGpuResourceManager::MaterialRecord& Record(MaterialID id) const { return Gpu.Materials.at(Resources.Get(id).GetRaw()); }

        [[nodiscard]] static size_t IndexOf(const std::vector<std::string>& order, std::string_view what, size_t from = 0)
        {
            const auto found = std::find(order.begin() + static_cast<std::ptrdiff_t>(from), order.end(), what);
            return static_cast<size_t>(found - order.begin());
        }
    };
}

TEST_CASE_METHOD(Fixture, "The first sync makes the GPU copy of everything that was added", "[gpu assets]")
{
    CHECK(Gpu.LiveMaterials == 0);
    CHECK_FALSE(Resources.Get(Image));

    Resources.Sync();

    CHECK(Resources.Get(Image));
    CHECK(Resources.Get(Triangle).VertexBuffer);
    CHECK(Resources.Get(Triangle).IndexBuffer);
    CHECK(Resources.Get(Triangle).SubMeshes.size() == 1);
    CHECK(Resources.Get(Triangle).MaterialSlots == std::vector<std::string>{ "default" });
    CHECK(Resources.Get(Mine));
    CHECK(Resources.Get(Assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl")));

    CHECK(Gpu.LiveMaterials > 0);
    CHECK(Gpu.LiveShaders > 0);
    CHECK(Gpu.LiveTextures > 0);

    // Taken, so a second sync has nothing to do
    const int materials = Gpu.LiveMaterials;
    Resources.Sync();
    CHECK(Gpu.LiveMaterials == materials);
}

TEST_CASE_METHOD(Fixture, "An extracted sub-asset is still drawn as itself", "[gpu assets]")
{
    Temp.Write("model.obj", "mtllib model.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl red\nf 1 2 3\n");
    Temp.Write("model.mtl", "newmtl red\nKd 1 0 0\n");
    Assets.Refresh();
    LoadAll(Assets);

    const MeshID mesh = Assets.Database().Find<Mesh>("model.obj");
    const MaterialID red = Assets.Database().As<Material>(Assets.Database().Output(mesh, "red"));
    REQUIRE(red);

    Resources.Sync();

    const MaterialHandle missing = Resources.Get(engine_materials::Missing(Assets.Database()));
    const MaterialHandle sub = Resources.Get(red);
    REQUIRE(sub);
    REQUIRE(sub != missing);

    const AssetID extracted = Assets.Extract(red, "red.mat");
    REQUIRE(extracted);
    Resources.Sync();

    // What holds the sub-asset's id, like a scene that was loaded before, still draws the sub-asset, and not the missing
    // material or the file
    const MaterialHandle file = Resources.Get(Assets.As<Material>(extracted));
    REQUIRE(file);
    CHECK(file != missing);
    CHECK(Resources.Get(red) == sub);
    CHECK(Resources.Get(red) != missing);
    CHECK(Resources.Get(red) != file);
}

TEST_CASE_METHOD(Fixture, "Materials that share a shader share its GPU copy", "[gpu assets]")
{
    Resources.Sync();

    const MaterialHandle mine = Resources.Get(Mine);
    const MaterialHandle plain = Resources.Get(Plain);

    CHECK(mine != plain);
    CHECK(Record(Mine).Shader == Record(Plain).Shader);
    CHECK(Record(Mine).Shader == Resources.Get(Assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl")));
}

TEST_CASE_METHOD(Fixture, "What isn't there gives a fallback", "[gpu assets]")
{
    Resources.Sync();

    const MaterialHandle missing = Resources.Get(engine_materials::Missing(Assets.Database()));
    REQUIRE(missing);

    SECTION("A material that isn't there is the missing one")
    {
        CHECK(Resources.Get(MaterialID{}) == missing);
        CHECK(Resources.Get(Assets.As<Material>(AssetID::Generate())) == missing);
        CHECK(Resources.Get(Mine) != missing);
    }

    SECTION("The missing material is the one that says so, and no other is")
    {
        CHECK(Resources.IsMissing(missing));
        CHECK(Resources.IsMissing(Resources.Get(Assets.As<Material>(AssetID::Generate()))));
        CHECK_FALSE(Resources.IsMissing(Resources.Get(Mine)));
        CHECK_FALSE(Resources.IsMissing(Resources.Get(Plain)));
        CHECK_FALSE(Resources.IsMissing(MaterialHandle::Invalid()));
    }

    SECTION("A texture and a shader that aren't there are invalid, and a mesh draws nothing")
    {
        CHECK_FALSE(Resources.Get(TextureID{}));
        CHECK_FALSE(Resources.Get(ShaderID{}));
        CHECK_FALSE(Resources.Get(MeshID{}).VertexBuffer);
        CHECK(Resources.Get(MeshID{}).SubMeshes.empty());
    }

    SECTION("A material whose shader doesn't compile is the missing one too")
    {
        Temp.Write("broken.hlsl", "this does not compile");
        Temp.Write("broken.mat", R"({ "shader": "broken.hlsl" })");

        const LogCounter errors(LogLevel::Error, "shader not found or failed to load");
        Assets.Refresh();
        LoadAll(Assets);
        Resources.Sync();

        CHECK(Resources.Get(Assets.Database().Find<Material>("broken.mat")) == missing);
        CHECK(errors.Count() == 1);
    }
}

TEST_CASE_METHOD(Fixture, "A material is made from its shader, its values and its textures", "[gpu assets]")
{
    Resources.Sync();

    const auto& record = Record(Mine);
    CHECK(record.Shader == Resources.Get(Assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl")));
    CHECK(record.Settings == MaterialSettings{});
    CHECK(record.Property("Color").size() == sizeof(glm::vec4));
    CHECK(record.Texture("ColorMap") == Resources.Get(Image));

    SECTION("A missing texture only loses the texture")
    {
        Temp.Write("lost.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "Albedo": "nope.bmp" } })");
        Assets.Refresh();
        LoadAll(Assets);
        Resources.Sync();

        const MaterialID lost = Assets.Database().Find<Material>("lost.mat");
        REQUIRE(Resources.Get(lost));
        CHECK_FALSE(Record(lost).Texture("Albedo"));
    }

    SECTION("A texture that doesn't import doesn't give the material a handle")
    {
        Temp.Write("bad.bmp", "not an image");
        Temp.Write("badly.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "textures": { "ColorMap": "bad.bmp" } })");
        Assets.Refresh();
        LoadAll(Assets);
        Resources.Sync();

        const MaterialID badly = Assets.Database().Find<Material>("badly.mat");
        REQUIRE(Resources.Get(badly));
        CHECK_FALSE(Record(badly).Texture("ColorMap"));
    }
}

TEST_CASE_METHOD(Fixture, "A texture's settings pick its format and its mips", "[gpu assets]")
{
    Resources.Sync();

    SECTION("sRGB on is the default")
    {
        AssetChangeReader<Texture> textureChanges = Assets.ReadChanges<Texture>();
        std::ignore = textureChanges.Take();
        REQUIRE(SaveImportSettings(Assets, Image, TextureImporter{ .Srgb = true }));
        Resources.Sync();
        CHECK(Gpu.LastTextureInfo.Format == TextureFormat::RGBA8Srgb);
    }

    SECTION("Turning it off")
    {
        REQUIRE(SaveImportSettings(Assets, Image, TextureImporter{ .Srgb = false }));
        Resources.Sync();
        CHECK(Gpu.LastTextureInfo.Format == TextureFormat::RGBA8);
    }

    SECTION("A 1x1 image can only have one level, whatever the setting says")
    {
        REQUIRE(SaveImportSettings(Assets, Image, TextureImporter{ .GenerateMips = true }));
        Resources.Sync();
        CHECK(Gpu.LastTextureInfo.MipLevels == 1);
        CHECK(Gpu.LastTextureInfo.Width == 1);
        CHECK(Gpu.LastTextureInfo.Height == 1);
    }
}

TEST_CASE_METHOD(Fixture, "A material starts from what its shader declares", "[gpu assets]")
{
    Resources.Sync();

    const MaterialHandle handle = Resources.Get(Bumped);
    REQUIRE(handle);

    CHECK(FloatProperty(Gpu, handle, "Amount") == 0.25f);
    CHECK(FloatProperty(Gpu, handle, "Other") == 0.5f);

    // The slot is left unset, and the backend's flat normal map stands in for it
    CHECK_FALSE(Record(Bumped).Texture("Bumps"));

    SECTION("Assigning a texture and clearing it again leaves the slot to the backend's default")
    {
        Material data = Assets.Get(Bumped);
        data.Textures["Bumps"] = Image;
        Assets.Patch(Bumped, [&](Material& asset) { asset = data; });
        Resources.Sync();

        CHECK(Resources.Get(Bumped) == handle);
        CHECK(Record(Bumped).Texture("Bumps") == Resources.Get(Image));

        data.Textures.clear();
        Assets.Patch(Bumped, [&](Material& asset) { asset = data; });
        Resources.Sync();

        CHECK_FALSE(Record(Bumped).Texture("Bumps"));
    }

    SECTION("Removing a property from the material goes back to its default")
    {
        Material data = Assets.Get(Bumped);
        data.Floats.erase("Other");
        Assets.Patch(Bumped, [&](Material& asset) { asset = data; });
        Resources.Sync();

        CHECK(FloatProperty(Gpu, handle, "Other") == 0.75f);
    }
}

TEST_CASE_METHOD(Fixture, "A value is converted to the type of its property", "[gpu assets]")
{
    Temp.Write("typed.hlsl", kTypedShader);
    Temp.Write("right.mat", R"({ "shader": "typed.hlsl", "floats": { "Count": 3.6, "Amount": 0.5 }, "vectors": { "Tint": [1, 2, 3, 4], "Tiling": [0.5, 0.25, 0, 0], "Edge": [3, 2, 1, 0] } })");
    Temp.Write("wrong.mat", R"({ "shader": "typed.hlsl", "floats": { "Tint": 0.5 }, "vectors": { "Amount": [2, 3, 4, 5], "Turn": [1, 1, 1, 1] } })");
    Temp.Write("both.mat", R"({ "shader": "typed.hlsl", "floats": { "Tint": 0.5, "Amount": 0.5 }, "vectors": { "Tint": [1, 2, 3, 4], "Amount": [2, 3, 4, 5] } })");
    Assets.Refresh();
    LoadAll(Assets);

    const LogCounter kinds(LogLevel::Warn, "so its value belongs in the material's");
    const LogCounter matrices(LogLevel::Warn, "'Turn' is a matrix");
    const LogCounter rightOnes(LogLevel::Warn, "right.mat");
    Resources.Sync();

    const MaterialID right = Assets.Database().Find<Material>("right.mat");
    const MaterialID wrong = Assets.Database().Find<Material>("wrong.mat");
    const MaterialID both = Assets.Database().Find<Material>("both.mat");

    const auto floatsOf = [](std::span<const std::byte> bytes)
    {
        std::vector<float> values(bytes.size() / sizeof(float));
        std::memcpy(values.data(), bytes.data(), values.size() * sizeof(float));
        return values;
    };

    SECTION("It takes the numbers it has, and an int is rounded")
    {
        CHECK(floatsOf(Record(right).Property("Tint")) == std::vector{ 1.0f, 2.0f, 3.0f, 4.0f });
        CHECK(floatsOf(Record(right).Property("Edge")) == std::vector{ 3.0f, 2.0f, 1.0f });
        CHECK(floatsOf(Record(right).Property("Tiling")) == std::vector{ 0.5f, 0.25f });
        CHECK(floatsOf(Record(right).Property("Amount")) == std::vector{ 0.5f });

        int32_t count = 0;
        std::memcpy(&count, Record(right).Property("Count").data(), sizeof(count));
        CHECK(count == 4);

        CHECK(rightOnes.Count() == 0);
    }

    SECTION("One of the other kind is still used, with the default for the missing numbers")
    {
        CHECK(floatsOf(Record(wrong).Property("Tint")) == std::vector{ 0.5f, 1.0f, 1.0f, 1.0f });
        CHECK(floatsOf(Record(wrong).Property("Amount")) == std::vector{ 2.0f });
    }

    SECTION("Unless the material has the name as the right kind too")
    {
        CHECK(floatsOf(Record(both).Property("Tint")) == std::vector{ 1.0f, 2.0f, 3.0f, 4.0f });
        CHECK(floatsOf(Record(both).Property("Amount")) == std::vector{ 0.5f });
    }

    SECTION("Each is warned about once for a material, however often it is updated")
    {
        // Tint and Amount, of two materials
        CHECK(kinds.Count() == 4);
        CHECK(matrices.Count() == 1);

        for (int i = 0; i < 3; ++i)
        {
            Assets.Patch(wrong, [&](Material& asset) { asset.Floats["Count"] = static_cast<float>(i); });
            Resources.Sync();
        }

        CHECK(kinds.Count() == 4);
        CHECK(matrices.Count() == 1);
        CHECK(Record(both).Updates == 0);
    }
}

TEST_CASE_METHOD(Fixture, "An edit of a material updates it in place", "[gpu assets]")
{
    Resources.Sync();

    const MaterialHandle handle = Resources.Get(Plain);
    const int liveMaterials = Gpu.LiveMaterials;
    const auto destroyed = std::ranges::count(Gpu.DestroyOrder, "material");

    SECTION("Settings and properties keep the handle")
    {
        Material data = Assets.Get(Plain);
        data.Cull = CullMode::None;
        data.Vectors["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };

        Assets.Patch(Plain, [&](Material& asset) { asset = data; });

        // Panels edit in the middle of a frame, when the GPU's copy has to stay as it is
        CHECK(Record(Plain).Settings.Cull == CullMode::Back);

        Resources.Sync();

        CHECK(Resources.Get(Plain) == handle);
        CHECK(Record(Plain).Settings.Cull == CullMode::None);
        CHECK(Record(Plain).Property("Color").size() == sizeof(glm::vec4));

        // However many things changed, it is one whole update
        CHECK(Record(Plain).Updates == 1);
    }

    SECTION("A color dragged every frame never rebuilds the material")
    {
        for (int i = 0; i < 10; ++i)
        {
            Assets.Patch(Plain, [&](Material& asset) { asset.Vectors["Color"] = { 0.1f * static_cast<float>(i), 0.0f, 0.0f, 1.0f }; });
            Resources.Sync();
        }

        CHECK(Resources.Get(Plain) == handle);
        CHECK(Gpu.LiveMaterials == liveMaterials);
        CHECK(std::ranges::count(Gpu.DestroyOrder, "material") == destroyed);
    }

    SECTION("Textures can be set and cleared")
    {
        Assets.Patch(Plain, [&](Material& asset) { asset.Textures["ColorMap"] = Image; });
        Resources.Sync();
        CHECK(Record(Plain).Texture("ColorMap") == Resources.Get(Image));

        Assets.Patch(Plain, [&](Material& asset) { asset.Textures.clear(); });
        Resources.Sync();
        CHECK_FALSE(Record(Plain).Texture("ColorMap"));
    }

    SECTION("Another shader needs a new material")
    {
        Temp.Write("own.hlsl", kOwnShader);
        Assets.Refresh();
        LoadAll(Assets);
        Resources.Sync();

        Assets.Patch(Plain, [&](Material& asset) { asset.Shader = Assets.Database().Find<Shader>("own.hlsl"); });
        Resources.Sync();

        CHECK(Resources.Get(Plain) != handle);
        CHECK(Record(Plain).Shader == Resources.Get(Assets.Database().Find<Shader>("own.hlsl")));
        CHECK(Gpu.LiveMaterials == liveMaterials);
    }

    SECTION("A shader that can't import is the missing material until it is changed back")
    {
        Temp.Write("broken.hlsl", "this does not compile");
        Assets.Refresh();
        LoadAll(Assets);
        Resources.Sync();

        const ShaderID before = Assets.Get(Plain).Shader;
        Assets.Patch(Plain, [&](Material& asset) { asset.Shader = Assets.Database().Find<Shader>("broken.hlsl"); });
        Resources.Sync();

        CHECK(Resources.Get(Plain) == Resources.Get(engine_materials::Missing(Assets.Database())));

        Assets.Patch(Plain, [&](Material& asset) { asset.Shader = before; });
        Resources.Sync();
        CHECK(Resources.Get(Plain) != Resources.Get(engine_materials::Missing(Assets.Database())));
    }
}

TEST_CASE_METHOD(Fixture, "A texture imported again is pointed at by what uses it, before the old one goes", "[gpu assets]")
{
    Resources.Sync();

    const TextureHandle before = Resources.Get(Image);
    REQUIRE(Record(Mine).Texture("ColorMap") == before);
    const MaterialHandle material = Resources.Get(Mine);

    const size_t destroyedBefore = Gpu.DestroyOrder.size();

    REQUIRE(SaveImportSettings(Assets, Image, TextureImporter{ .FlipY = true }));

    // Not until the sync
    CHECK(Resources.Get(Image) == before);

    Resources.Sync();

    const TextureHandle after = Resources.Get(Image);
    CHECK(after != before);
    CHECK(Record(Mine).Texture("ColorMap") == after);
    CHECK(Gpu.TexturesFreedWhileUsed == 0);
    CHECK(IndexOf(Gpu.DestroyOrder, "texture", destroyedBefore) < Gpu.DestroyOrder.size());

    // The material followed the texture in place, rather than being made again
    CHECK(Resources.Get(Mine) == material);
}

TEST_CASE_METHOD(Fixture, "A texture that goes leaves the slot empty, and one that comes back fills it", "[gpu assets]")
{
    Temp.Write("bumped2.mat", R"({ "shader": "annotated.hlsl", "textures": { "Bumps": "image.bmp" } })");
    Assets.Refresh();
        LoadAll(Assets);
    Resources.Sync();

    const MaterialID bumped = Assets.Database().Find<Material>("bumped2.mat");
    const TextureHandle texture = Resources.Get(Image);
    REQUIRE(Record(bumped).Texture("Bumps") == texture);

    const fs::path file = Temp.Path() / "image.bmp";
    fs::remove(file);
    Assets.Refresh();
        LoadAll(Assets);
    Resources.Sync();

    // The slot is left to the shader's own default, and the material still names the texture
    CHECK_FALSE(Record(bumped).Texture("Bumps"));
    CHECK(Assets.Get(bumped).Textures.at("Bumps") == Image);
    CHECK_FALSE(Resources.Get(Image));
    CHECK(Gpu.TexturesFreedWhileUsed == 0);

    // Back, next to its meta, it is the same asset again
    Temp.Write("image.bmp", MakeImage());
    Assets.Refresh();
        LoadAll(Assets);
    Resources.Sync();

    CHECK(Resources.Get(Image));
    CHECK(Record(bumped).Texture("Bumps") == Resources.Get(Image));
}

TEST_CASE_METHOD(Fixture, "A shader imported again recreates its materials before the old one goes", "[gpu assets]")
{
    const fs::path shaderFile = Temp.Path() / "annotated.hlsl";

    Resources.Sync();

    const ShaderID shader = Assets.Database().Find<Shader>("annotated.hlsl");
    const ShaderHandle shaderBefore = Resources.Get(shader);
    const MaterialHandle before = Resources.Get(Bumped);

    SECTION("Editing it keeps the values of its materials")
    {
        Temp.Write("annotated.hlsl", std::string(kAnnotatedShader) + "\n// edited\n");
        Touch(shaderFile);

        REQUIRE(Assets.ReimportChanged().Imported == std::vector<AssetID>{ shader });
        Resources.Sync();

        const ShaderHandle shaderAfter = Resources.Get(shader);
        const MaterialHandle after = Resources.Get(Bumped);

        CHECK(shaderAfter != shaderBefore);
        CHECK(after != before);
        CHECK(Record(Bumped).Shader == shaderAfter);
        CHECK(Gpu.ShadersFreedWhileUsed == 0);
        CHECK(FloatProperty(Gpu, after, "Other") == 0.5f);

        // The material was made again before the shader it used went
        const size_t shaderDestroyed = IndexOf(Gpu.DestroyOrder, "shader");
        CHECK(shaderDestroyed < Gpu.DestroyOrder.size());
        CHECK(IndexOf(Gpu.DestroyOrder, "material") < shaderDestroyed);
    }

    SECTION("Unsaved edits of a material survive it")
    {
        Assets.Patch(Bumped, [&](Material& asset) { asset.Floats["Amount"] = 0.125f; });

        Temp.Write("annotated.hlsl", std::string(kAnnotatedShader) + "\n// edited\n");
        Touch(shaderFile);
        REQUIRE_FALSE(Assets.ReimportChanged().Imported.empty());
        Resources.Sync();

        CHECK(FloatProperty(Gpu, Resources.Get(Bumped), "Amount") == 0.125f);
    }

    SECTION("A broken edit keeps the old version, and fixing it makes the materials again")
    {
        Temp.Write("annotated.hlsl", "this does not compile");
        Touch(shaderFile);

        CHECK(Assets.ReimportChanged().Imported.empty());
        Resources.Sync();
        CHECK(Resources.Get(shader) == shaderBefore);
        CHECK(Resources.Get(Bumped) == before);

        Temp.Write("annotated.hlsl", std::string(kAnnotatedShader) + "\n// fixed\n");
        Touch(shaderFile, std::chrono::seconds(4));
        CHECK(Assets.ReimportChanged().Imported == std::vector<AssetID>{ shader });
        Resources.Sync();

        CHECK(Resources.Get(Bumped) != before);
        CHECK(Gpu.ShadersFreedWhileUsed == 0);
    }

    SECTION("A shader that goes takes its materials' GPU copies with it")
    {
        REQUIRE(Assets.Delete(shader));
        Resources.Sync();

        CHECK_FALSE(Resources.Get(shader));
        CHECK(Resources.Get(Bumped) == Resources.Get(engine_materials::Missing(Assets.Database())));
        CHECK(Gpu.ShadersFreedWhileUsed == 0);
    }
}

TEST_CASE_METHOD(Fixture, "A shader that failed to import works once it is fixed", "[gpu assets]")
{
    Temp.Write("fixable.hlsl", "this does not compile");
    Temp.Write("fixable.mat", R"({ "shader": "fixable.hlsl" })");
    Assets.Refresh();
        LoadAll(Assets);
    Resources.Sync();

    const MaterialID material = Assets.Database().Find<Material>("fixable.mat");
    const MaterialHandle missing = Resources.Get(engine_materials::Missing(Assets.Database()));
    CHECK(Resources.Get(material) == missing);

    Temp.Write("fixable.hlsl", kOwnShader);
    Touch(Temp.Path() / "fixable.hlsl");
    REQUIRE_FALSE(Assets.ReimportChanged().Imported.empty());
    Resources.Sync();

    CHECK(Resources.Get(material) != missing);
    CHECK(Resources.Get(material));
}

TEST_CASE_METHOD(Fixture, "A material that waits for its shader is made once the shader appears", "[gpu assets]")
{
    Temp.Write("later.hlsl", "this does not compile");
    Temp.Write("waiting.mat", R"({ "shader": "later.hlsl" })");
    Assets.Refresh();
    LoadAll(Assets);

    {
        const LogCounter errors(LogLevel::Error, "shader not found or failed to load");
        Resources.Sync();
        CHECK(errors.Count() == 1);
    }

    const MaterialID waiting = Assets.Database().Find<Material>("waiting.mat");
    const MaterialHandle missing = Resources.Get(engine_materials::Missing(Assets.Database()));
    REQUIRE(waiting);
    CHECK(Resources.Get(waiting) == missing);

    // Not tried again while nothing it is made from changes
    {
        const LogCounter errors(LogLevel::Error, "shader not found or failed to load");
        Resources.Sync();
        Resources.Sync();
        CHECK(errors.Count() == 0);
    }

    Temp.Write("later.hlsl", kOwnShader);
    Touch(Temp.Path() / "later.hlsl");
    REQUIRE_FALSE(Assets.ReimportChanged().Imported.empty());
    Resources.Sync();

    CHECK(Resources.Get(waiting) != missing);
    CHECK(Resources.Get(waiting));
    CHECK(Record(waiting).Shader == Resources.Get(Assets.Database().Find<Shader>("later.hlsl")));
}

TEST_CASE_METHOD(Fixture, "GPU assets made after the assets were loaded make everything on their first sync", "[gpu assets]")
{
    Resources.Sync();
    CHECK(Resources.Get(Mine));

    // A second one has seen none of it, however much the first took
    FakeGpuResourceManager lateGpu;
    GpuAssets late(Assets, lateGpu);
    CHECK_FALSE(late.Get(Mine));
    CHECK_FALSE(late.Get(Image));

    late.Sync();

    CHECK(late.Get(Mine));
    CHECK(late.Get(Image));
    CHECK(late.Get(Triangle).VertexBuffer);
    CHECK(late.Get(Assets.Database().Find<Shader>("engine/shaders/S_Lit.hlsl")));
    CHECK(lateGpu.LiveMaterials == Gpu.LiveMaterials);
    CHECK(lateGpu.LiveShaders == Gpu.LiveShaders);
}

TEST_CASE_METHOD(Fixture, "A mesh imported again, or removed, is uploaded again, or freed", "[gpu assets]")
{
    Resources.Sync();

    const VertexBufferHandle before = Resources.Get(Triangle).VertexBuffer;
    const int buffers = Gpu.LiveVertexBuffers;

    SECTION("Imported again")
    {
        REQUIRE(SaveImportSettings(Assets, Triangle, ObjImporter{ .FlipV = false }));
        CHECK(Resources.Get(Triangle).VertexBuffer == before);

        Resources.Sync();

        CHECK(Resources.Get(Triangle).VertexBuffer != before);
        CHECK(Gpu.LiveVertexBuffers == buffers);
    }

    SECTION("Removed")
    {
        REQUIRE(Assets.Delete(Triangle));
        Resources.Sync();

        CHECK_FALSE(Resources.Get(Triangle).VertexBuffer);
        CHECK(Gpu.LiveVertexBuffers == buffers - 1);
    }
}

TEST_CASE_METHOD(Fixture, "A cutout material cuts by its AlphaCutoff, and only a cutout one", "[gpu assets]")
{
    Temp.Write("leaves.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "renderMode": "cutout", "floats": { "AlphaCutoff": 0.3 } })");
    Temp.Write("solid.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "floats": { "AlphaCutoff": 0.9 } })");
    Assets.Refresh();
        LoadAll(Assets);
    Resources.Sync();

    const MaterialID leaves = Assets.Database().Find<Material>("leaves.mat");
    const MaterialID solid = Assets.Database().Find<Material>("solid.mat");
    const MaterialHandle material = Resources.Get(leaves);
    REQUIRE(material);

    CHECK(FloatProperty(Gpu, material, "AlphaCutoff") == 0.3f);

    // An opaque one cuts nothing, whatever its AlphaCutoff
    CHECK(FloatProperty(Gpu, Resources.Get(solid), "AlphaCutoff") == 0.0f);

    SECTION("As an opaque one it doesn't cut, and as a cutout again it does")
    {
        Assets.Patch(leaves, [&](Material& asset) { asset.RenderMode = MaterialRenderMode::Opaque; });
        Resources.Sync();
        CHECK(FloatProperty(Gpu, material, "AlphaCutoff") == 0.0f);

        Assets.Patch(leaves, [&](Material& asset) { asset.RenderMode = MaterialRenderMode::Cutout; });
        Resources.Sync();
        CHECK(FloatProperty(Gpu, material, "AlphaCutoff") == 0.3f);
    }

    SECTION("A dragged slider reaches the shader")
    {
        Assets.Patch(leaves, [&](Material& asset) { asset.Floats["AlphaCutoff"] = 0.7f; });
        Resources.Sync();
        CHECK(FloatProperty(Gpu, material, "AlphaCutoff") == 0.7f);
    }
}

TEST_CASE("Destroying the GPU assets frees everything, the materials before what they use", "[gpu assets]")
{
    ProjectFiles files;
    FakeGpuResourceManager gpu;

    {
        ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, files.Temp.Path());
        AssetManager& assets = assetsRuntime.Assets();
        LoadAll(assets);
        GpuAssets resources(assets, gpu);
        resources.Sync();

        CHECK(gpu.LiveMaterials > 0);
        CHECK(gpu.LiveShaders > 0);
        CHECK(gpu.LiveTextures > 0);
        CHECK(gpu.LiveVertexBuffers > 0);
    }

    CHECK(gpu.NothingAlive());

    // A material can't outlive the shader it was made from, or the textures it uses
    const auto firstShader = std::ranges::find(gpu.DestroyOrder, "shader");
    const auto lastMaterial = std::ranges::find_last(gpu.DestroyOrder, "material").begin();
    CHECK(lastMaterial < firstShader);
    CHECK(gpu.ShadersFreedWhileUsed == 0);
    CHECK(gpu.TexturesFreedWhileUsed == 0);
}
