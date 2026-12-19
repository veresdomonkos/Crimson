#include "crimson/assets/shader.hpp"

#include <filesystem>
#include <string>

#include "crimson/assets/import_source.hpp"
#include "crimson/core/log.hpp"
#include "crimson/renderer/shader_compiler.hpp"
#include "crimson/types/type_builder.hpp"

#include "shader_cache_format.hpp"
#include "crimson/renderer/shader_reflection.hpp"
#include "crimson/assets/asset_builder.hpp"

namespace fs = std::filesystem;

namespace crimson
{
    // The text of what a new shader starts as, as a header can't hold one this long
    static constexpr std::string_view kNewShaderText = R"(// VSMain and PSMain are the entry points. The material's properties go in the one cbuffer in space1,
// and its textures in space1 too. A comment like "@default 0.5 @range 0 1" sets how a property starts.
// Time and DeltaTime, in seconds, come from crimson/bindings.hlsli. crimson/lighting.hlsli also brings
// crimson/math.hlsli (PI, TAU, EPSILON, ...) and crimson/transforms.hlsli (ObjectToWorldPosition, WorldToClip, ...).
#include "crimson/lighting.hlsli"

cbuffer MaterialBlock : register(b0, space1)
{
    float4 Color; // @default 1 1 1 1
    float Metallic; // @default 0 @range 0 1
    float Roughness; // @default 0.5 @range 0 1
};

Texture2D ColorMap : register(t0, space1);

struct VertexInput
{
    float3 Position : POSITION;
    float3 Normal : NORMAL;
    float2 UV : TEXCOORD0;
};

struct VertexOutput
{
    float4 ClipPosition : SV_Position;
    float3 Normal : NORMAL;
    float3 WorldPosition : WORLDPOSITION;
    float2 UV : TEXCOORD0;
};

VertexOutput VSMain(VertexInput input)
{
    const float3 worldPosition = ObjectToWorldPosition(input.Position);

    VertexOutput output;
    output.ClipPosition = WorldToClip(worldPosition);
    output.Normal = ObjectToWorldNormal(input.Normal);
    output.WorldPosition = worldPosition;
    output.UV = input.UV;
    return output;
}

float4 PSMain(VertexOutput input) : SV_Target
{
    const float4 base = Color * ColorMap.Sample(LinearWrap, input.UV);
    const float3 normal = normalize(input.Normal);

    Surface surface;
    surface.WorldPosition = input.WorldPosition;
    surface.Normal = normal;
    surface.GeometricNormal = normal;
    surface.Albedo = base.rgb;
    surface.Metallic = Metallic;
    surface.Roughness = Roughness;
    surface.Occlusion = 1.0;

    return float4(ComputeLightingBurley(surface), base.a);
}
)";

    namespace shaders
    {
        const std::string_view kNewSource = kNewShaderText;
    }

    void TypeDescription<Shader>::Describe(TypeBuilder<Shader>& type)
    {
        type.Facet<AssetBuilder<Shader>>()
            .Icon("file-code")
            .Color({ 0.52f, 0.46f, 0.70f });
    }

    void TypeDescription<ShaderImporter>::Describe(TypeBuilder<ShaderImporter>& type)
    {
        type.Facet<ImporterBuilder<ShaderImporter>>(std::vector<std::string>{ ".hlsl" })
            .Produces<Shader>()
            // Bump the version when the serialized binary changes, and with the pins of glslang and SPIRV-Tools, as their
            // reported versions can stay the same between two commits
            .Version(1)
            .Tools(shader_compiler::Version)
            .Creatable(shaders::kNewSource);
    }

    bool ShaderImporter::Import(ImportSource& source, ImportOutputs& outputs) const
    {
        const auto text = source.Read();
        if (!text)
            return false;

        std::optional<ShaderBinary> binary;

        if (const auto hit = source.FindCached(kShaderCacheKind, *text))
        {
            binary = ReadShaderBinary(*hit);

            // Annotations aren't cached, so that the warnings about ones that can't be understood show up every time
            if (binary)
                binary->Annotations = shader_compiler::ParseAnnotations(*text);
        }

        if (!binary)
        {
            const fs::path directory = source.File().parent_path();
            std::vector<ShaderInclude> includes;
            binary = shader_compiler::Compile(source.Info().Path, *text, directory, source.Database().EngineResources(), [&source](const fs::path& include) { return source.Read(include); }, &includes);

            if (!binary)
            {
                LOG_ERROR("[ShaderImporter] Compilation failed for '{}'", source.Info().Path);
                return false;
            }

            source.StoreCached(kShaderCacheKind, *text, ShaderDependencies(includes, directory), WriteShaderBinary(*binary));
        }

        std::optional<ShaderInterface> shaderInterface = ReflectShaderInterface(*binary);
        if (!shaderInterface)
        {
            LOG_ERROR("[ShaderImporter] '{}' doesn't fit the engine's shader interface", source.Info().Path);
            return false;
        }

        outputs.Main(Shader{ .Binary = std::move(*binary), .Interface = std::move(*shaderInterface) });
        return true;
    }
}
