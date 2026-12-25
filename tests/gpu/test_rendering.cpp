#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <fmt/format.h>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/shader.hpp>


#include "gpu/gpu_test.hpp"
#include "support/asset_loading.hpp"
#include "support/gltf_files.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using namespace crimson::tests;

namespace
{
    constexpr uint32_t kSize = 64;

    constexpr glm::vec4 kClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    constexpr MaterialSettings kNoCull{ .Cull = CullMode::None };
    constexpr glm::ivec3 kBlack(0, 0, 0);
    constexpr glm::ivec3 kRed(255, 0, 0);
    constexpr glm::ivec3 kGreen(0, 255, 0);

    constexpr std::string_view kFlatShader = R"(
#include "crimson/bindings.hlsli"

cbuffer MaterialBlock : register(b0, space1) { float4 Color; };

float4 VSMain(float3 position : POSITION) : SV_Position
{
    return mul(GetView().ViewProj, mul(GetObjectData().Transform, float4(position, 1.0)));
}

float4 PSMain() : SV_Target { return Color; }
)";

    constexpr std::string_view kTexturedShader = R"(
#include "crimson/bindings.hlsli"

Texture2D Albedo : register(t0, space1);

struct VertexInput
{
    float3 Position : POSITION;
    float3 Normal : NORMAL;
    float2 UV : TEXCOORD0;
};

struct VertexOutput
{
    float4 ClipPosition : SV_Position;
    float2 UV : TEXCOORD0;
};

VertexOutput VSMain(VertexInput input)
{
    VertexOutput output;
    output.ClipPosition = mul(GetView().ViewProj, mul(GetObjectData().Transform, float4(input.Position, 1.0)));
    output.UV = input.UV;
    return output;
}

float4 PSMain(VertexOutput input) : SV_Target { return Albedo.Sample(LinearWrap, input.UV); }
)";

    // The same, but the texture goes through a function, which is how a parallax or triplanar helper takes it
    constexpr std::string_view kTextureArgumentShader = R"(
#include "crimson/bindings.hlsli"

Texture2D Albedo : register(t0, space1);

struct VertexInput
{
    float3 Position : POSITION;
    float3 Normal : NORMAL;
    float2 UV : TEXCOORD0;
};

struct VertexOutput
{
    float4 ClipPosition : SV_Position;
    float2 UV : TEXCOORD0;
};

VertexOutput VSMain(VertexInput input)
{
    VertexOutput output;
    output.ClipPosition = mul(GetView().ViewProj, mul(GetObjectData().Transform, float4(input.Position, 1.0)));
    output.UV = input.UV;
    return output;
}

float4 Fetch(Texture2D map, float2 uv) { return map.SampleGrad(LinearWrap, uv, ddx(uv), ddy(uv)); }

float4 PSMain(VertexOutput input) : SV_Target { return Fetch(Albedo, input.UV); }
)";

    // A rectangle in clip space
    std::string MakeQuad(float left, float bottom, float right, float top, float depth = 0.5f)
    {
        return fmt::format(
            "v {0} {1} {4}\nv {2} {1} {4}\nv {2} {3} {4}\nv {0} {3} {4}\n"
            "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
            "f 1/1 2/2 3/3 4/4\n",
            left, bottom, right, top, depth);
    }

    // The same rectangle with a normal along +Z, wound the other way when facingAway, so that the camera sees its back
    std::string MakeQuadWithNormal(float left, float bottom, float right, float top, bool facingAway)
    {
        return fmt::format(
            "v {0} {1} 0.5\nv {2} {1} 0.5\nv {2} {3} 0.5\nv {0} {3} 0.5\n"
            "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nvn 0 0 1\n"
            "f {4}\n",
            left, bottom, right, top, facingAway ? "1/1/1 4/4/1 3/3/1 2/2/1" : "1/1/1 2/2/1 3/3/1 4/4/1");
    }

    std::string MakeMaterial(std::string_view color, std::string_view extra = "")
    {
        return fmt::format(R"({{ "shader": "flat.hlsl", "cull": "none", {} "vectors": {{ "Color": {} }} }})", extra, color);
    }

    // A 1x1 blue BMP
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

    struct Fixture
    {
        TempFolder Project;
        OffscreenTarget Target{ kSize, kSize };

        Fixture()
        {
            Project.Write("flat.hlsl", kFlatShader);
            Project.Write("red.mat", MakeMaterial("[1, 0, 0, 1]"));
            Project.Write("green.mat", MakeMaterial("[0, 1, 0, 1]"));
        }

        [[nodiscard]] PassInfo Pass() const
        {
            return { .Colors = { Target.Color() }, .Depth = Target.Depth(), .Clear = { .Flags = ClearFlags::Color | ClearFlags::Depth, .Color = kClearColor } };
        }

        Image RenderMesh(ProjectAssets& assets, const char* mesh, const char* material)
        {
            const GpuMesh* loaded = assets.GetMesh(mesh);
            const MaterialHandle loadedMaterial = assets.GetMaterial(material);
            REQUIRE(loaded);
            REQUIRE(loadedMaterial);

            RenderOneFrame([&](FrameRecorder& frame) { frame.AddPass(Pass()).DrawMesh(*loaded, {}, {}, { .MaterialOverride = loadedMaterial }); });

            return Target.Read();
        }
    };
}

TEST_CASE_METHOD(Fixture, "A pass clears its target to the color it asks for", "[rendering]")
{
    PassInfo pass = Pass();
    pass.Clear.Color = glm::vec4(0.25f, 0.5f, 0.75f, 1.0f);

    RenderOneFrame([&](FrameRecorder& frame) { frame.AddPass(pass); });

    const glm::ivec4 pixel = Target.Read().At(0, 0);

    CAPTURE(pixel.r, pixel.g, pixel.b, pixel.a);
    CHECK(IsNear(pixel, glm::ivec3(64, 128, 191), 2));
    CHECK(pixel.a == 255);
}

// The two backends' clip spaces differ, the engine hides that, so this is what a backend can get wrong
TEST_CASE_METHOD(Fixture, "A mesh lands where its clip space position says, on every backend", "[rendering]")
{
    Project.Write("right.obj", MakeQuad(0.0f, -1.0f, 1.0f, 1.0f));
    Project.Write("bottom.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 0.0f));

    ProjectAssets assets(Project.Path());

    SECTION("Left and right")
    {
        const Image image = RenderMesh(assets, "right.obj", "red.mat");
        CHECK(IsNear(image.AtClip(0.5f, 0.0f), kRed));
        CHECK(IsNear(image.AtClip(-0.5f, 0.0f), kBlack));
    }

    SECTION("Up and down")
    {
        const Image image = RenderMesh(assets, "bottom.obj", "red.mat");
        CHECK(IsNear(image.AtClip(0.0f, -0.5f), kRed));
        CHECK(IsNear(image.AtClip(0.0f, 0.5f), kBlack));
    }
}

TEST_CASE_METHOD(Fixture, "The nearer of two meshes wins, whichever is drawn first", "[rendering]")
{
    Project.Write("near.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f, 0.2f));
    Project.Write("far.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f, 0.8f));

    ProjectAssets assets(Project.Path());

    const GpuMesh* near = assets.GetMesh("near.obj");
    const GpuMesh* far = assets.GetMesh("far.obj");
    REQUIRE(near);
    REQUIRE(far);

    const MaterialHandle red = assets.GetMaterial("red.mat");
    const MaterialHandle green = assets.GetMaterial("green.mat");

    SECTION("Near one sorts first")
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            PassBuilder pass = frame.AddPass(Pass());
            pass.DrawMesh(*near, {}, {}, { .MaterialOverride = red });
            pass.DrawMesh(*far, {}, {}, { .MaterialOverride = green });
        });

        CHECK(IsNear(Target.Read().AtClip(0.0f, 0.0f), kRed));
    }

    SECTION("Near one sorts last")
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            PassBuilder pass = frame.AddPass(Pass());
            pass.DrawMesh(*near, {}, {}, { .MaterialOverride = green });
            pass.DrawMesh(*far, {}, {}, { .MaterialOverride = red });
        });

        CHECK(IsNear(Target.Read().AtClip(0.0f, 0.0f), kGreen));
    }
}

TEST_CASE_METHOD(Fixture, "An object's transform moves it", "[rendering]")
{
    Project.Write("small.obj", MakeQuad(-0.25f, -0.25f, 0.25f, 0.25f));

    ProjectAssets assets(Project.Path());
    const GpuMesh* mesh = assets.GetMesh("small.obj");
    REQUIRE(mesh);
    const MaterialHandle red = assets.GetMaterial("red.mat");

    RenderOneFrame([&](FrameRecorder& frame)
    {
        const ObjectId object = frame.AddObject(glm::translate(glm::mat4(1.0f), glm::vec3(0.5f, 0.5f, 0.0f)));
        frame.AddPass(Pass()).DrawMesh(*mesh, {}, object, { .MaterialOverride = red });
    });

    const Image image = Target.Read();
    CHECK(IsNear(image.AtClip(0.5f, 0.5f), kRed));
    CHECK(IsNear(image.AtClip(0.0f, 0.0f), kBlack));
}

TEST_CASE_METHOD(Fixture, "Materials keep their own properties", "[rendering]")
{
    Project.Write("left.obj", MakeQuad(-1.0f, -1.0f, 0.0f, 1.0f));
    Project.Write("right.obj", MakeQuad(0.0f, -1.0f, 1.0f, 1.0f));

    ProjectAssets assets(Project.Path());

    const GpuMesh* left = assets.GetMesh("left.obj");
    const GpuMesh* right = assets.GetMesh("right.obj");
    REQUIRE(left);
    REQUIRE(right);

    const MaterialHandle red = assets.GetMaterial("red.mat");
    const MaterialHandle green = assets.GetMaterial("green.mat");

    const auto render = [&]
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            PassBuilder pass = frame.AddPass(Pass());
            pass.DrawMesh(*left, {}, {}, { .MaterialOverride = red });
            pass.DrawMesh(*right, {}, {}, { .MaterialOverride = green });
        });

        return Target.Read();
    };

    SECTION("As loaded")
    {
        const Image image = render();
        CHECK(IsNear(image.AtClip(-0.5f, 0.0f), kRed));
        CHECK(IsNear(image.AtClip(0.5f, 0.0f), kGreen));
    }

    SECTION("Changing one from code leaves the other")
    {
        Gpu().GPUResources->UpdateMaterial(red, kNoCull, MaterialProperties().Set("Color", glm::vec4(0.0f, 0.0f, 1.0f, 1.0f)));

        const Image image = render();
        CHECK(IsNear(image.AtClip(-0.5f, 0.0f), glm::ivec3(0, 0, 255)));
        CHECK(IsNear(image.AtClip(0.5f, 0.0f), kGreen));
    }
}

TEST_CASE_METHOD(Fixture, "There can be more materials than one descriptor pool holds", "[rendering]")
{
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    ProjectAssets assets(Project.Path());

    const GpuMesh* mesh = assets.GetMesh("all.obj");
    const ShaderHandle shader = assets.GetShader("flat.hlsl");
    REQUIRE(mesh);
    REQUIRE(shader);

    // A Vulkan pool holds 256 sets, so these take a few of them
    constexpr int kMaterials = 600;

    std::vector<MaterialHandle> materials;
    for (int i = 0; i < kMaterials; ++i)
    {
        const MaterialHandle material = Gpu().GPUResources->CreateMaterial(shader, kNoCull, {});
        REQUIRE(material);
        materials.push_back(material);
    }

    Gpu().GPUResources->UpdateMaterial(materials.back(), kNoCull, MaterialProperties().Set("Color", glm::vec4(0.0f, 1.0f, 0.0f, 1.0f)));

    RenderOneFrame([&](FrameRecorder& frame) { frame.AddPass(Pass()).DrawMesh(*mesh, {}, {}, { .MaterialOverride = materials.back() }); });
    CHECK(IsNear(Target.Read().AtClip(0.0f, 0.0f), kGreen));

    for (const MaterialHandle material : materials)
        Gpu().GPUResources->DestroyMaterial(material);
}

TEST_CASE_METHOD(Fixture, "A material samples its texture", "[rendering]")
{
    Project.Write("textured.hlsl", kTexturedShader);
    Project.Write("image.bmp", MakeImage());
    Project.Write("textured.mat", R"({ "shader": "textured.hlsl", "cull": "none", "textures": { "Albedo": "image.bmp" } })");
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    ProjectAssets assets(Project.Path());

    CHECK(IsNear(RenderMesh(assets, "all.obj", "textured.mat").AtClip(0.0f, 0.0f), glm::ivec3(0, 0, 255)));
}

TEST_CASE_METHOD(Fixture, "The images a .glb holds are sampled as the colors or the data they are used as", "[rendering]")
{
    // A mid-gray image that is the color of a material and its occlusion too, which the import makes a texture of for each
    namespace gltf = crimson::tests::gltf;

    gltf::Model model = gltf::Triangle();
    const int image = gltf::AddTexture(model, gltf::MakeBmp(128, 128, 128), "Gray");
    model.Json["materials"] = nlohmann::json::array({ { { "name", "Paint" }, { "pbrMetallicRoughness", { { "baseColorTexture", { { "index", image } } } } }, { "occlusionTexture", { { "index", image } } } } });
    model.Json["meshes"][0]["primitives"][0]["material"] = 0;
    Project.Write("model.glb", gltf::Glb(model));

    Project.Write("textured.hlsl", kTexturedShader);
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    // Imported once for the project to know what it made, as a material names an image of a model by the path it is known by
    {
        ProjectAssets imported(Project.Path());
        REQUIRE(imported.Load(imported.Database().Find<SceneAsset>("model.glb")));
    }

    Project.Write("color.mat", R"({ "shader": "textured.hlsl", "cull": "none", "textures": { "Albedo": "model.glb#Gray" } })");
    Project.Write("data.mat", R"json({ "shader": "textured.hlsl", "cull": "none", "textures": { "Albedo": "model.glb#Gray (linear)" } })json");

    ProjectAssets assets(Project.Path());

    // The target isn't sRGB, so what is sampled as sRGB comes out as the light it is (0.216, which is 55), and what is sampled as it is stays
    CHECK(IsNear(RenderMesh(assets, "all.obj", "color.mat").AtClip(0.0f, 0.0f), glm::ivec3(55, 55, 55)));
    CHECK(IsNear(RenderMesh(assets, "all.obj", "data.mat").AtClip(0.0f, 0.0f), glm::ivec3(128, 128, 128)));
}

TEST_CASE_METHOD(Fixture, "A texture passed to a function is sampled on every backend", "[rendering]")
{
    Project.Write("argument.hlsl", kTextureArgumentShader);
    Project.Write("image.bmp", MakeImage());
    Project.Write("argument.mat", R"({ "shader": "argument.hlsl", "cull": "none", "textures": { "Albedo": "image.bmp" } })");
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    ProjectAssets assets(Project.Path());

    CHECK(IsNear(RenderMesh(assets, "all.obj", "argument.mat").AtClip(0.0f, 0.0f), glm::ivec3(0, 0, 255)));
}

TEST_CASE_METHOD(Fixture, "A transparent material blends over what is behind it", "[rendering]")
{
    Project.Write("half.mat", MakeMaterial("[0, 1, 0, 0.5]", R"("renderMode": "transparent",)"));
    Project.Write("back.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f, 0.8f));
    Project.Write("front.obj", MakeQuad(-1.0f, -1.0f, 0.0f, 1.0f, 0.2f));

    ProjectAssets assets(Project.Path());

    const GpuMesh* back = assets.GetMesh("back.obj");
    const GpuMesh* front = assets.GetMesh("front.obj");
    REQUIRE(back);
    REQUIRE(front);

    const MaterialHandle red = assets.GetMaterial("red.mat");
    const MaterialHandle half = assets.GetMaterial("half.mat");

    RenderOneFrame([&](FrameRecorder& frame)
    {
        PassBuilder pass = frame.AddPass(Pass());

        // In the wrong order on purpose: opaque draws have to go first anyway
        pass.DrawMesh(*front, {}, {}, { .MaterialOverride = half });
        pass.DrawMesh(*back, {}, {}, { .MaterialOverride = red });
    });

    const Image image = Target.Read();

    CHECK(IsNear(image.AtClip(-0.5f, 0.0f), glm::ivec3(127, 127, 0), 4));
    CHECK(IsNear(image.AtClip(0.5f, 0.0f), kRed));
}

TEST_CASE_METHOD(Fixture, "Overlapping transparent draws blend back to front, whatever order they come in", "[rendering]")
{
    Project.Write("half_red.mat", MakeMaterial("[1, 0, 0, 0.5]", R"("renderMode": "transparent",)"));
    Project.Write("half_green.mat", MakeMaterial("[0, 1, 0, 0.5]", R"("renderMode": "transparent",)"));
    Project.Write("back.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f, 0.8f));
    Project.Write("front.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f, 0.2f));

    ProjectAssets assets(Project.Path());

    const GpuMesh* back = assets.GetMesh("back.obj");
    const GpuMesh* front = assets.GetMesh("front.obj");
    REQUIRE(back);
    REQUIRE(front);

    const MaterialHandle halfRed = assets.GetMaterial("half_red.mat");
    const MaterialHandle halfGreen = assets.GetMaterial("half_green.mat");

    const auto render = [&](bool frontFirst)
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            // The camera is at the origin, so the front quad is the nearer one
            PassBuilder pass = frame.AddPass(Pass());

            if (frontFirst)
                pass.DrawMesh(*front, {}, {}, { .MaterialOverride = halfGreen });

            pass.DrawMesh(*back, {}, {}, { .MaterialOverride = halfRed });

            if (!frontFirst)
                pass.DrawMesh(*front, {}, {}, { .MaterialOverride = halfGreen });
        });

        return Target.Read().AtClip(0.0f, 0.0f);
    };

    // Half of the red over the black clear color, then half of the green over that
    const glm::ivec3 expected(63, 127, 0);

    CHECK(IsNear(render(true), expected, 4));
    CHECK(IsNear(render(false), expected, 4));
}

TEST_CASE_METHOD(Fixture, "Passes can read what an earlier pass of the frame rendered", "[rendering]")
{
    Project.Write("textured.hlsl", kTexturedShader);
    Project.Write("textured.mat", R"({ "shader": "textured.hlsl", "cull": "none" })");
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    ProjectAssets assets(Project.Path());
    const GpuMesh* mesh = assets.GetMesh("all.obj");
    REQUIRE(mesh);

    const OffscreenTarget source(kSize, kSize);

    const MaterialHandle textured = assets.GetMaterial("textured.mat");
    REQUIRE(textured);
    Gpu().GPUResources->UpdateMaterial(textured, kNoCull, MaterialProperties().SetTexture("Albedo", source.Color()));

    RenderOneFrame([&](FrameRecorder& frame)
    {
        frame.AddPass({ .Colors = { source.Color() }, .Depth = source.Depth(), .Clear = { .Flags = ClearFlags::Color | ClearFlags::Depth, .Color = glm::vec4(0.0f, 1.0f, 0.0f, 1.0f) } });
        frame.AddPass(Pass()).DrawMesh(*mesh, {}, {}, { .MaterialOverride = textured });
    });

    CHECK(IsNear(Target.Read().AtClip(0.0f, 0.0f), kGreen));
}

TEST_CASE_METHOD(Fixture, "Assets can be loaded and freed again and again", "[rendering]")
{
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    for (int i = 0; i < 5; ++i)
    {
        ProjectAssets assets(Project.Path());
        CHECK(IsNear(RenderMesh(assets, "all.obj", "red.mat").AtClip(0.0f, 0.0f), kRed));
    }
}

namespace
{
    // The textured shader with no filtering, so each pixel shows the texel it lands in
    constexpr std::string_view kPointSampledShader = R"(
#include "crimson/bindings.hlsli"

Texture2D Albedo : register(t0, space1);

struct VertexInput
{
    float3 Position : POSITION;
    float3 Normal : NORMAL;
    float2 UV : TEXCOORD0;
};

struct VertexOutput
{
    float4 ClipPosition : SV_Position;
    float2 UV : TEXCOORD0;
};

VertexOutput VSMain(VertexInput input)
{
    VertexOutput output;
    output.ClipPosition = mul(GetView().ViewProj, mul(GetObjectData().Transform, float4(input.Position, 1.0)));
    output.UV = input.UV;
    return output;
}

float4 PSMain(VertexOutput input) : SV_Target { return Albedo.Sample(PointClamp, input.UV); }
)";
}

TEST_CASE_METHOD(Fixture, "Destroying what the last frames drew is safe while they are still in flight", "[rendering]")
{
    Project.Write("point.hlsl", kPointSampledShader);
    Project.Write("point.mat", R"({ "shader": "point.hlsl", "cull": "none" })");
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));
    GpuResourceManager& gpu = *Gpu().GPUResources;

    // Nothing waits for a frame here: its mesh, material, texture, shader and target are destroyed right after the submit
    for (int i = 0; i < 3; ++i)
    {
        const std::array<unsigned char, 4> white = { 255, 255, 255, 255 };
        const TextureHandle texture = gpu.CreateTexture({ .Width = 1, .Height = 1 }, white.data());

        {
            OffscreenTarget target(kSize, kSize);
            ProjectAssets assets(gpu, Project.Path());

            const GpuMesh* mesh = assets.GetMesh("all.obj");
            const MaterialHandle material = assets.GetMaterial("point.mat");
            REQUIRE(mesh);
            REQUIRE(material);

            // The frame samples the texture that is destroyed after it
            gpu.UpdateMaterial(material, kNoCull, MaterialProperties().SetTexture("Albedo", texture));

            RenderOneFrame([&](FrameRecorder& frame)
            {
                frame.AddPass({ .Colors = { target.Color() }, .Depth = target.Depth(), .Clear = { .Flags = ClearFlags::Color | ClearFlags::Depth, .Color = kClearColor } })
                    .DrawMesh(*mesh, {}, {}, { .MaterialOverride = material });
            });
        }

        gpu.DestroyTexture(texture);
    }

    // Frames that run after the destroyed objects were used by the last ones in flight
    for (uint32_t i = 0; i <= kMaxFramesInFlight; ++i)
        RenderOneFrame([](FrameRecorder&) {});

    // The run fails on a validation error, which is the check
    SUCCEED();
}

namespace
{
    // Draws to the color textures at the indices, to each in its own color: red, green, blue and white
    std::string MakeOutputsShader(std::initializer_list<int> outputs)
    {
        constexpr std::array<std::string_view, 4> kOutputColors{ "1.0, 0.0, 0.0", "0.0, 1.0, 0.0", "0.0, 0.0, 1.0", "1.0, 1.0, 1.0" };

        std::string parameters;
        std::string writes;

        for (const int index : outputs)
        {
            parameters += fmt::format("{}out float4 color{} : SV_Target{}", parameters.empty() ? "" : ", ", index, index);
            writes += fmt::format("    color{} = float4({}, 1.0);\n", index, kOutputColors[index]);
        }

        return R"(
#include "crimson/bindings.hlsli"

float4 VSMain(float3 position : POSITION) : SV_Position
{
    return mul(GetView().ViewProj, mul(GetObjectData().Transform, float4(position, 1.0)));
}

void PSMain()" + parameters + ")\n{\n" + writes + "}\n";
    }

    constexpr glm::ivec3 kBlue(0, 0, 255);
    constexpr glm::ivec3 kWhite(255, 255, 255);

    // A texture to draw to, on its own
    class DrawnTexture
    {
    public:
        explicit DrawnTexture(TextureFormat format = TextureFormat::RGBA8)
            : m_handle(Gpu().GPUResources->CreateTexture({ .Width = kSize, .Height = kSize, .Format = format, .Usage = TextureUsage::ColorAttachment | TextureUsage::Sampled }, nullptr)) {}

        ~DrawnTexture() { Destroy(); }

        DrawnTexture(const DrawnTexture&) = delete;
        DrawnTexture& operator=(const DrawnTexture&) = delete;

        void Destroy() { Gpu().GPUResources->DestroyTexture(m_handle); }

        [[nodiscard]] TextureHandle Handle() const { return m_handle; }
        [[nodiscard]] glm::ivec4 Center() const { return Image{ kSize, kSize, Gpu().GPUResources->ReadColorPixels(m_handle) }.AtClip(0.0f, 0.0f); }
    private:
        TextureHandle m_handle;
    };

    struct PassFixture : Fixture
    {
        PassFixture()
        {
            Project.Write("all_colors.hlsl", MakeOutputsShader({ 0, 1, 2, 3 }));
            Project.Write("all_colors.mat", R"({ "shader": "all_colors.hlsl", "cull": "none" })");
            Project.Write("first_two.hlsl", MakeOutputsShader({ 0, 1 }));
            Project.Write("first_two.mat", R"({ "shader": "first_two.hlsl", "cull": "none" })");
            Project.Write("only_second.hlsl", MakeOutputsShader({ 1 }));
            Project.Write("only_second.mat", R"({ "shader": "only_second.hlsl", "cull": "none" })");
            Project.Write("textured.hlsl", kTexturedShader);
            Project.Write("textured.mat", R"({ "shader": "textured.hlsl", "cull": "none" })");
            Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));
            Assets.emplace(Project.Path());
        }

        // A pass that covers all of its textures with the material
        void Draw(FrameRecorder& frame, const PassInfo& pass, const char* material, const MaterialProperties& properties = {})
        {
            const MaterialHandle handle = Assets->GetMaterial(material);
            REQUIRE(handle);
            frame.AddPass(pass).DrawMesh(*Assets->GetMesh("all.obj"), {}, {}, { .MaterialOverride = handle, .Properties = frame.AddProperties(properties) });
        }

        std::optional<ProjectAssets> Assets;
        DrawnTexture First, Second, Third, Fourth;
    };

    constexpr ClearInfo kClearToBlue{ .Flags = ClearFlags::Color, .Color = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f) };

    // A pass that can't be drawn says why in a debug build, and is skipped in all of them
    constexpr int kErrorsOfSkippedPass =
#ifdef NDEBUG
        0;
#else
        1;
#endif
}

TEST_CASE_METHOD(PassFixture, "Each output of a shader fills its own color texture", "[passes]")
{
    SECTION("As many as a pass can have")
    {
        RenderOneFrame([&](FrameRecorder& frame) { Draw(frame, { .Colors = { First.Handle(), Second.Handle(), Third.Handle(), Fourth.Handle() } }, "all_colors.mat"); });

        CHECK(IsNear(First.Center(), kRed));
        CHECK(IsNear(Second.Center(), kGreen));
        CHECK(IsNear(Third.Center(), kBlue));
        CHECK(IsNear(Fourth.Center(), kWhite));
    }

    SECTION("An empty one keeps its place")
    {
        RenderOneFrame([&](FrameRecorder& frame) { Draw(frame, { .Colors = { TextureHandle{}, Second.Handle() }, .Clear = kClearToBlue }, "only_second.mat"); });

        CHECK(IsNear(Second.Center(), kGreen));
    }
}

TEST_CASE_METHOD(PassFixture, "A color texture that the shader has no output for keeps what it holds", "[passes]")
{
    const PassInfo both{ .Colors = { First.Handle(), Second.Handle() }, .Clear = kClearToBlue };

    RenderOneFrame([&](FrameRecorder& frame) { Draw(frame, both, "red.mat"); });

    CHECK(IsNear(First.Center(), kRed));
    CHECK(IsNear(Second.Center(), kBlue));

    SECTION("A clear after it still clears both")
    {
        PassInfo clear = both;
        clear.Clear.Color = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);

        RenderOneFrame([&](FrameRecorder& frame)
        {
            Draw(frame, both, "red.mat");
            frame.AddPass(clear);
        });

        CHECK(IsNear(First.Center(), kWhite));
        CHECK(IsNear(Second.Center(), kWhite));
    }

    SECTION("A draw after it with more outputs still writes both")
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            Draw(frame, both, "red.mat");
            Draw(frame, { .Colors = both.Colors }, "first_two.mat");
        });

        CHECK(IsNear(First.Center(), kRed));
        CHECK(IsNear(Second.Center(), kGreen));
    }
}

TEST_CASE_METHOD(PassFixture, "A pass with a texture that was destroyed is skipped", "[passes]")
{
    RenderOneFrame([&](FrameRecorder& frame) { frame.AddPass({ .Colors = { First.Handle() }, .Clear = kClearToBlue }); });

    Second.Destroy();
    RenderOneFrame([&](FrameRecorder& frame) { Draw(frame, { .Name = "Destroyed", .Colors = { First.Handle(), Second.Handle() } }, "red.mat"); });

    CHECK(IsNear(First.Center(), kBlue));
    CHECK(ExpectLoggedErrors("Pass 'Destroyed' is skipped, as it draws to a texture that was destroyed") == kErrorsOfSkippedPass);
}

TEST_CASE_METHOD(PassFixture, "Two color textures can be used in turn with one depth texture", "[passes]")
{
    Project.Write("left_near.obj", MakeQuad(-1.0f, -1.0f, 0.0f, 1.0f, 0.2f));
    Project.Write("all_far.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f, 0.8f));
    Assets->Refresh();
    LoadAll(*Assets);

    const GpuMesh* near = Assets->GetMesh("left_near.obj");
    const GpuMesh* far = Assets->GetMesh("all_far.obj");
    REQUIRE(near);
    REQUIRE(far);

    const OffscreenTarget other(kSize, kSize);

    // The second frame has every framebuffer already
    for (int i = 0; i < 2; ++i)
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            frame.AddPass(Pass()).DrawMesh(*near, {}, {}, { .MaterialOverride = Assets->GetMaterial("red.mat") });
            frame.AddPass({ .Colors = { other.Color() }, .Depth = Target.Depth(), .Clear = kClearToBlue }).DrawMesh(*far, {}, {}, { .MaterialOverride = Assets->GetMaterial("green.mat") });
        });

        CHECK(IsNear(Target.Read().AtClip(-0.5f, 0.0f), kRed));
        CHECK(IsNear(Target.Read().AtClip(0.5f, 0.0f), kBlack));
        CHECK(IsNear(other.Read().AtClip(-0.5f, 0.0f), kBlue)); // behind what the first pass drew
        CHECK(IsNear(other.Read().AtClip(0.5f, 0.0f), kGreen));
    }
}

TEST_CASE_METHOD(PassFixture, "A texture made after another of its size was destroyed is the one drawn to", "[passes]")
{
    for (const auto& [material, color] : { std::pair("red.mat", kRed), std::pair("green.mat", kGreen), std::pair("red.mat", kRed) })
    {
        const DrawnTexture texture;
        RenderOneFrame([&](FrameRecorder& frame) { Draw(frame, { .Colors = { texture.Handle() }, .Depth = Target.Depth(), .Clear = { .Flags = ClearFlags::Color | ClearFlags::Depth } }, material); });
        CHECK(IsNear(texture.Center(), color));
    }
}

TEST_CASE_METHOD(PassFixture, "One material draws to textures of different formats in one frame", "[passes]")
{
    const DrawnTexture hdr(TextureFormat::RGBA16F);

    RenderOneFrame([&](FrameRecorder& frame)
    {
        Draw(frame, { .Colors = { First.Handle() } }, "green.mat");
        Draw(frame, { .Colors = { hdr.Handle() } }, "green.mat");
        Draw(frame, { .Colors = { Second.Handle() }, .Depth = Target.Depth(), .Clear = { .Flags = ClearFlags::Depth } }, "green.mat");
        Draw(frame, { .Colors = { Third.Handle() }, .Reads = { hdr.Handle() } }, "textured.mat", MaterialProperties().SetTexture("Albedo", hdr.Handle()));
    });

    CHECK(IsNear(First.Center(), kGreen));
    CHECK(IsNear(Second.Center(), kGreen));
    CHECK(IsNear(Third.Center(), kGreen)); // what the HDR texture holds, which can't be read back
}

TEST_CASE_METHOD(PassFixture, "Several passes of a frame can draw to the back buffer", "[passes]")
{
    const TextureHandle backBuffer = Gpu().Renderer->GetBackBuffer();

    RenderOneFrame([&](FrameRecorder& frame)
    {
        Draw(frame, { .Colors = { backBuffer }, .Clear = kClearToBlue }, "red.mat");
        Draw(frame, { .Colors = { First.Handle() } }, "green.mat");
        Draw(frame, { .Colors = { backBuffer }, .Kind = PassKind::Overlay }, "green.mat");
    });

    // The run fails on a validation error, which is the check
    CHECK(IsNear(First.Center(), kGreen));
}

TEST_CASE_METHOD(PassFixture, "The back buffer can only be drawn to", "[passes]")
{
    GpuResourceManager& gpu = *Gpu().GPUResources;
    const TextureHandle backBuffer = Gpu().Renderer->GetBackBuffer();

    SECTION("Not destroyed")
    {
        gpu.DestroyTexture(backBuffer);
        CHECK(ExpectLoggedErrors("back buffer goes with its window") == 1);
    }

    SECTION("Not updated")
    {
        constexpr std::array<unsigned char, 4> kPixel{};
        gpu.UpdateTexture(backBuffer, { 0, 0, 1, 1 }, kPixel.data());
        CHECK(ExpectLoggedErrors("not updated") == 1);
    }

    SECTION("Not read back")
    {
        CHECK(gpu.ReadColorPixels(backBuffer).empty());
        CHECK(ExpectLoggedErrors("not read back") == 1);
    }

    SECTION("Not sampled by a material, which shows the slot's default")
    {
        const MaterialHandle material = Assets->GetMaterial("textured.mat");

        for (int i = 0; i < 2; ++i)
            gpu.UpdateMaterial(material, kNoCull, MaterialProperties().SetTexture("Albedo", backBuffer));

        RenderOneFrame([&](FrameRecorder& frame) { Draw(frame, { .Colors = { First.Handle() } }, "textured.mat"); });

        CHECK(IsNear(First.Center(), kWhite));
        CHECK(ExpectLoggedErrors("'Albedo' can't show its texture") == 1);
    }

    SECTION("Not sampled by a draw's properties, which show the slot's default")
    {
        for (int i = 0; i < 2; ++i)
        {
            RenderOneFrame([&](FrameRecorder& frame)
            {
                Draw(frame, { .Name = "Reads the back buffer", .Colors = { First.Handle() }, .Reads = { backBuffer } }, "textured.mat", MaterialProperties().SetTexture("Albedo", backBuffer));
            });
        }

        CHECK(IsNear(First.Center(), kWhite));
        CHECK(ExpectLoggedErrors("'Albedo' can't show its texture") == 1);
    }

    // It still works
    RenderOneFrame([](FrameRecorder&) {});
}

TEST_CASE("The back buffer survives a window resize", "[rendering]")
{
    Fixture fixture;
    const TextureHandle backBuffer = Gpu().Renderer->GetBackBuffer();

    GpuWindow().SetSize(400, 300);
    RenderOneFrame([&](FrameRecorder& frame) { frame.AddPass(fixture.Pass()); });

    GpuWindow().SetSize(320, 240);
    RenderOneFrame([&](FrameRecorder& frame) { frame.AddPass(fixture.Pass()); });

    CHECK(IsNear(fixture.Target.Read().At(0, 0), kBlack));
    CHECK(Gpu().Renderer->GetBackBuffer() == backBuffer);
}

TEST_CASE_METHOD(Fixture, "Shaders get the time and the time since the frame before", "[rendering]")
{
    // Red when some time has passed since the frame before, green when the time is at least that much
    Project.Write("timed.hlsl", R"(
#include "crimson/bindings.hlsli"

float4 VSMain(float3 position : POSITION) : SV_Position
{
    return mul(GetView().ViewProj, mul(GetObjectData().Transform, float4(position, 1.0)));
}

float4 PSMain() : SV_Target { return float4(DeltaTime >= 0.02 ? 1.0 : 0.0, Time >= DeltaTime ? 1.0 : 0.0, 0.0, 1.0); }
)");
    Project.Write("timed.mat", R"({ "shader": "timed.hlsl", "cull": "none" })");
    Project.Write("full.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    ProjectAssets assets(Project.Path());

    RenderMesh(assets, "full.obj", "timed.mat");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const Image image = RenderMesh(assets, "full.obj", "timed.mat");

    CHECK(IsNear(image.AtClip(0.0f, 0.0f), glm::ivec3(255, 255, 0)));
}

TEST_CASE_METHOD(Fixture, "Going from an object into the world and back gives the same point", "[rendering]")
{
    // The quad covers the target whatever the transform is, which only goes into the helpers. Red means each
    // vertex came back to where it started, and had moved in the world.
    Project.Write("round_trip.hlsl", R"(
#include "crimson/transforms.hlsli"

struct VertexOutput
{
    float4 ClipPosition : SV_Position;
    float Correct : CORRECT;
};

VertexOutput VSMain(float3 position : POSITION)
{
    const float3 world = ObjectToWorldPosition(position);
    const float3 direction = float3(0.3, -0.4, 0.5);

    const bool positionBack = length(WorldToObjectPosition(world) - position) < 0.001;
    const bool directionBack = length(WorldToObjectDirection(ObjectToWorldDirection(direction)) - direction) < 0.001;
    const bool moved = length(world - position) > 0.1;

    VertexOutput output;
    output.ClipPosition = float4(position, 1.0);
    output.Correct = positionBack && directionBack && moved ? 1.0 : 0.0;
    return output;
}

float4 PSMain(VertexOutput input) : SV_Target { return float4(input.Correct, 0.0, 0.0, 1.0); }
)");
    Project.Write("round_trip.mat", R"({ "shader": "round_trip.hlsl", "cull": "none" })");
    Project.Write("full.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    ProjectAssets assets(Project.Path());
    const GpuMesh* mesh = assets.GetMesh("full.obj");
    const MaterialHandle material = assets.GetMaterial("round_trip.mat");
    REQUIRE(mesh);
    REQUIRE(material);

    glm::mat4 transform = glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 2.0f, -3.0f));
    transform = glm::rotate(transform, 0.7f, glm::normalize(glm::vec3(0.0f, 1.0f, 1.0f)));
    transform = glm::scale(transform, glm::vec3(2.0f, 0.5f, 3.0f));

    RenderOneFrame([&](FrameRecorder& frame)
    {
        const ObjectId object = frame.AddObject(transform);
        frame.AddPass(Pass()).DrawMesh(*mesh, {}, object, { .MaterialOverride = material });
    });

    CHECK(IsNear(Target.Read().AtClip(0.0f, 0.0f), kRed));
}

// The view is the identity and nothing tone maps here, so a color comes out as it was written
TEST_CASE_METHOD(Fixture, "S_Unlit draws its color and texture, ignoring lights", "[rendering]")
{
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));
    Project.Write("back.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f, 0.8f));
    Project.Write("front.obj", MakeQuad(-1.0f, -1.0f, 0.0f, 1.0f, 0.2f));
    Project.Write("image.bmp", MakeImage());

    const auto writeMaterial = [&](const std::string& name, std::string_view color, std::string_view extra)
    {
        Project.Write(name, fmt::format(R"({{ "shader": "engine/shaders/S_Unlit.hlsl", {} "vectors": {{ "Color": {} }} }})", extra, color));
    };

    constexpr std::array kCulls = { "none", "back", "front" };

    writeMaterial("color.mat", "[1, 0, 0, 1]", R"("cull": "none",)");
    writeMaterial("textured.mat", "[1, 1, 1, 1]", R"("cull": "none", "textures": { "ColorMap": "image.bmp" },)");
    writeMaterial("half.mat", "[0, 1, 0, 0.5]", R"("cull": "none", "renderMode": "transparent",)");

    for (const char* cull : kCulls)
        writeMaterial(fmt::format("cull_{}.mat", cull), "[1, 0, 0, 1]", fmt::format(R"("cull": "{}",)", cull));

    ProjectAssets assets(Project.Path());

    SECTION("Color")
    {
        CHECK(IsNear(RenderMesh(assets, "all.obj", "color.mat").AtClip(0.0f, 0.0f), kRed));
    }

    SECTION("Color times ColorMap")
    {
        CHECK(IsNear(RenderMesh(assets, "all.obj", "textured.mat").AtClip(0.0f, 0.0f), glm::ivec3(0, 0, 255)));
    }

    SECTION("Transparent blends with its alpha")
    {
        const GpuMesh* back = assets.GetMesh("back.obj");
        const GpuMesh* front = assets.GetMesh("front.obj");
        const MaterialHandle red = assets.GetMaterial("red.mat");
        const MaterialHandle half = assets.GetMaterial("half.mat");
        REQUIRE(back);
        REQUIRE(front);

        RenderOneFrame([&](FrameRecorder& frame)
        {
            PassBuilder pass = frame.AddPass(Pass());
            pass.DrawMesh(*back, {}, {}, { .MaterialOverride = red });
            pass.DrawMesh(*front, {}, {}, { .MaterialOverride = half });
        });

        const Image image = Target.Read();
        CHECK(IsNear(image.AtClip(-0.5f, 0.0f), glm::ivec3(127, 127, 0), 4));
        CHECK(IsNear(image.AtClip(0.5f, 0.0f), kRed));
    }

    SECTION("Every cull mode")
    {
        for (const char* cull : kCulls)
        {
            const glm::ivec3 expected = std::string_view(cull) == "front" ? kBlack : kRed;
            CAPTURE(cull);
            CHECK(IsNear(RenderMesh(assets, "all.obj", fmt::format("cull_{}.mat", cull).c_str()).AtClip(0.0f, 0.0f), expected));
        }
    }
}

TEST_CASE_METHOD(Fixture, "S_DebugNormals shows the world space normal as a color", "[rendering]")
{
    Project.Write("front.obj", MakeQuadWithNormal(-1.0f, -1.0f, 1.0f, 1.0f, false));
    Project.Write("back.obj", MakeQuadWithNormal(-1.0f, -1.0f, 1.0f, 1.0f, true));
    Project.Write("normals.mat", R"({ "shader": "engine/shaders/S_DebugNormals.hlsl", "cull": "none" })");

    ProjectAssets assets(Project.Path());

    SECTION("Front")
    {
        CHECK(IsNear(RenderMesh(assets, "front.obj", "normals.mat").AtClip(0.0f, 0.0f), glm::ivec3(128, 128, 255), 2));
    }

    // Tells whether SV_IsFrontFace reaches the shader the right way round on each backend
    SECTION("Back face, flipped towards the camera")
    {
        CHECK(IsNear(RenderMesh(assets, "back.obj", "normals.mat").AtClip(0.0f, 0.0f), glm::ivec3(128, 128, 0), 2));
    }
}

TEST_CASE_METHOD(Fixture, "S_DebugUV draws a checkerboard in UV space, scaled by Tiling", "[rendering]")
{
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    // 20 squares per UV unit times 0.1 leaves 2x2 squares over the quad
    Project.Write("uv.mat", R"({ "shader": "engine/shaders/S_DebugUV.hlsl", "cull": "none", "vectors": { "Tiling": [0.1, 0.1, 0, 0] } })");

    ProjectAssets assets(Project.Path());
    const Image image = RenderMesh(assets, "all.obj", "uv.mat");

    // The OBJ loader flips V, so it counts down from the top of the quad
    CHECK(IsNear(image.AtClip(-0.5f, -0.5f), glm::ivec3(204), 2));
    CHECK(IsNear(image.AtClip(0.5f, 0.5f), glm::ivec3(204), 2));
    CHECK(IsNear(image.AtClip(0.5f, -0.5f), glm::ivec3(51), 2));
    CHECK(IsNear(image.AtClip(-0.5f, 0.5f), glm::ivec3(51), 2));
}

namespace
{
    // The corners of one quarter of the target in clip space, as bottom left, bottom right, top right, top left
    std::array<glm::vec3, 4> QuarterCorners(int quarter)
    {
        const float left = (quarter & 1) ? 0.0f : -1.0f;
        const float bottom = (quarter & 2) ? 0.0f : -1.0f;

        return { glm::vec3(left, bottom, 0.5f), glm::vec3(left + 1.0f, bottom, 0.5f),
                 glm::vec3(left + 1.0f, bottom + 1.0f, 0.5f), glm::vec3(left, bottom + 1.0f, 0.5f) };
    }

    glm::vec2 QuarterCenter(int quarter)
    {
        return { (quarter & 1) ? 0.5f : -0.5f, (quarter & 2) ? 0.5f : -0.5f };
    }
}

TEST_CASE_METHOD(Fixture, "A stream buffer updated every frame draws what it was last given", "[rendering]")
{
    GpuResourceManager& gpu = *Gpu().GPUResources;
    ProjectAssets assets(gpu, Project.Path());

    const MaterialHandle red = assets.GetMaterial("red.mat");
    REQUIRE(red);

    const std::array<glm::vec3, 4> firstQuarter = QuarterCorners(0);
    const VertexBufferHandle vertices = gpu.CreateVertexBuffer({ .Layout = { ShaderDataType::Float3 }, .Size = sizeof(firstQuarter), .Usage = BufferUsage::Stream }, nullptr);
    const IndexBufferHandle indices = gpu.CreateIndexBuffer({ .Size = 6 * sizeof(uint16_t), .Usage = BufferUsage::Stream, .Type = IndexType::UInt16 }, nullptr);
    REQUIRE(vertices);
    REQUIRE(indices);

    const auto draw = [&](std::uint32_t indexCount)
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            frame.AddPass(Pass()).Draw({ .VertexBuffer = vertices, .IndexBuffer = indices, .Material = red, .IndexCount = indexCount });
        });

        return Target.Read();
    };

    // Written once, and drawn by every frame below
    const std::array<uint16_t, 6> quad = { 0, 1, 2, 0, 2, 3 };
    gpu.UpdateIndexBuffer(indices, std::as_bytes(std::span(quad)));

    // More frames than there are copies of a buffer, each with the quad somewhere else
    for (int frame = 0; frame < 4; ++frame)
    {
        const std::array<glm::vec3, 4> corners = QuarterCorners(frame);
        gpu.UpdateVertexBuffer(vertices, std::as_bytes(std::span(corners)));

        const Image image = draw(6);

        for (int quarter = 0; quarter < 4; ++quarter)
        {
            const glm::vec2 at = QuarterCenter(quarter);

            CAPTURE(frame, quarter);
            CHECK(IsNear(image.AtClip(at.x, at.y), quarter == frame ? kRed : kBlack));
        }
    }

    // One triangle of the last quarter, the one under its diagonal
    const std::array<uint16_t, 3> triangle = { 0, 1, 2 };
    gpu.UpdateIndexBuffer(indices, std::as_bytes(std::span(triangle)));

    const Image half = draw(3);
    CHECK(IsNear(half.AtClip(0.75f, 0.25f), kRed));
    CHECK(IsNear(half.AtClip(0.25f, 0.75f), kBlack));

    // A static buffer can't change, so it draws what it was created with
    const VertexBufferHandle fixedVertices = gpu.CreateVertexBuffer({ .Layout = { ShaderDataType::Float3 }, .Size = sizeof(firstQuarter), .Usage = BufferUsage::Static }, firstQuarter.data());
    REQUIRE(fixedVertices);

    const std::array<glm::vec3, 4> elsewhere = QuarterCorners(3);
    gpu.UpdateVertexBuffer(fixedVertices, std::as_bytes(std::span(elsewhere)));
    CHECK(ExpectLoggedErrors("static buffer") == 1);

    gpu.UpdateIndexBuffer(indices, std::as_bytes(std::span(quad)));
    RenderOneFrame([&](FrameRecorder& frame)
    {
        frame.AddPass(Pass()).Draw({ .VertexBuffer = fixedVertices, .IndexBuffer = indices, .Material = red, .IndexCount = 6 });
    });

    const Image fixedImage = Target.Read();
    CHECK(IsNear(fixedImage.AtClip(-0.5f, -0.5f), kRed));
    CHECK(IsNear(fixedImage.AtClip(0.5f, 0.5f), kBlack));

    gpu.DestroyVertexBuffer(fixedVertices);
    gpu.DestroyVertexBuffer(vertices);
    gpu.DestroyIndexBuffer(indices);
}

TEST_CASE_METHOD(Fixture, "A draw of 0 indices draws nothing, and one without a count draws the rest of the buffer", "[rendering]")
{
    GpuResourceManager& gpu = *Gpu().GPUResources;
    ProjectAssets assets(gpu, Project.Path());

    const MaterialHandle red = assets.GetMaterial("red.mat");
    REQUIRE(red);

    // The whole target, as the triangle under its diagonal and then the one over it
    const std::array<glm::vec3, 4> corners = { glm::vec3{ -1.0f, -1.0f, 0.5f }, { 1.0f, -1.0f, 0.5f }, { 1.0f, 1.0f, 0.5f }, { -1.0f, 1.0f, 0.5f } };
    const std::array<uint16_t, 6> quad = { 0, 1, 2, 0, 2, 3 };
    const VertexBufferHandle vertices = gpu.CreateVertexBuffer({ .Layout = { ShaderDataType::Float3 }, .Size = sizeof(corners), .Usage = BufferUsage::Static }, corners.data());
    const IndexBufferHandle indices = gpu.CreateIndexBuffer({ .Size = sizeof(quad), .Usage = BufferUsage::Static, .Type = IndexType::UInt16 }, quad.data());
    REQUIRE(vertices);
    REQUIRE(indices);

    const auto draw = [&](std::uint32_t firstIndex, std::optional<std::uint32_t> indexCount)
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            frame.AddPass(Pass()).Draw({ .VertexBuffer = vertices, .IndexBuffer = indices, .Material = red, .FirstIndex = firstIndex, .IndexCount = indexCount });
        });

        return Target.Read();
    };

    const Image none = draw(0, 0);
    CHECK(IsNear(none.AtClip(0.5f, -0.5f), kBlack));
    CHECK(IsNear(none.AtClip(-0.5f, 0.5f), kBlack));

    const Image whole = draw(0, std::nullopt);
    CHECK(IsNear(whole.AtClip(0.5f, -0.5f), kRed));
    CHECK(IsNear(whole.AtClip(-0.5f, 0.5f), kRed));

    const Image rest = draw(3, std::nullopt);
    CHECK(IsNear(rest.AtClip(0.5f, -0.5f), kBlack));
    CHECK(IsNear(rest.AtClip(-0.5f, 0.5f), kRed));

    gpu.DestroyVertexBuffer(vertices);
    gpu.DestroyIndexBuffer(indices);
}

TEST_CASE_METHOD(Fixture, "Updating a region of a texture changes only that region", "[rendering]")
{
    Project.Write("point.hlsl", kPointSampledShader);
    Project.Write("point.mat", R"({ "shader": "point.hlsl", "cull": "none" })");
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    GpuResourceManager& gpu = *Gpu().GPUResources;
    ProjectAssets assets(gpu, Project.Path());

    const GpuMesh* mesh = assets.GetMesh("all.obj");
    const MaterialHandle material = assets.GetMaterial("point.mat");
    REQUIRE(mesh);
    REQUIRE(material);

    // Four red texels. The mesh importer flips V, so the first row is the top of the quad.
    const std::array<unsigned char, 16> red = { 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255 };
    const TextureHandle texture = gpu.CreateTexture({ .Width = 2, .Height = 2 }, red.data());
    REQUIRE(texture);
    gpu.UpdateMaterial(material, kNoCull, MaterialProperties().SetTexture("Albedo", texture));

    const auto render = [&]
    {
        RenderOneFrame([&](FrameRecorder& frame) { frame.AddPass(Pass()).DrawMesh(*mesh, {}, {}, { .MaterialOverride = material }); });
        return Target.Read();
    };

    const Image before = render();
    CHECK(IsNear(before.AtClip(-0.5f, -0.5f), kRed));
    CHECK(IsNear(before.AtClip(0.5f, -0.5f), kRed));

    // The texel right of the first one
    const std::array<unsigned char, 4> green = { 0, 255, 0, 255 };
    gpu.UpdateTexture(texture, { 1, 0, 1, 1 }, green.data());

    const Image after = render();
    CHECK(IsNear(after.AtClip(0.5f, 0.5f), kGreen));
    CHECK(IsNear(after.AtClip(-0.5f, 0.5f), kRed));
    CHECK(IsNear(after.AtClip(-0.5f, -0.5f), kRed));
    CHECK(IsNear(after.AtClip(0.5f, -0.5f), kRed));

    // A region of several rows has them one after the other
    const std::array<unsigned char, 8> blue = { 0, 0, 255, 255, 0, 0, 255, 255 };
    gpu.UpdateTexture(texture, { 0, 0, 1, 2 }, blue.data());

    const glm::ivec3 kBlue(0, 0, 255);
    const Image column = render();
    CHECK(IsNear(column.AtClip(-0.5f, -0.5f), kBlue));
    CHECK(IsNear(column.AtClip(-0.5f, 0.5f), kBlue));
    CHECK(IsNear(column.AtClip(0.5f, 0.5f), kGreen));
    CHECK(IsNear(column.AtClip(0.5f, -0.5f), kRed));

    // What can't be updated is reported, and left as it was
    gpu.UpdateTexture(texture, { 1, 1, 2, 1 }, red.data());
    CHECK(ExpectLoggedErrors("outside the texture") == 1);

    const TextureHandle mipped = gpu.CreateTexture({ .Width = 2, .Height = 2, .MipLevels = 2 }, red.data());
    REQUIRE(mipped);
    gpu.UpdateTexture(mipped, { 0, 0, 1, 1 }, green.data());
    CHECK(ExpectLoggedErrors("mip levels") == 1);

    CHECK(IsNear(render().AtClip(0.5f, -0.5f), kRed));

    gpu.DestroyTexture(mipped);
    gpu.UpdateMaterial(material, kNoCull, {});
    gpu.DestroyTexture(texture);
}

namespace
{
    // Draws the color from a vertex attribute of four bytes
    constexpr std::string_view kVertexColorShader = R"(
#include "crimson/bindings.hlsli"

struct VertexInput
{
    float3 Position : POSITION;
    float4 Color : COLOR;
};

struct VertexOutput
{
    float4 ClipPosition : SV_Position;
    float4 Color : COLOR;
};

VertexOutput VSMain(VertexInput input)
{
    VertexOutput output;
    output.ClipPosition = mul(GetView().ViewProj, mul(GetObjectData().Transform, float4(input.Position, 1.0)));
    output.Color = input.Color;
    return output;
}

float4 PSMain(VertexOutput input) : SV_Target { return input.Color; }
)";

    struct ColoredVertex
    {
        glm::vec3 Position;
        std::array<unsigned char, 4> Color;
    };

    static_assert(sizeof(ColoredVertex) == 16);
}

TEST_CASE_METHOD(Fixture, "A texture updated every frame shows what it held when each frame was submitted", "[rendering]")
{
    Project.Write("point.hlsl", kPointSampledShader);
    Project.Write("point.mat", R"({ "shader": "point.hlsl", "cull": "none" })");
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    GpuResourceManager& gpu = *Gpu().GPUResources;
    ProjectAssets assets(gpu, Project.Path());

    const GpuMesh* mesh = assets.GetMesh("all.obj");
    const MaterialHandle material = assets.GetMaterial("point.mat");
    REQUIRE(mesh);
    REQUIRE(material);

    const std::array<unsigned char, 4> red = { 255, 0, 0, 255 };
    const TextureHandle texture = gpu.CreateTexture({ .Width = 1, .Height = 1 }, red.data());
    REQUIRE(texture);
    gpu.UpdateMaterial(material, kNoCull, MaterialProperties().SetTexture("Albedo", texture));

    // A target for every frame, read only at the end, so the frames really are in flight together
    constexpr int kFrames = kMaxFramesInFlight + 1;
    static_assert(kFrames == 3, "The colors and the checks below are one for each of three frames");
    constexpr std::array<std::array<unsigned char, 4>, kFrames> kColors = {{ { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 } }};
    std::vector<std::unique_ptr<OffscreenTarget>> targets;

    for (int i = 0; i < kFrames; ++i)
    {
        targets.push_back(std::make_unique<OffscreenTarget>(kSize, kSize));
        gpu.UpdateTexture(texture, { 0, 0, 1, 1 }, kColors[i].data());

        // Updated again before the frame, so only the last update of a frame counts
        if (i == 1)
            gpu.UpdateTexture(texture, { 0, 0, 1, 1 }, kColors[i].data());

        RenderOneFrame([&](FrameRecorder& frame)
        {
            frame.AddPass({ .Colors = { targets.back()->Color() }, .Depth = targets.back()->Depth(), .Clear = { .Flags = ClearFlags::Color | ClearFlags::Depth, .Color = kClearColor } })
                .DrawMesh(*mesh, {}, {}, { .MaterialOverride = material });
        });
    }

    CHECK(IsNear(targets[0]->Read().AtClip(0.0f, 0.0f), kRed));
    CHECK(IsNear(targets[1]->Read().AtClip(0.0f, 0.0f), kGreen));
    CHECK(IsNear(targets[2]->Read().AtClip(0.0f, 0.0f), glm::ivec3(0, 0, 255)));

    gpu.UpdateMaterial(material, kNoCull, {});
    gpu.DestroyTexture(texture);
}

TEST_CASE_METHOD(Fixture, "A material updated every frame shows the values it had when each frame was submitted", "[rendering]")
{
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    GpuResourceManager& gpu = *Gpu().GPUResources;
    ProjectAssets assets(gpu, Project.Path());

    const GpuMesh* mesh = assets.GetMesh("all.obj");
    const MaterialHandle material = assets.GetMaterial("red.mat");
    REQUIRE(mesh);
    REQUIRE(material);

    // A target for every frame, read only at the end, so the frames really are in flight together
    constexpr int kFrames = kMaxFramesInFlight + 1;
    static_assert(kFrames == 3, "The colors and the checks below are one for each of three frames");
    constexpr std::array<glm::vec4, kFrames> kColors = { glm::vec4(1.0f, 0.0f, 0.0f, 1.0f), glm::vec4(0.0f, 1.0f, 0.0f, 1.0f), glm::vec4(0.0f, 0.0f, 1.0f, 1.0f) };
    std::vector<std::unique_ptr<OffscreenTarget>> targets;

    for (int i = 0; i < kFrames; ++i)
    {
        targets.push_back(std::make_unique<OffscreenTarget>(kSize, kSize));

        // Updated twice before the frame, with another color first, so only the last update of a frame counts
        if (i == 1)
            gpu.UpdateMaterial(material, kNoCull, MaterialProperties().Set("Color", kColors[0]));

        gpu.UpdateMaterial(material, kNoCull, MaterialProperties().Set("Color", kColors[i]));

        RenderOneFrame([&](FrameRecorder& frame)
        {
            frame.AddPass({ .Colors = { targets.back()->Color() }, .Depth = targets.back()->Depth(), .Clear = { .Flags = ClearFlags::Color | ClearFlags::Depth, .Color = kClearColor } })
                .DrawMesh(*mesh, {}, {}, { .MaterialOverride = material });
        });
    }

    CHECK(IsNear(targets[0]->Read().AtClip(0.0f, 0.0f), kRed));
    CHECK(IsNear(targets[1]->Read().AtClip(0.0f, 0.0f), kGreen));
    CHECK(IsNear(targets[2]->Read().AtClip(0.0f, 0.0f), glm::ivec3(0, 0, 255)));
}

TEST_CASE_METHOD(Fixture, "A material's texture swapped every frame shows the one it had when each frame was submitted", "[rendering]")
{
    Project.Write("point.hlsl", kPointSampledShader);
    Project.Write("point.mat", R"({ "shader": "point.hlsl", "cull": "none" })");
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    GpuResourceManager& gpu = *Gpu().GPUResources;
    ProjectAssets assets(gpu, Project.Path());

    const GpuMesh* mesh = assets.GetMesh("all.obj");
    const MaterialHandle material = assets.GetMaterial("point.mat");
    REQUIRE(mesh);
    REQUIRE(material);

    constexpr int kFrames = kMaxFramesInFlight + 1;
    static_assert(kFrames == 3, "The colors and the checks below are one for each of three frames");
    constexpr std::array<std::array<unsigned char, 4>, kFrames> kColors = {{ { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 } }};
    std::array<TextureHandle, kFrames> textures{};

    for (int i = 0; i < kFrames; ++i)
    {
        textures[i] = gpu.CreateTexture({ .Width = 1, .Height = 1 }, kColors[i].data());
        REQUIRE(textures[i]);
    }

    // A target for every frame, read only at the end, so the frames really are in flight together
    std::vector<std::unique_ptr<OffscreenTarget>> targets;

    const auto render = [&]
    {
        targets.push_back(std::make_unique<OffscreenTarget>(kSize, kSize));

        RenderOneFrame([&](FrameRecorder& frame)
        {
            frame.AddPass({ .Colors = { targets.back()->Color() }, .Depth = targets.back()->Depth(), .Clear = { .Flags = ClearFlags::Color | ClearFlags::Depth, .Color = kClearColor } })
                .DrawMesh(*mesh, {}, {}, { .MaterialOverride = material });
        });
    };

    for (int i = 0; i < kFrames; ++i)
    {
        // Swapped twice before the frame, to another texture first, so only the last update of a frame counts
        if (i == 1)
            gpu.UpdateMaterial(material, kNoCull, MaterialProperties().SetTexture("Albedo", textures[0]));

        gpu.UpdateMaterial(material, kNoCull, MaterialProperties().SetTexture("Albedo", textures[i]));
        render();
    }

    // An update that leaves the texture out goes back to the slot's default
    gpu.UpdateMaterial(material, kNoCull, {});
    render();

    CHECK(IsNear(targets[0]->Read().AtClip(0.0f, 0.0f), kRed));
    CHECK(IsNear(targets[1]->Read().AtClip(0.0f, 0.0f), kGreen));
    CHECK(IsNear(targets[2]->Read().AtClip(0.0f, 0.0f), glm::ivec3(0, 0, 255)));
    CHECK(IsNear(targets[3]->Read().AtClip(0.0f, 0.0f), glm::ivec3(255, 255, 255)));

    for (const TextureHandle texture : textures)
        gpu.DestroyTexture(texture);
}

TEST_CASE_METHOD(Fixture, "An empty texture slot shows the default its shader declares, whatever sets or leaves it out", "[rendering]")
{
    // The point sampled shader with its slot declared as a normal map, and a second slot that keeps the white default
    std::string shader(kPointSampledShader);
    const std::string_view slot = "Texture2D Albedo : register(t0, space1);";
    shader.replace(shader.find(slot), slot.size(), "Texture2D Albedo : register(t0, space1); // @default normal");

    Project.Write("normal.hlsl", shader);
    Project.Write("normal.mat", R"({ "shader": "normal.hlsl", "cull": "none" })");
    Project.Write("white.hlsl", kPointSampledShader);
    Project.Write("white.mat", R"({ "shader": "white.hlsl", "cull": "none" })");
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    GpuResourceManager& gpu = *Gpu().GPUResources;
    ProjectAssets assets(gpu, Project.Path());

    const GpuMesh* mesh = assets.GetMesh("all.obj");
    const MaterialHandle normal = assets.GetMaterial("normal.mat");
    const MaterialHandle white = assets.GetMaterial("white.mat");
    REQUIRE(mesh);
    REQUIRE(normal);
    REQUIRE(white);

    const auto render = [&](MaterialHandle material, const MaterialProperties& properties = {})
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            frame.AddPass(Pass()).DrawMesh(*mesh, {}, {}, { .MaterialOverride = material, .Properties = frame.AddProperties(properties) });
        });

        return Target.Read().AtClip(0.0f, 0.0f);
    };

    const glm::ivec3 flatNormal(128, 128, 255);

    // As created, with no texture
    CHECK(IsNear(render(normal), flatNormal));
    CHECK(IsNear(render(white), glm::ivec3(255, 255, 255)));

    // A draw that brings no texture for the slot
    CHECK(IsNear(render(normal, MaterialProperties().Set("NotInTheShader", 1.0f)), flatNormal));

    // After an update that has a texture and one that leaves it out again
    const std::array<unsigned char, 4> red = { 255, 0, 0, 255 };
    const TextureHandle texture = gpu.CreateTexture({ .Width = 1, .Height = 1 }, red.data());
    REQUIRE(texture);

    gpu.UpdateMaterial(normal, kNoCull, MaterialProperties().SetTexture("Albedo", texture));
    CHECK(IsNear(render(normal), kRed));

    gpu.UpdateMaterial(normal, kNoCull, {});
    CHECK(IsNear(render(normal), flatNormal));

    gpu.DestroyTexture(texture);
}

TEST_CASE_METHOD(Fixture, "A value of another type than its property is warned about once, however often it is drawn or updated", "[rendering]")
{
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    GpuResourceManager& gpu = *Gpu().GPUResources;
    ProjectAssets assets(gpu, Project.Path());

    const GpuMesh* mesh = assets.GetMesh("all.obj");
    const MaterialHandle material = assets.GetMaterial("red.mat");
    REQUIRE(mesh);
    REQUIRE(material);

    const LogCounter warnings(LogLevel::Warn, "so the value is skipped");

    // The draw's value is skipped, so the draw shows its material's own color
    for (int i = 0; i < 3; ++i)
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            frame.AddPass(Pass()).DrawMesh(*mesh, {}, {}, { .MaterialOverride = material,
                .Properties = frame.AddProperties(MaterialProperties().Set("Color", glm::vec2(0.0f, 1.0f))) });
        });

        CHECK(IsNear(Target.Read().AtClip(0.0f, 0.0f), kRed));
    }

    CHECK(warnings.Count() == 1);

    for (int i = 0; i < 3; ++i)
        gpu.UpdateMaterial(material, kNoCull, MaterialProperties().Set("Color", glm::vec3(0.0f, 1.0f, 0.0f)));

    // The updates warn through their own warnings, apart from the draws'
    CHECK(warnings.Count() == 2);
}

TEST_CASE_METHOD(Fixture, "A draw's scissor and base vertex pick what it draws and where", "[rendering]")
{
    Project.Write("vertex_color.hlsl", kVertexColorShader);
    Project.Write("vertex_color.mat", R"({ "shader": "vertex_color.hlsl", "cull": "none" })");

    GpuResourceManager& gpu = *Gpu().GPUResources;
    ProjectAssets assets(gpu, Project.Path());

    const MaterialHandle material = assets.GetMaterial("vertex_color.mat");
    REQUIRE(material);

    // The left half of the target and then its right half, in one buffer
    constexpr std::array<unsigned char, 4> kLime = { 128, 255, 0, 255 };
    const std::array<ColoredVertex, 8> vertices = {
        ColoredVertex{ { -1.0f, -1.0f, 0.5f }, kLime }, ColoredVertex{ { 0.0f, -1.0f, 0.5f }, kLime },
        ColoredVertex{ { 0.0f, 1.0f, 0.5f }, kLime }, ColoredVertex{ { -1.0f, 1.0f, 0.5f }, kLime },
        ColoredVertex{ { 0.0f, -1.0f, 0.5f }, kLime }, ColoredVertex{ { 1.0f, -1.0f, 0.5f }, kLime },
        ColoredVertex{ { 1.0f, 1.0f, 0.5f }, kLime }, ColoredVertex{ { 0.0f, 1.0f, 0.5f }, kLime },
    };
    const std::array<uint16_t, 6> indices = { 0, 1, 2, 0, 2, 3 };

    const VertexBufferHandle vertexBuffer = gpu.CreateVertexBuffer(
        { .Layout = { ShaderDataType::Float3, ShaderDataType::UByte4Norm }, .Size = sizeof(vertices), .Usage = BufferUsage::Static }, vertices.data());
    const IndexBufferHandle indexBuffer = gpu.CreateIndexBuffer({ .Size = sizeof(indices), .Usage = BufferUsage::Static, .Type = IndexType::UInt16 }, indices.data());
    REQUIRE(vertexBuffer);
    REQUIRE(indexBuffer);

    const auto draw = [&](int32_t baseVertex, std::optional<RenderRect> scissor)
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            frame.AddPass(Pass()).Draw({ .VertexBuffer = vertexBuffer, .IndexBuffer = indexBuffer, .Material = material, .Scissor = scissor, .BaseVertex = baseVertex });
        });

        return Target.Read();
    };

    // The same four indices find the left quad or the right one, and the bytes arrive as the floats 0.5 and 1
    const Image left = draw(0, std::nullopt);
    CHECK(IsNear(left.AtClip(-0.5f, 0.0f), glm::ivec3(128, 255, 0), 2));
    CHECK(IsNear(left.AtClip(0.5f, 0.0f), kBlack));

    const Image right = draw(4, std::nullopt);
    CHECK(IsNear(right.AtClip(0.5f, 0.0f), glm::ivec3(128, 255, 0), 2));
    CHECK(IsNear(right.AtClip(-0.5f, 0.0f), kBlack));

    // The bottom left quarter, counting rows from the bottom of clip space like the viewport does
    const Image cut = draw(0, RenderRect{ 0, 0, kSize / 2, kSize / 2 });
    CHECK(IsNear(cut.AtClip(-0.5f, -0.5f), glm::ivec3(128, 255, 0), 2));
    CHECK(IsNear(cut.AtClip(-0.5f, 0.5f), kBlack));
    CHECK(IsNear(cut.AtClip(0.5f, -0.5f), kBlack));

    // A scissor outside what is drawn leaves nothing
    const Image nothing = draw(0, RenderRect{ kSize / 2, 0, kSize / 2, kSize });
    CHECK(IsNear(nothing.AtClip(-0.5f, 0.0f), kBlack));
    CHECK(IsNear(nothing.AtClip(0.5f, 0.0f), kBlack));

    gpu.DestroyVertexBuffer(vertexBuffer);
    gpu.DestroyIndexBuffer(indexBuffer);
}

TEST_CASE_METHOD(Fixture, "An overlay pass draws in recorded order, blended, without depth", "[rendering]")
{
    Project.Write("half_green.mat", MakeMaterial("[0, 1, 0, 0.5]"));
    Project.Write("near.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f, 0.1f));
    Project.Write("far.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f, 0.9f));

    ProjectAssets assets(Project.Path());

    const GpuMesh* near = assets.GetMesh("near.obj");
    const GpuMesh* far = assets.GetMesh("far.obj");
    REQUIRE(near);
    REQUIRE(far);

    const MaterialHandle red = assets.GetMaterial("red.mat");
    const MaterialHandle halfGreen = assets.GetMaterial("half_green.mat");

    const auto render = [&](PassKind kind)
    {
        PassInfo info = Pass();
        info.Kind = kind;

        RenderOneFrame([&](FrameRecorder& frame)
        {
            // The nearer quad first, and the farther one, which depth would hide, after it
            PassBuilder pass = frame.AddPass(info);
            pass.DrawMesh(*near, {}, {}, { .MaterialOverride = red });
            pass.DrawMesh(*far, {}, {}, { .MaterialOverride = halfGreen });
        });

        return Target.Read().AtClip(0.0f, 0.0f);
    };

    // Half of the green over the red, even though it is farther away and its material is opaque
    CHECK(IsNear(render(PassKind::Overlay), glm::ivec3(127, 127, 0), 4));

    // A scene pass tests depth, so the nearer red one stays
    CHECK(IsNear(render(PassKind::Scene), kRed));
}

namespace
{
    // A texture and a color that multiplies it, which a draw can both replace
    constexpr std::string_view kTintedTextureShader = R"(
#include "crimson/bindings.hlsli"

cbuffer MaterialBlock : register(b0, space1) { float4 Tint; };
Texture2D Albedo : register(t0, space1);

struct VertexInput
{
    float3 Position : POSITION;
    float3 Normal : NORMAL;
    float2 UV : TEXCOORD0;
};

struct VertexOutput
{
    float4 ClipPosition : SV_Position;
    float2 UV : TEXCOORD0;
};

VertexOutput VSMain(VertexInput input)
{
    VertexOutput output;
    output.ClipPosition = mul(GetView().ViewProj, mul(GetObjectData().Transform, float4(input.Position, 1.0)));
    output.UV = input.UV;
    return output;
}

float4 PSMain(VertexOutput input) : SV_Target { return Albedo.Sample(LinearWrap, input.UV) * Tint; }
)";
}

TEST_CASE_METHOD(Fixture, "Material properties change one draw, not its material", "[rendering]")
{
    Project.Write("left.obj", MakeQuad(-1.0f, -1.0f, 0.0f, 1.0f));
    Project.Write("right.obj", MakeQuad(0.0f, -1.0f, 1.0f, 1.0f));
    Project.Write("textured.hlsl", kTintedTextureShader);
    Project.Write("image.bmp", MakeImage());
    Project.Write("textured.mat", R"({ "shader": "textured.hlsl", "cull": "none", "textures": { "Albedo": "image.bmp" }, "vectors": { "Tint": [1, 1, 1, 1] } })");
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    GpuResourceManager& gpu = *Gpu().GPUResources;
    ProjectAssets assets(gpu, Project.Path());

    const GpuMesh* left = assets.GetMesh("left.obj");
    const GpuMesh* right = assets.GetMesh("right.obj");
    const MaterialHandle red = assets.GetMaterial("red.mat");
    REQUIRE(left);
    REQUIRE(right);
    REQUIRE(red);

    const std::array<unsigned char, 4> greenTexel = { 0, 255, 0, 255 };
    const TextureHandle greenTexture = gpu.CreateTexture({ .Width = 1, .Height = 1 }, greenTexel.data());
    REQUIRE(greenTexture);

    // The same material twice: plain on the left, and with its color set on the right
    const auto renderColors = [&](bool withProperties)
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            PassBuilder pass = frame.AddPass(Pass());
            pass.DrawMesh(*left, {}, {}, { .MaterialOverride = red });

            DrawOptions options = { .MaterialOverride = red };

            // Names the shader lacks are left out, without an error
            if (withProperties)
            {
                options.Properties = frame.AddProperties(MaterialProperties()
                    .Set("Color", glm::vec4(0.0f, 1.0f, 0.0f, 1.0f))
                    .Set("NotInTheShader", 5.0f)
                    .SetTexture("AlsoNotInTheShader", greenTexture));
            }

            pass.DrawMesh(*right, {}, {}, options);
        });

        return Target.Read();
    };

    const Image withProperties = renderColors(true);
    CHECK(IsNear(withProperties.AtClip(-0.5f, 0.0f), kRed));
    CHECK(IsNear(withProperties.AtClip(0.5f, 0.0f), kGreen));

    // The material itself was left alone
    const Image without = renderColors(false);
    CHECK(IsNear(without.AtClip(-0.5f, 0.0f), kRed));
    CHECK(IsNear(without.AtClip(0.5f, 0.0f), kRed));

    // Textures: the blue image of the material, or the green one a draw brings
    const GpuMesh* all = assets.GetMesh("all.obj");
    const MaterialHandle textured = assets.GetMaterial("textured.mat");
    REQUIRE(all);
    REQUIRE(textured);

    const auto renderTextured = [&](const MaterialProperties& properties)
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            frame.AddPass(Pass()).DrawMesh(*all, {}, {}, { .MaterialOverride = textured, .Properties = frame.AddProperties(properties) });
        });

        return Target.Read().AtClip(0.0f, 0.0f);
    };

    CHECK(IsNear(renderTextured(MaterialProperties()), glm::ivec3(0, 0, 255)));
    CHECK(IsNear(renderTextured(MaterialProperties().SetTexture("Albedo", greenTexture)), kGreen));
    CHECK(IsNear(renderTextured(MaterialProperties().SetTexture("Albedo", greenTexture).Set("Tint", glm::vec4(0.5f, 0.5f, 0.5f, 1.0f))), glm::ivec3(0, 127, 0), 4));
    CHECK(IsNear(renderTextured(MaterialProperties()), glm::ivec3(0, 0, 255)));

    // Within one pass, the draw after one with its own texture has the material's again. An overlay keeps the order, so the
    // draw with properties comes first.
    PassInfo overlay = Pass();
    overlay.Kind = PassKind::Overlay;

    RenderOneFrame([&](FrameRecorder& frame)
    {
        PassBuilder pass = frame.AddPass(overlay);
        const MaterialPropertiesId green = frame.AddProperties(MaterialProperties().SetTexture("Albedo", greenTexture));

        pass.DrawMesh(*right, {}, {}, { .MaterialOverride = textured, .Properties = green });
        pass.DrawMesh(*left, {}, {}, { .MaterialOverride = textured });
    });

    const Image samePass = Target.Read();
    CHECK(IsNear(samePass.AtClip(0.5f, 0.0f), kGreen));
    CHECK(IsNear(samePass.AtClip(-0.5f, 0.0f), glm::ivec3(0, 0, 255)));

    gpu.DestroyTexture(greenTexture);
}

TEST_CASE_METHOD(Fixture, "A block's matrices, ints and bools are read by the shader where C++ and a material wrote them", "[rendering]")
{
    // Each channel reads one element at a place that a mix-up of rows and columns would miss
    Project.Write("block.hlsl", R"(
#include "crimson/bindings.hlsli"

cbuffer MaterialBlock : register(b0, space1)
{
    float2x3 Skew;
    float4x4 Full;
    uint Count;
    bool Flag;
};

float4 VSMain(float3 position : POSITION) : SV_Position
{
    return mul(GetView().ViewProj, mul(GetObjectData().Transform, float4(position, 1.0)));
}

float4 PSMain() : SV_Target
{
    return float4(Skew[0][2], Skew[1][0], Full[2][3], 1.0) * ((Count == 3 && Flag) ? 1.0 : 0.0);
}
)");
    Project.Write("block.mat", R"({ "shader": "block.hlsl", "cull": "none" })");

    // A material can't set a matrix, and gives the int and the bool as rounded numbers
    Project.Write("numbers.mat", R"({ "shader": "block.hlsl", "cull": "none", "floats": { "Count": 3, "Flag": 1 } })");
    Project.Write("all.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    ProjectAssets assets(*Gpu().GPUResources, Project.Path());
    const GpuMesh* mesh = assets.GetMesh("all.obj");
    const MaterialHandle material = assets.GetMaterial("block.mat");
    const MaterialHandle numbers = assets.GetMaterial("numbers.mat");
    REQUIRE(mesh);
    REQUIRE(material);
    REQUIRE(numbers);

    // glm names the columns first: a mat3x2 is HLSL's float2x3, and Skew[0][2] is its column 2 of row 0
    glm::mat3x2 skew(0.0f);
    skew[2][0] = 1.0f;
    skew[0][1] = 1.0f;

    glm::mat4 full(0.0f);
    full[3][2] = 1.0f;

    const auto render = [&](MaterialHandle drawn, MaterialProperties properties)
    {
        properties.Set("Skew", skew).Set("Full", full);

        RenderOneFrame([&](FrameRecorder& frame)
        {
            frame.AddPass(Pass()).DrawMesh(*mesh, {}, {}, { .MaterialOverride = drawn, .Properties = frame.AddProperties(properties) });
        });

        return Target.Read().AtClip(0.0f, 0.0f);
    };

    const auto with = [](uint32_t count, uint32_t flag) { return MaterialProperties().Set("Count", count).Set("Flag", flag); };

    CHECK(IsNear(render(material, with(3, 1)), glm::ivec3(255, 255, 255)));
    CHECK(IsNear(render(material, with(2, 1)), kBlack));
    CHECK(IsNear(render(material, with(3, 0)), kBlack));

    CHECK(IsNear(render(numbers, {}), glm::ivec3(255, 255, 255)));
}

TEST_CASE_METHOD(Fixture, "Many draws with their own properties, frame after frame", "[rendering]")
{
    Project.Write("textured.hlsl", kTintedTextureShader);
    Project.Write("image.bmp", MakeImage());
    Project.Write("textured.mat", R"({ "shader": "textured.hlsl", "cull": "none", "textures": { "Albedo": "image.bmp" }, "vectors": { "Tint": [1, 1, 1, 1] } })");
    Project.Write("cell.obj", MakeQuad(-1.0f, -1.0f, 1.0f, 1.0f));

    GpuResourceManager& gpu = *Gpu().GPUResources;
    ProjectAssets assets(gpu, Project.Path());

    const GpuMesh* cell = assets.GetMesh("cell.obj");
    const MaterialHandle textured = assets.GetMaterial("textured.mat");
    REQUIRE(cell);
    REQUIRE(textured);

    // The material's image is blue, so a color other than blue shows that the draw's own texture and tint are both used
    const std::array<unsigned char, 4> whiteTexel = { 255, 255, 255, 255 };
    const TextureHandle white = gpu.CreateTexture({ .Width = 1, .Height = 1 }, whiteTexel.data());
    REQUIRE(white);

    // A grid of cells, each its own draw with its own tint: more than a pool of the first frame's size would hold
    constexpr int kColumns = 20;
    constexpr int kRows = 15;
    constexpr int kCells = kColumns * kRows;

    const auto tintOf = [](int index) { return glm::vec3(index % 3 == 0 ? 1.0f : 0.0f, index % 3 == 1 ? 1.0f : 0.0f, index % 3 == 2 ? 1.0f : 0.0f); };
    const auto centerOf = [](int index) { return glm::vec2(-1.0f + (static_cast<float>(index % kColumns) + 0.5f) * 2.0f / kColumns, -1.0f + (static_cast<float>(index / kColumns) + 0.5f) * 2.0f / kRows); };

    // Few draws first, then many, over more frames than there are frames in flight: every slot creates its pool and buffer, and
    // then replaces the ones it used with larger ones, and reuses those
    constexpr std::array<int, 4> kDrawCounts = { 10, 10, kCells, kCells };

    for (std::size_t frameNumber = 0; frameNumber < kDrawCounts.size(); ++frameNumber)
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            PassBuilder pass = frame.AddPass(Pass());

            for (int index = 0; index < kDrawCounts[frameNumber]; ++index)
            {
                const glm::vec2 center = centerOf(index);
                const ObjectId object = frame.AddObject(glm::translate(glm::mat4(1.0f), glm::vec3(center, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(0.4f / kColumns, 0.4f / kRows, 1.0f)));
                const MaterialPropertiesId properties = frame.AddProperties(MaterialProperties().Set("Tint", glm::vec4(tintOf(index), 1.0f)).SetTexture("Albedo", white));

                pass.DrawMesh(*cell, {}, object, { .MaterialOverride = textured, .Properties = properties });
            }
        });

        const Image image = Target.Read();

        for (const int index : { 0, 1, 2, 9, 17, 150, 299 })
        {
            if (index >= kDrawCounts[frameNumber])
                continue;

            const glm::vec2 center = centerOf(index);
            const glm::vec3 tint = tintOf(index);

            CAPTURE(frameNumber, index);
            CHECK(IsNear(image.AtClip(center.x, center.y), glm::ivec3(tint * 255.0f), 4));
        }
    }

    gpu.DestroyTexture(white);
}
