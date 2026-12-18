#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>


#include <crimson/renderer/shader_compiler.hpp>

#include "opengl/spirv_to_glsl.hpp"
#include "crimson/renderer/shader_reflection.hpp"
#include "support/engine_resources.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

constexpr std::string_view kMinimalShader = R"(
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)";

constexpr uint32_t kSpirvMagic = 0x07230203;

// What a caller that has no use for knowing which files were read gives the compiler
static std::optional<std::string> ReadFile(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        return std::nullopt;

    std::stringstream contents;
    contents << stream.rdbuf();
    return std::move(contents).str();
}

// Everything a backend does with a shader that doesn't need a GPU, so a shader that only breaks on one backend is caught too
TEST_CASE("Every engine shader compiles, reflects and translates to GLSL", "[shaders]")
{
    int shaders = 0;

    for (const EmbeddedFile& file : tests::GetEngineResources())
    {
        if (!file.Path.ends_with(".hlsl"))
            continue;

        ++shaders;
        DYNAMIC_SECTION(file.Path)
        {
            const auto binary = shader_compiler::Compile(std::string(file.Path), std::string(file.Text()), {}, tests::GetEngineResources());
            REQUIRE(binary);
            REQUIRE_FALSE(binary->Vertex.empty());
            REQUIRE_FALSE(binary->Pixel.empty());
            CHECK(binary->Vertex[0] == kSpirvMagic);
            CHECK(binary->Pixel[0] == kSpirvMagic);

            CHECK(ReflectShaderInterface(*binary));

            std::vector<opengl::GlslTextureUnit> units;
            CHECK(opengl::TranslateSpirvToGlsl(binary->Vertex, units));
            CHECK(opengl::TranslateSpirvToGlsl(binary->Pixel, units));

            // OpenGL links the depth version as a program of its own
            if (!binary->PixelDepth.empty())
            {
                std::vector<opengl::GlslTextureUnit> depthUnits;
                CHECK(binary->PixelDepth[0] == kSpirvMagic);
                CHECK(opengl::TranslateSpirvToGlsl(binary->PixelDepth, depthUnits));
            }
        }
    }

    CHECK(shaders >= 10);
}

TEST_CASE("A shader can have its own depth version, for the shadows and the outline", "[shaders]")
{
    SECTION("S_Lit has one, which cuts out like it")
    {
        const EmbeddedFile* lit = FindEmbeddedFile(tests::GetEngineResources(), "shaders/S_Lit.hlsl");
        REQUIRE(lit);

        const auto binary = shader_compiler::Compile("S_Lit.hlsl", std::string(lit->Text()), {}, tests::GetEngineResources());
        REQUIRE(binary);
        CHECK_FALSE(binary->PixelDepth.empty());
    }

    SECTION("Without one there is none, and nothing goes wrong")
    {
        const auto binary = shader_compiler::Compile("minimal", std::string(kMinimalShader), {}, tests::GetEngineResources());
        REQUIRE(binary);
        CHECK(binary->PixelDepth.empty());
    }

    SECTION("What only it uses is part of the material")
    {
        const auto binary = shader_compiler::Compile("depth_only", std::string(kMinimalShader) + R"(
cbuffer MaterialBlock : register(b0, space1) { float Cutoff; };
Texture2D Mask : register(t0, space1);
void PSDepth(float4 position : SV_Position) { clip(Mask.Load(int3(0, 0, 0)).a - Cutoff); }
)", {}, tests::GetEngineResources());
        REQUIRE(binary);
        REQUIRE_FALSE(binary->PixelDepth.empty());

        const auto shaderInterface = ReflectShaderInterface(*binary);
        REQUIRE(shaderInterface);
        CHECK(shaderInterface->Textures.contains(PropertyId("Mask")));
        CHECK(shaderInterface->Properties.contains(PropertyId("Cutoff")));

        std::vector<opengl::GlslTextureUnit> units;
        CHECK(opengl::TranslateSpirvToGlsl(binary->PixelDepth, units));
    }
}

constexpr std::string_view kTextureArgumentShader = R"(
Texture2D HeightMap : register(t0, space1);
SamplerState LinearWrap : register(s0, space0);

float4 Fetch(Texture2D map, float2 uv) { return map.SampleGrad(LinearWrap, uv, ddx(uv), ddy(uv)); }

float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain(float2 uv : TEXCOORD0) : SV_Target { return Fetch(HeightMap, uv); }
)";

TEST_CASE("A texture passed to a function keeps its own name and unit on OpenGL", "[shaders]")
{
    const auto translate = [](std::string_view source, std::vector<opengl::GlslTextureUnit>& units)
    {
        const auto binary = shader_compiler::Compile("argument.hlsl", std::string(source), {}, tests::GetEngineResources());
        REQUIRE(binary);
        REQUIRE(opengl::TranslateSpirvToGlsl(binary->Pixel, units));
        return *binary;
    };

    SECTION("the unit is named after the texture the shader declared")
    {
        std::vector<opengl::GlslTextureUnit> units;
        const ShaderBinary binary = translate(kTextureArgumentShader, units);

        REQUIRE(units.size() == 1);
        CHECK(units[0].Texture == "HeightMap");
        CHECK(units[0].Sampler == "LinearWrap");

        const auto shaderInterface = ReflectShaderInterface(binary);
        REQUIRE(shaderInterface);
        REQUIRE(shaderInterface->Textures.contains(PropertyId("HeightMap")));
        CHECK(shaderInterface->Textures.at(PropertyId("HeightMap")).Binding == shader_bindings::kTextureShift);
        CHECK(shaderInterface->Textures.at(PropertyId("HeightMap")).Pixel);
    }

    SECTION("two call sites with different textures give two units")
    {
        std::vector<opengl::GlslTextureUnit> units;
        translate(R"(
Texture2D First : register(t0, space1);
Texture2D Second : register(t1, space1);
SamplerState LinearWrap : register(s0, space0);

float4 Fetch(Texture2D map, float2 uv) { return map.Sample(LinearWrap, uv); }

float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain(float2 uv : TEXCOORD0) : SV_Target { return Fetch(First, uv) + Fetch(Second, uv); }
)", units);

        REQUIRE(units.size() == 2);
        CHECK(((units[0].Texture == "First" && units[1].Texture == "Second") || (units[0].Texture == "Second" && units[1].Texture == "First")));
    }

    SECTION("a texture handed down through nested functions resolves to the global")
    {
        std::vector<opengl::GlslTextureUnit> units;
        translate(R"(
Texture2D HeightMap : register(t0, space1);
SamplerState LinearWrap : register(s0, space0);

float4 Inner(Texture2D map, float2 uv) { return map.Sample(LinearWrap, uv); }
float4 Outer(Texture2D map, float2 uv) { return Inner(map, uv * 2.0); }

float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain(float2 uv : TEXCOORD0) : SV_Target { return Outer(HeightMap, uv); }
)", units);

        REQUIRE(units.size() == 1);
        CHECK(units[0].Texture == "HeightMap");
    }

    SECTION("a gradient sample in a loop compiles and translates")
    {
        std::vector<opengl::GlslTextureUnit> units;
        translate(R"(
Texture2D HeightMap : register(t0, space1);
SamplerState LinearWrap : register(s0, space0);

float March(Texture2D map, float2 uv, int steps)
{
    float height = 0.0;
    [loop]
    for (int i = 0; i < steps; ++i)
        height += map.SampleGrad(LinearWrap, uv + i * 0.01, ddx(uv), ddy(uv)).r;
    return height;
}

float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain(float2 uv : TEXCOORD0) : SV_Target { return March(HeightMap, uv, 8); }
)", units);

        REQUIRE(units.size() == 1);
        CHECK(units[0].Texture == "HeightMap");
    }
}

TEST_CASE("A texture that is declared but not used is still in the shader's interface", "[shaders]")
{
    // Legalization drops it from the code that runs, but the material still has the slot
    const auto binary = shader_compiler::Compile("unused.hlsl", R"(
Texture2D Unused : register(t3, space1);

float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)", {}, tests::GetEngineResources());
    REQUIRE(binary);

    const auto shaderInterface = ReflectShaderInterface(*binary);
    REQUIRE(shaderInterface);
    REQUIRE(shaderInterface->Textures.contains(PropertyId("Unused")));
    CHECK(shaderInterface->Textures.at(PropertyId("Unused")).Binding == 3 + shader_bindings::kTextureShift);
}

TEST_CASE("Embedded files can be found by their path", "[shaders]")
{
    CHECK(FindEmbeddedFile(tests::GetEngineResources(), "shaders/crimson/bindings.hlsli") != nullptr);
    CHECK(FindEmbeddedFile(tests::GetEngineResources(), "no/such/file") == nullptr);
}

TEST_CASE("Broken shaders report failure instead of crashing", "[shaders]")
{
    CHECK_FALSE(shader_compiler::Compile("broken", "this does not compile", {}, tests::GetEngineResources()));
    CHECK_FALSE(shader_compiler::Compile("empty", "", {}, tests::GetEngineResources()));
    CHECK_FALSE(shader_compiler::Compile("missing include", "#include \"no/such/file.hlsli\"\n" + std::string(kMinimalShader), {}, tests::GetEngineResources()));
}

TEST_CASE("Shader includes look in the shader's folder, then in the engine's", "[shaders]")
{
    const TempFolder temp;

    SECTION("The engine's are found from any folder")
    {
        const std::string source = "#include \"crimson/lighting.hlsli\"\n" + std::string(kMinimalShader);
        CHECK(shader_compiler::Compile("project.hlsl", source, temp.Path(), tests::GetEngineResources(), ReadFile));
    }

    SECTION("And without any folder")
    {
        const std::string source = "#include \"crimson/lighting.hlsli\"\n" + std::string(kMinimalShader);
        CHECK(shader_compiler::Compile("embedded.hlsl", source, {}, tests::GetEngineResources()));
    }

    SECTION("The shader's own folder is used")
    {
        temp.Write("helper.hlsli", "#define HELPER_VALUE 1.0\n");
        const std::string source = "#include \"helper.hlsli\"\n" + std::string(kMinimalShader);
        CHECK(shader_compiler::Compile("project.hlsl", source, temp.Path(), tests::GetEngineResources(), ReadFile));
    }

    SECTION("And wins over the engine's")
    {
        temp.Write("crimson/bindings.hlsli", "this is not the engine's file");
        const std::string source = "#include \"crimson/bindings.hlsli\"\n" + std::string(kMinimalShader);
        CHECK_FALSE(shader_compiler::Compile("project.hlsl", source, temp.Path(), tests::GetEngineResources(), ReadFile));
    }
}

TEST_CASE("A compile lists the includes it read", "[shaders]")
{
    const TempFolder temp;
    const std::filesystem::path helper = temp.Write("helper.hlsli", "#include \"crimson/lighting.hlsli\"\n");

    std::vector<ShaderInclude> included;

    // The helper is the shader's own, and the engine header it includes is the engine's
    const auto checkIncludes = [&]
    {
        const auto own = std::ranges::find(included, "helper.hlsli", &ShaderInclude::Name);
        REQUIRE(own != included.end());
        CHECK(own->File == helper);
        CHECK(own->EnginePath.empty());
        CHECK(own->Text == "#include \"crimson/lighting.hlsli\"\n");

        const auto engine = std::ranges::find(included, "crimson/lighting.hlsli", &ShaderInclude::Name);
        REQUIRE(engine != included.end());
        CHECK(engine->File.empty());
        CHECK(engine->EnginePath == "shaders/crimson/lighting.hlsli");
        CHECK_FALSE(engine->Text.empty());

        CHECK(std::ranges::count(included, "helper.hlsli", &ShaderInclude::Name) == 1);
    };

    SECTION("When it compiles")
    {
        const std::string source = "#include \"helper.hlsli\"\n" + std::string(kMinimalShader);
        REQUIRE(shader_compiler::Compile("project.hlsl", source, temp.Path(), tests::GetEngineResources(), ReadFile, &included));
        checkIncludes();
    }

    SECTION("Even when it fails, as fixing an included file can fix it")
    {
        const std::string source = "#include \"helper.hlsli\"\nthis does not compile";
        REQUIRE_FALSE(shader_compiler::Compile("project.hlsl", source, temp.Path(), tests::GetEngineResources(), ReadFile, &included));
        checkIncludes();
    }
}

TEST_CASE("Annotations are read from the comments after declarations", "[shaders]")
{
    const auto annotations = shader_compiler::ParseAnnotations(R"(
// A comment @default 3 on its own line isn't about anything
cbuffer MaterialBlock : register(b0, space1)
{
    float4 Color; // @default 1 0.5 0 1
    float Roughness; // The surface's roughness. @default 0.5 @range 0 1
    float Plain; // no tags in here
    float Broken; // @default soon @range 1
};

Texture2D NormalMap : register(t1, space1); // @default normal
)");

    REQUIRE(annotations.contains("Color"));
    CHECK(annotations.at("Color").Default == std::vector{ 1.0f, 0.5f, 0.0f, 1.0f });
    CHECK_FALSE(annotations.at("Color").Range);

    REQUIRE(annotations.contains("Roughness"));
    CHECK(annotations.at("Roughness").Default == std::vector{ 0.5f });
    CHECK(annotations.at("Roughness").Range == std::pair{ 0.0f, 1.0f });

    REQUIRE(annotations.contains("NormalMap"));
    CHECK(annotations.at("NormalMap").Texture == ShaderTextureDefault::Normal);

    CHECK_FALSE(annotations.contains("Plain"));

    REQUIRE(annotations.contains("Broken"));
    CHECK(annotations.at("Broken").Default.empty());
    CHECK_FALSE(annotations.at("Broken").Range);
}

TEST_CASE("Annotations reach the shader's interface", "[shaders]")
{
    const auto binary = shader_compiler::Compile("annotated", R"(
#include "crimson/bindings.hlsli"

cbuffer MaterialBlock : register(b0, space1)
{
    float4 Tint; // @default 1 1 1 1
    float Amount; // @default 0.25 @range 0 2
    float WrongSize; // @default 1 2
    float2 Offset; // @default 1 1 @range 0.01 100
};

Texture2D Plain : register(t0, space1);
Texture2D Bumps : register(t1, space1); // @default normal

float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }

float4 PSMain() : SV_Target
{
    return Tint * Amount * WrongSize * Offset.x + Plain.Sample(LinearWrap, float2(0, 0)) + Bumps.Sample(LinearWrap, float2(0, 0));
}
)", {}, tests::GetEngineResources());
    REQUIRE(binary);

    const auto shader = ReflectShaderInterface(*binary);
    REQUIRE(shader);

    CHECK(shader->Properties.at(PropertyId("Tint")).Default.size() == 4);
    CHECK(shader->Properties.at(PropertyId("Amount")).Default == std::vector{ 0.25f });
    CHECK(shader->Properties.at(PropertyId("Amount")).Range == std::pair{ 0.0f, 2.0f });
    CHECK(shader->Properties.at(PropertyId("Offset")).Range == std::pair{ 0.01f, 100.0f });
    CHECK(shader->Properties.at(PropertyId("Offset")).Default.size() == 2);
    CHECK(shader->Properties.at(PropertyId("WrongSize")).Default.empty());
    CHECK(shader->Textures.at(PropertyId("Plain")).Default == ShaderTextureDefault::White);
    CHECK(shader->Textures.at(PropertyId("Bumps")).Default == ShaderTextureDefault::Normal);
}

TEST_CASE("A shader gets its camera from GetView, in either stage", "[shaders]")
{
    constexpr std::string_view kShader = R"(
#include "crimson/bindings.hlsli"

float4 VSMain(float3 position : POSITION) : SV_Position
{
    return mul(GetView().ViewProj, float4(position, 1.0));
}

float4 PSMain() : SV_Target
{
    return float4(GetView().CameraPosition.xyz, 1.0);
}
)";

    const auto binary = shader_compiler::Compile("view.hlsl", std::string(kShader), {}, tests::GetEngineResources());
    REQUIRE(binary);
    CHECK(ReflectShaderInterface(*binary));

    // Both stages have to end up with the same uniform for the draw's indices
    std::vector<opengl::GlslTextureUnit> units;
    const auto vertex = opengl::TranslateSpirvToGlsl(binary->Vertex, units);
    const auto pixel = opengl::TranslateSpirvToGlsl(binary->Pixel, units);
    REQUIRE(vertex);
    REQUIRE(pixel);
    CHECK(vertex->find(opengl::kDrawUniformName) != std::string::npos);
    CHECK(pixel->find(opengl::kDrawUniformName) != std::string::npos);
}

TEST_CASE("A shader with its material in space2, where it used to be, fails to import", "[shaders]")
{
    constexpr std::string_view kShader = R"(
cbuffer MaterialBlock : register(b0, space2) { float4 Color; };

float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return Color; }
)";

    const auto binary = shader_compiler::Compile("old_spaces.hlsl", std::string(kShader), {}, tests::GetEngineResources());
    REQUIRE(binary);
    CHECK_FALSE(ReflectShaderInterface(*binary));
}

TEST_CASE("Shaders can use the math constants and the space helpers", "[shaders]")
{
    constexpr std::string_view kShader = R"(
#include "crimson/transforms.hlsli"

struct VertexOutput
{
    float4 ClipPosition : SV_Position;
    float3 Value : VALUE;
};

VertexOutput VSMain(float3 position : POSITION, float3 normal : NORMAL)
{
    const float3 world = ObjectToWorldPosition(position);

    VertexOutput output;
    output.ClipPosition = ObjectToClip(position) + WorldToClip(world) * EPSILON;
    output.Value = WorldToObjectPosition(world) + WorldToObjectDirection(ObjectToWorldDirection(normal))
        + ObjectToWorldNormal(normal) + ObjectWorldPosition();
    return output;
}

float4 PSMain(VertexOutput input) : SV_Target
{
    return float4(input.Value * (PI + TAU + HALF_PI + INV_PI + E), 1.0);
}
)";

    const auto binary = shader_compiler::Compile("helpers.hlsl", std::string(kShader), {}, tests::GetEngineResources());
    REQUIRE(binary);
    CHECK(ReflectShaderInterface(*binary));

    std::vector<opengl::GlslTextureUnit> units;
    CHECK(opengl::TranslateSpirvToGlsl(binary->Vertex, units));
    CHECK(opengl::TranslateSpirvToGlsl(binary->Pixel, units));
}

TEST_CASE("The normal, parallax and projection helpers compile and translate to GLSL", "[shaders]")
{
    constexpr std::string_view kShader = R"(
#include "crimson/normals.hlsli"
#include "crimson/projections.hlsli"
#include "crimson/parallax.hlsli"

Texture2D Map : register(t0, space1);

struct VertexOutput
{
    float4 ClipPosition : SV_Position;
    float3 WorldPosition : WORLDPOSITION;
    float3 Normal : NORMAL;
    float4 Tangent : TANGENT;
};

VertexOutput VSMain(float3 position : POSITION, float3 normal : NORMAL, float4 tangent : TANGENT)
{
    VertexOutput output;
    output.WorldPosition = ObjectToWorldPosition(position);
    output.ClipPosition = WorldToClip(output.WorldPosition);
    output.Normal = ObjectToWorldNormal(normal);
    output.Tangent = ObjectToWorldTangent(tangent);
    return output;
}

float4 PSMain(VertexOutput input) : SV_Target
{
    const float4 texel = Map.Sample(LinearWrap, input.WorldPosition.xy);
    const float3 normal = normalize(input.Normal);
    const float3x3 frame = TangentFrame(normal, input.Tangent);

    float3 result = ReconstructNormalZ(texel.xy);
    result = BlendNormalsDefault(result, UnpackNormalXY(texel));
    result = BlendNormalsReoriented(result, UnpackNormalXYZ(texel));
    result = TangentToWorldDirection(result, frame) + WorldToObjectNormal(normal);

    float4 color = SamplePlanar(Map, LinearWrap, input.WorldPosition, float3(1, 0, 0), float3(0, -1, 0), 0.5);
    color += SampleTriplanarWorld(Map, LinearWrap, input.WorldPosition, normal, 1.0, 4.0);
    color += SampleBiplanarWorld(Map, LinearWrap, input.WorldPosition, normal, 1.0, 8.0);
    result += SampleTriplanarNormalWorld(Map, LinearWrap, input.WorldPosition, normal, 1.0, 4.0, 1.0);
    result += SampleBiplanarNormalWorld(Map, LinearWrap, input.WorldPosition, normal, 1.0, 8.0, 1.0);

    return float4(result + color.rgb * (INV_SQRT3 + FLT_MIN + FLT_MAX), 1.0);
}
)";

    const auto binary = shader_compiler::Compile("helpers.hlsl", std::string(kShader), {}, tests::GetEngineResources());
    REQUIRE(binary);
    CHECK(ReflectShaderInterface(*binary));

    std::vector<opengl::GlslTextureUnit> units;
    CHECK(opengl::TranslateSpirvToGlsl(binary->Vertex, units));
    CHECK(opengl::TranslateSpirvToGlsl(binary->Pixel, units));
}

TEST_CASE("Two names of one shader with the same PropertyId are reported", "[shaders]")
{
    ShaderNames seen;

    CHECK(AddShaderName(seen, PropertyId("Color"), "Color"));

    // The same name again is the same property, seen in another stage
    CHECK(AddShaderName(seen, PropertyId("Color"), "Color"));

    // The same id under another name, which no real names do, so it is made up here
    const LogCounter errors(LogLevel::Error, "have the same property id");
    CHECK_FALSE(AddShaderName(seen, PropertyId("Color"), "Tint"));
    CHECK(errors.Count() == 1);

    // The first name keeps the id
    REQUIRE(seen.size() == 1);
    CHECK(seen.at(PropertyId("Color")) == "Color");

    // Names that differ have ids that differ
    CHECK(AddShaderName(seen, PropertyId("Tint"), "Tint"));
    CHECK(errors.Count() == 1);
}
