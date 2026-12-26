#include <catch2/catch_test_macros.hpp>

#include <string>

#include <crimson/core/log.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/renderer/shader_compiler.hpp>

#include "crimson/editor/shader_error.hpp"

using namespace crimson;
using crimson::editor::FindShaderError;

// The compiler's wording is what a double click in the Console depends on, so it is read from a real error
TEST_CASE("The line of a shader's compile error is found in what the compiler logs", "[editor]")
{
    constexpr const char* kBroken = "float4 VSMain() : SV_Position { return 0; }\n"
                                    "float4 PSMain() : SV_Target\n"
                                    "{\n"
                                    "    return foam;\n"
                                    "}\n";

    std::string logged;
    const uint64_t subscription = Logger::Subscribe([&](LogLevel level, const std::string& message)
    {
        if (level == LogLevel::Error && logged.empty() && message.starts_with("[Shader]"))
            logged = message;
    });
    logged.clear(); // what was logged before this test

    const auto binary = shader_compiler::Compile("shaders/water.hlsl", kBroken, {}, GetEngineResources());
    Logger::Unsubscribe(subscription);

    REQUIRE_FALSE(binary);
    INFO(logged);

    const auto place = FindShaderError(logged);
    REQUIRE(place);
    CHECK(place->Path == "shaders/water.hlsl");
    CHECK(place->Line == 4);

    CHECK_FALSE(FindShaderError("[Assets] ERROR: shaders/water.hlsl:4: not a shader error"));
    CHECK_FALSE(FindShaderError("[Shader] Failed to legalize the SPIR-V of 'water'"));
}
