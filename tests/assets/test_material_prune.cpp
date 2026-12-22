#include <catch2/catch_test_macros.hpp>

#include <crimson/assets/import/imported_materials.hpp>
#include <crimson/assets/material.hpp>

using namespace crimson;

TEST_CASE("A material keeps what its shader has and drops the rest", "[materials]")
{
    ShaderInterface shader;
    shader.Properties[PropertyId("Color")] = { .Type = ShaderDataType::Float4 };
    shader.Properties[PropertyId("Amount")] = { .Type = ShaderDataType::Float };
    shader.Properties[PropertyId("Turn")] = { .Type = ShaderDataType::Float3x3 };
    shader.Textures[PropertyId("ColorMap")] = {};

    Material data;
    data.Vectors["Color"] = { 1.0f, 0.0f, 0.0f, 1.0f };
    data.Vectors["Turn"] = {};
    data.Floats["Amount"] = 0.5f;
    data.Floats["Glow"] = 1.0f;

    // Of the shader's, but as the other kind
    data.Vectors["Amount"] = {};
    data.Floats["Color"] = 1.0f;

    data.Textures["ColorMap"] = {};
    data.Textures["NormalMap"] = {};

    CHECK(materials::PruneToShader(data, shader));
    CHECK(data.Vectors.size() == 1);
    CHECK(data.Vectors.contains("Color"));
    CHECK(data.Floats.size() == 1);
    CHECK(data.Floats.contains("Amount"));
    CHECK(data.Textures.size() == 1);
    CHECK(data.Textures.contains("ColorMap"));

    // Going back to a shader that has everything drops nothing
    CHECK_FALSE(materials::PruneToShader(data, shader));
}

TEST_CASE("An import leaves out a value at the shader's default, by the numbers the property has", "[materials]")
{
    ShaderDefaults shader;
    shader.Annotations["EmissiveColor"] = { .Default = { 0.0f, 0.0f, 0.0f } };
    shader.Annotations["Metallic"] = { .Default = { 0.5f } };
    shader.Annotations["Unknown"] = {};

    Material data;

    SetProperty(data, shader, "EmissiveColor", glm::vec4(0.0f));
    SetProperty(data, shader, "Metallic", 0.5f);
    CHECK(data == Material{});

    SetProperty(data, shader, "EmissiveColor", glm::vec4(1.0f, 0.0f, 0.0f, 0.0f));
    SetProperty(data, shader, "Metallic", 1.0f);

    // One without a default is always written
    SetProperty(data, shader, "Unknown", 0.0f);

    CHECK(data.Vectors.at("EmissiveColor") == glm::vec4(1.0f, 0.0f, 0.0f, 0.0f));
    CHECK(data.Floats.at("Metallic") == 1.0f);
    CHECK(data.Floats.contains("Unknown"));
}
