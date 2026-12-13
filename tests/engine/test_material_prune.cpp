#include <catch2/catch_test_macros.hpp>

#include <crimson/asset_manager/assets/material.hpp>

using namespace crimson;

TEST_CASE("A material keeps what its shader has and drops the rest", "[materials]")
{
    ShaderInterface shader;
    shader.Properties[PropertyId("Color")] = {};
    shader.Textures[PropertyId("ColorMap")] = {};

    Material data;
    data.Properties["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
    data.Properties["Glow"] = 1.0f;
    data.Textures["ColorMap"] = {};
    data.Textures["NormalMap"] = {};

    CHECK(materials::PruneToShader(data, shader));
    CHECK(data.Properties.size() == 1);
    CHECK(data.Properties.contains("Color"));
    CHECK(data.Textures.size() == 1);
    CHECK(data.Textures.contains("ColorMap"));

    // Going back to a shader that has everything drops nothing
    CHECK_FALSE(materials::PruneToShader(data, shader));
}
