#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "crimson/renderer/buffer_layout.hpp"

namespace crimson
{
    struct ShaderPropertyInfo
    {
        std::size_t Offset;
        std::size_t Size; // in the block, which pads a vector or a matrix. The tight size of a value is shader_data::Size(Type).

        // What the shader declares, which a value has to match exactly to be written
        ShaderDataType Type = ShaderDataType::Float;

        // For a matrix: the bytes between its rows, or its columns when RowMajor is false, in the block. Zero for the rest.
        uint32_t MatrixStride = 0;

        // Whether the block stores a matrix's rows one after the other, and not its columns
        bool RowMajor = false;

        // From the shader's annotations. A property without a default starts at zero.
        std::vector<float> Default;
        std::optional<std::pair<float, float>> Range;

        // As the shader declares it, for what shows or reports it. The map it is in is keyed by the PropertyId of it.
        std::string Name;
    };

    template<typename T>
    concept MaterialProperty = std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>;
}
