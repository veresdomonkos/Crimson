#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <crimson/assets/asset_database.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/import_source.hpp>
#include <crimson/reflection/type_registry.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/assets/import_cache.hpp>
#include <crimson/assets/shader.hpp>

#include <crimson/core/log.hpp>
#include <crimson/renderer/shader_compiler.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>

#include "shader_cache_format.hpp"

#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace fs = std::filesystem;

namespace
{
    constexpr std::string_view kMinimalShader = R"(
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)";

    // PSDepth and annotations, to have everything a binary holds
    constexpr std::string_view kFullShader = R"(
cbuffer MaterialBlock : register(b0, space1)
{
    float Cutoff; // @default 0.5 @range 0 1
};
Texture2D Mask : register(t0, space1);

float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(Cutoff, 1.0, 1.0, 1.0); }
void PSDepth(float4 position : SV_Position) { clip(Mask.Load(int3(0, 0, 0)).a - Cutoff); }
)";

    constexpr std::string_view kHelperShader = R"(
#include "helper.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, HELPER_VALUE); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)";

    constexpr std::string_view kEngineIncludeShader = R"(
#include "crimson/math.hlsli"
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, PI); }
float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }
)";

    ImportCacheStats Since(const ImportCacheStats& before)
    {
        const ImportCacheStats now = ImportCache::Stats();
        return { now.Hits - before.Hits, now.Stores - before.Stores };
    }

    void CheckSame(const ShaderBinary& a, const ShaderBinary& b)
    {
        CHECK(a.Vertex == b.Vertex);
        CHECK(a.Pixel == b.Pixel);
        CHECK(a.PixelDepth == b.PixelDepth);
        CHECK(a.VertexInterface == b.VertexInterface);
        CHECK(a.PixelInterface == b.PixelInterface);
        CHECK(a.PixelDepthInterface == b.PixelDepthInterface);
    }

    // A project with one shader, loaded through a manager of its own each time, as every run of the editor does
    class ShaderProject
    {
    public:
        fs::path Assets() const { return m_temp.Path() / "assets"; }
        fs::path Cache() const { return m_temp.Path() / ".crimson" / "cache"; }

        void Write(const fs::path& relative, std::string_view contents) const { m_temp.Write(Assets() / relative, contents); }

        // As a run of the editor: opening the project compiles a shader that is new or changed, and loading it reads that
        // from the cache
        bool Load() const
        {
            ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, Assets(), Cache());
            AssetManager& assets = assetsRuntime.Assets();
            return assets.Find(assets.Load<Shader>("mine.hlsl")) != nullptr;
        }

    private:
        TempFolder m_temp;
    };
}

TEST_CASE("The compiler version is part of the key", "[shader cache]")
{
    const TempFolder temp;
    ImportCache cache;

    TypeRegistry types;
    const AssetDatabase database(types, temp.Path());

    AssetInfo info;
    info.Path = "mine.hlsl";

    ImporterInfo compiler1;
    compiler1.Tools = +[]() -> std::string_view { return "compiler 1"; };

    ImporterInfo compiler2;
    compiler2.Tools = +[]() -> std::string_view { return "compiler 2"; };

    ImportSource stored(info, {}, nullptr, cache, database, &compiler1);
    stored.StoreCached(kShaderCacheKind, "source", {}, "bytes");

    ImportSource same(info, {}, nullptr, cache, database, &compiler1);
    CHECK(same.FindCached(kShaderCacheKind, "source"));

    ImportSource other(info, {}, nullptr, cache, database, &compiler2);
    CHECK_FALSE(other.FindCached(kShaderCacheKind, "source"));
}

TEST_CASE("A shader binary is read back as it was written", "[shader cache]")
{
    const auto binary = shader_compiler::Compile("full", std::string(kFullShader), {}, GetEngineResources());
    REQUIRE(binary);
    REQUIRE_FALSE(binary->PixelDepth.empty());
    REQUIRE(binary->Annotations.contains("Cutoff"));

    const auto read = ReadShaderBinary(WriteShaderBinary(*binary));
    REQUIRE(read);
    CheckSame(*binary, *read);
    CHECK(read->Annotations.empty());
}

TEST_CASE("A broken shader payload is refused", "[shader cache]")
{
    const auto binary = shader_compiler::Compile("full", std::string(kFullShader), {}, GetEngineResources());
    REQUIRE(binary);

    const std::string bytes = WriteShaderBinary(*binary);
    REQUIRE(ReadShaderBinary(bytes));

    CHECK_FALSE(ReadShaderBinary(bytes.substr(0, bytes.size() / 2)));
    CHECK_FALSE(ReadShaderBinary(bytes.substr(0, bytes.size() - 1)));
    CHECK_FALSE(ReadShaderBinary(bytes + "x"));
    CHECK_FALSE(ReadShaderBinary(""));

    // The first stage's size is more than there is
    std::string hugeSize = bytes;
    const uint64_t huge = ~uint64_t(0) / 2;
    std::memcpy(hugeSize.data(), &huge, sizeof(huge));
    CHECK_FALSE(ReadShaderBinary(hugeSize));
}

TEST_CASE("A second load of the same shader is reused", "[shader cache]")
{
    const ShaderProject project;
    project.Write("mine.hlsl", kFullShader);

    const ImportCacheStats before = ImportCache::Stats();
    REQUIRE(project.Load());
    CHECK(Since(before).Stores == 1);
    CHECK(Since(before).Hits == 1);

    const ImportCacheStats beforeSecond = ImportCache::Stats();
    REQUIRE(project.Load());
    CHECK(Since(beforeSecond).Hits == 1);
    CHECK(Since(beforeSecond).Stores == 0);

    // Every load is a manager of its own, as the next run of the editor is, and reads the folder
    const ImportCacheStats beforeNewProcess = ImportCache::Stats();
    REQUIRE(project.Load());
    CHECK(Since(beforeNewProcess).Hits == 1);
    CHECK(Since(beforeNewProcess).Stores == 0);
}

TEST_CASE("Changing the source compiles again", "[shader cache]")
{
    const ShaderProject project;
    project.Write("mine.hlsl", kMinimalShader);
    REQUIRE(project.Load());

    project.Write("mine.hlsl", std::string(kMinimalShader) + " ");

    const ImportCacheStats before = ImportCache::Stats();
    CHECK(project.Load());
    CHECK(Since(before).Stores == 1);
    CHECK(Since(before).Hits == 1);
}

TEST_CASE("Changing an include in the shader's folder compiles again", "[shader cache]")
{
    const ShaderProject project;
    project.Write("helper.hlsli", "#define HELPER_VALUE 1.0\n");
    project.Write("mine.hlsl", kHelperShader);
    REQUIRE(project.Load());

    project.Write("helper.hlsli", "#define HELPER_VALUE 2.0\n");

    const ImportCacheStats before = ImportCache::Stats();
    CHECK(project.Load());
    CHECK(Since(before).Stores == 1);
    CHECK(Since(before).Hits == 1);
}

TEST_CASE("A project file shadowing an engine header compiles again", "[shader cache]")
{
    const ShaderProject project;
    project.Write("mine.hlsl", kEngineIncludeShader);
    REQUIRE(project.Load());

    project.Write("crimson/math.hlsli", "static const float PI = 3.0;\n");

    const ImportCacheStats before = ImportCache::Stats();
    CHECK(project.Load());
    CHECK(Since(before).Stores == 1);
    CHECK(Since(before).Hits == 1);
}

TEST_CASE("A stamp of another version of an engine header imports again, from the entry", "[shader cache]")
{
    const ShaderProject project;
    project.Write("mine.hlsl", kEngineIncludeShader);
    REQUIRE(project.Load());

    {
        ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, project.Assets(), project.Cache());
        const AssetID id = runtime.Assets().Database().Find<Shader>("mine.hlsl");

        ImportCache cache(project.Cache());
        std::optional<ImportStamp> stamp = cache.FindStamp(id);
        REQUIRE(stamp);

        const auto header = std::ranges::find(stamp->Dependencies, ImportDependency::Origin::Engine, &ImportDependency::From);
        REQUIRE(header != stamp->Dependencies.end());

        header->Hash = 12345;
        cache.StoreStamp(id, *stamp);
    }

    // The entry is made of the header as it is, so what stands in the way is only the stamp, and the compile isn't needed
    const ImportCacheStats before = ImportCache::Stats();
    CHECK(project.Load());
    CHECK(Since(before).Stores == 0);
    CHECK(Since(before).Hits == 2);
}

TEST_CASE("An unknown annotation warns on a cache hit too", "[shader cache]")
{
    const ShaderProject project;

    project.Write("mine.hlsl", R"(
cbuffer MaterialBlock : register(b0, space1)
{
    float Amount; // @bogus 1
};
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(Amount, 1.0, 1.0, 1.0); }
)");

    const LogCounter warnings(LogLevel::Warn, "can't be understood");

    REQUIRE(project.Load());
    const int afterFirst = warnings.Count();
    CHECK(afterFirst > 0);

    // Only read from the cache this time
    const ImportCacheStats beforeSecond = ImportCache::Stats();
    REQUIRE(project.Load());
    CHECK(warnings.Count() > afterFirst);
    CHECK(Since(beforeSecond).Hits == 1);
    CHECK(Since(beforeSecond).Stores == 0);
}

TEST_CASE("A failed compile isn't cached", "[shader cache]")
{
    const ShaderProject project;
    project.Write("mine.hlsl", "this does not compile");

    const LogCounter errors(LogLevel::Error, "[Shader]");
    const ImportCacheStats before = ImportCache::Stats();

    CHECK_FALSE(project.Load());
    const int afterFirst = errors.Count();
    CHECK(afterFirst > 0);

    CHECK_FALSE(project.Load());
    CHECK(errors.Count() > afterFirst);

    CHECK(Since(before).Stores == 0);
    CHECK(Since(before).Hits == 0);
    CHECK((!fs::exists(project.Cache()) || fs::is_empty(project.Cache())));
}
