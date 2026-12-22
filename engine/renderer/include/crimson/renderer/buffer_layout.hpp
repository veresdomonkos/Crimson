#pragma once
#include <cassert>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

#include <glm/glm.hpp>

namespace crimson
{
    // What a vertex attribute or a material block member is. Matrices are named like HLSL's floatRxC: R rows, C columns.
    // They are only for material blocks, and never a vertex attribute.
    enum class ShaderDataType
    {
        Float, Float2, Float3, Float4,
        UByte4Norm, // four bytes, which a shader reads as floats from 0 to 1
        Int, Int2, Int3, Int4,
        UInt, UInt2, UInt3, UInt4,

        Float2x2, Float2x3, Float2x4, Float3x2, Float3x3, Float3x4, Float4x2, Float4x3, Float4x4,
        Int2x2, Int2x3, Int2x4, Int3x2, Int3x3, Int3x4, Int4x2, Int4x3, Int4x4,
        UInt2x2, UInt2x3, UInt2x4, UInt3x2, UInt3x3, UInt3x4, UInt4x2, UInt4x3, UInt4x4
    };

    // What the components of a type are
    enum class ShaderScalar
    {
        Float, Int, UInt
    };

    namespace shader_data
    {
        static constexpr bool IsMatrix(ShaderDataType type)
        {
            return type >= ShaderDataType::Float2x2;
        }

        // The matrices are in order by scalar, then rows, then columns, nine of each
        static constexpr int MatrixIndex(ShaderDataType type)
        {
            return static_cast<int>(type) - static_cast<int>(ShaderDataType::Float2x2);
        }

        // Rows is 2 to 4, and so is columns
        static constexpr ShaderDataType MatrixType(ShaderScalar scalar, uint32_t rows, uint32_t columns)
        {
            return static_cast<ShaderDataType>(static_cast<int>(ShaderDataType::Float2x2) + static_cast<int>(scalar) * 9
                                               + static_cast<int>(rows - 2) * 3 + static_cast<int>(columns - 2));
        }

        static constexpr ShaderScalar Scalar(ShaderDataType type)
        {
            if (IsMatrix(type))
                return static_cast<ShaderScalar>(MatrixIndex(type) / 9);

            if (type >= ShaderDataType::UInt)
                return ShaderScalar::UInt;

            if (type >= ShaderDataType::Int)
                return ShaderScalar::Int;

            return ShaderScalar::Float;
        }

        // 2 to 4 for a matrix, and 0 for the types that aren't
        static constexpr uint32_t Rows(ShaderDataType type)
        {
            return IsMatrix(type) ? static_cast<uint32_t>(MatrixIndex(type) % 9 / 3) + 2 : 0;
        }

        static constexpr uint32_t Columns(ShaderDataType type)
        {
            return IsMatrix(type) ? static_cast<uint32_t>(MatrixIndex(type) % 3) + 2 : 0;
        }

        static constexpr uint32_t ComponentCount(ShaderDataType type)
        {
            if (IsMatrix(type))
                return Rows(type) * Columns(type);

            switch(type)
            {
                case ShaderDataType::Float:  return 1;
                case ShaderDataType::Float2: return 2;
                case ShaderDataType::Float3: return 3;
                case ShaderDataType::Float4: return 4;

                case ShaderDataType::UByte4Norm: return 4;

                case ShaderDataType::Int:  return 1;
                case ShaderDataType::Int2: return 2;
                case ShaderDataType::Int3: return 3;
                case ShaderDataType::Int4: return 4;

                case ShaderDataType::UInt:  return 1;
                case ShaderDataType::UInt2: return 2;
                case ShaderDataType::UInt3: return 3;
                case ShaderDataType::UInt4: return 4;

                default: return 0;
            }
        }

        // The bytes of a value with no padding between its components
        static constexpr uint32_t Size(ShaderDataType type)
        {
            return type == ShaderDataType::UByte4Norm ? 4 : ComponentCount(type) * 4;
        }

        // As HLSL spells it: float3, uint, int2x3
        inline std::string Name(ShaderDataType type)
        {
            if (type == ShaderDataType::UByte4Norm)
                return "ubyte4norm";

            std::string name = Scalar(type) == ShaderScalar::Float ? "float" : Scalar(type) == ShaderScalar::Int ? "int" : "uint";

            if (IsMatrix(type))
                return name + std::to_string(Rows(type)) + "x" + std::to_string(Columns(type));

            const uint32_t count = ComponentCount(type);
            return count > 1 ? name + std::to_string(count) : name;
        }

        // A matrix can't be read from a vertex buffer
        static constexpr bool IsVertexAttribute(ShaderDataType type)
        {
            return !IsMatrix(type);
        }

        namespace detail
        {
            template <typename T>
            struct MatrixTraits
            {
                static constexpr bool IsMatrix = false;
            };

            // glm names the columns first, so a glm::mat<C, R> is HLSL's floatRxC
            template <glm::length_t C, glm::length_t R, typename S, glm::qualifier Q>
            struct MatrixTraits<glm::mat<C, R, S, Q>>
            {
                static constexpr bool IsMatrix = true;
                static constexpr glm::length_t Columns = C;
                static constexpr glm::length_t Rows = R;
                using Scalar = S;
            };

            template <typename S>
            constexpr std::optional<ShaderScalar> ScalarOf()
            {
                if constexpr (std::is_same_v<S, float>) return ShaderScalar::Float;
                else if constexpr (std::is_same_v<S, int32_t>) return ShaderScalar::Int;
                else if constexpr (std::is_same_v<S, uint32_t>) return ShaderScalar::UInt;
                else return std::nullopt;
            }

            template <typename S>
            constexpr ShaderDataType VectorType(ShaderScalar scalar, uint32_t components)
            {
                const int first = scalar == ShaderScalar::Float ? static_cast<int>(ShaderDataType::Float)
                                : scalar == ShaderScalar::Int ? static_cast<int>(ShaderDataType::Int) : static_cast<int>(ShaderDataType::UInt);
                return static_cast<ShaderDataType>(first + static_cast<int>(components) - 1);
            }
        }

        // The type of the C++ value that is written into a block as it is. None for what a block member can't be.
        template <typename T>
        constexpr std::optional<ShaderDataType> TypeOf()
        {
            using Matrix = detail::MatrixTraits<T>;

            if constexpr (Matrix::IsMatrix)
            {
                constexpr auto scalar = detail::ScalarOf<typename Matrix::Scalar>();

                if constexpr (scalar && Matrix::Rows >= 2 && Matrix::Rows <= 4 && Matrix::Columns >= 2 && Matrix::Columns <= 4)
                    return MatrixType(*scalar, Matrix::Rows, Matrix::Columns);
                else
                    return std::nullopt;
            }
            else if constexpr (detail::ScalarOf<T>())
            {
                return detail::VectorType<T>(*detail::ScalarOf<T>(), 1);
            }
            else if constexpr (std::is_same_v<T, glm::vec2> || std::is_same_v<T, glm::vec3> || std::is_same_v<T, glm::vec4>)
            {
                return detail::VectorType<T>(ShaderScalar::Float, T::length());
            }
            else if constexpr (std::is_same_v<T, glm::ivec2> || std::is_same_v<T, glm::ivec3> || std::is_same_v<T, glm::ivec4>)
            {
                return detail::VectorType<T>(ShaderScalar::Int, T::length());
            }
            else if constexpr (std::is_same_v<T, glm::uvec2> || std::is_same_v<T, glm::uvec3> || std::is_same_v<T, glm::uvec4>)
            {
                return detail::VectorType<T>(ShaderScalar::UInt, T::length());
            }
            else
            {
                return std::nullopt;
            }
        }
    }

    // What a value can be to be written into a material block
    template <typename T>
    concept ShaderValue = shader_data::TypeOf<T>().has_value();


    struct BufferElement
    {
        ShaderDataType Type;
        uint32_t Offset = 0;
        uint32_t Size = 0;

        BufferElement(ShaderDataType type) : Type(type), Size(shader_data::Size(type))
        {
            assert(shader_data::IsVertexAttribute(type));
        }

        [[nodiscard]] uint32_t ComponentCount() const { return shader_data::ComponentCount(Type); }

        bool operator==(const BufferElement&) const = default;
    };

    class BufferLayout
    {
    public:
        BufferLayout() = default;

        BufferLayout(std::initializer_list<BufferElement> elements)
            : m_elements(elements)
        {
            CalculateOffsets();
        }

        [[nodiscard]] std::vector<BufferElement>::const_iterator begin() const { return m_elements.begin(); }
        [[nodiscard]] std::vector<BufferElement>::const_iterator end() const { return m_elements.end(); }
        [[nodiscard]] uint32_t GetStride() const { return m_stride; }

        bool operator==(const BufferLayout&) const = default;
    private:
        void CalculateOffsets()
        {
            uint32_t offset = 0;
            m_stride = 0;

            for(auto& element : m_elements)
            {
                element.Offset = offset;

                offset += element.Size;
                m_stride += element.Size;
            }
        }
    private:
        std::vector<BufferElement> m_elements;
        uint32_t m_stride = 0;
    };
}
