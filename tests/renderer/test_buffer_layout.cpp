#include <catch2/catch_test_macros.hpp>

#include <glm/glm.hpp>

#include <crimson/renderer/buffer_layout.hpp>

using namespace crimson;

TEST_CASE("Sizes and component counts of the shader types", "[buffer layout]")
{
    CHECK(shader_data::Size(ShaderDataType::Float3) == 12);
    CHECK(shader_data::Size(ShaderDataType::UInt4) == 16);
    CHECK(shader_data::Size(ShaderDataType::UByte4Norm) == 4);
    CHECK(shader_data::ComponentCount(ShaderDataType::UByte4Norm) == 4);

    // A matrix has no padding in its tight size
    CHECK(shader_data::Size(ShaderDataType::Float4x4) == 64);
    CHECK(shader_data::ComponentCount(ShaderDataType::Float4x4) == 16);
    CHECK(shader_data::Size(ShaderDataType::Int2x3) == 24);
    CHECK(shader_data::ComponentCount(ShaderDataType::UInt3x2) == 6);

    CHECK(shader_data::Rows(ShaderDataType::Float2x3) == 2);
    CHECK(shader_data::Columns(ShaderDataType::Float2x3) == 3);
    CHECK(shader_data::Rows(ShaderDataType::UInt4x2) == 4);
    CHECK(shader_data::Columns(ShaderDataType::UInt4x2) == 2);
    CHECK(shader_data::MatrixType(ShaderScalar::Int, 3, 4) == ShaderDataType::Int3x4);
}

TEST_CASE("The scalar of each type", "[buffer layout]")
{
    CHECK(shader_data::Scalar(ShaderDataType::Float2) == ShaderScalar::Float);
    CHECK(shader_data::Scalar(ShaderDataType::Int3) == ShaderScalar::Int);
    CHECK(shader_data::Scalar(ShaderDataType::UInt) == ShaderScalar::UInt);
    CHECK(shader_data::Scalar(ShaderDataType::Float3x3) == ShaderScalar::Float);
    CHECK(shader_data::Scalar(ShaderDataType::Int2x2) == ShaderScalar::Int);
    CHECK(shader_data::Scalar(ShaderDataType::UInt4x4) == ShaderScalar::UInt);
}

TEST_CASE("A matrix is not a vertex attribute", "[buffer layout]")
{
    CHECK(shader_data::IsVertexAttribute(ShaderDataType::Float4));
    CHECK(shader_data::IsVertexAttribute(ShaderDataType::UInt2));
    CHECK_FALSE(shader_data::IsVertexAttribute(ShaderDataType::Float2x2));
    CHECK_FALSE(shader_data::IsVertexAttribute(ShaderDataType::UInt4x4));
}

TEST_CASE("The type of a C++ value", "[buffer layout]")
{
    static_assert(shader_data::TypeOf<float>() == ShaderDataType::Float);
    static_assert(shader_data::TypeOf<glm::vec3>() == ShaderDataType::Float3);
    static_assert(shader_data::TypeOf<int32_t>() == ShaderDataType::Int);
    static_assert(shader_data::TypeOf<glm::ivec4>() == ShaderDataType::Int4);
    static_assert(shader_data::TypeOf<uint32_t>() == ShaderDataType::UInt);
    static_assert(shader_data::TypeOf<glm::uvec2>() == ShaderDataType::UInt2);

    // glm names the columns first
    static_assert(shader_data::TypeOf<glm::mat4>() == ShaderDataType::Float4x4);
    static_assert(shader_data::TypeOf<glm::mat4x3>() == ShaderDataType::Float3x4);
    static_assert(shader_data::TypeOf<glm::mat2x3>() == ShaderDataType::Float3x2);
    static_assert(shader_data::TypeOf<glm::imat2x2>() == ShaderDataType::Int2x2);
    static_assert(shader_data::TypeOf<glm::umat3x2>() == ShaderDataType::UInt2x3);

    static_assert(!shader_data::TypeOf<double>().has_value());
    static_assert(!shader_data::TypeOf<glm::dvec3>().has_value());
    static_assert(!shader_data::TypeOf<bool>().has_value());

    static_assert(ShaderValue<glm::vec4>);
    static_assert(!ShaderValue<char>);
    SUCCEED();
}
