#pragma once
#include <array>

#include "crimson/core/enum_names.hpp"

namespace crimson
{
    enum class MaterialRenderMode
    {
        Opaque,
        Transparent, // alpha blended, depth tested but not depth written, drawn after opaque
        Cutout       // drawn as opaque, but where the alpha is under the shader's AlphaCutoff there is nothing, in shadows too
    };

    template <>
    struct EnumNames<MaterialRenderMode>
    {
        static constexpr std::array<EnumName, 3> Values = { { { "opaque", "Opaque" }, { "transparent", "Transparent" }, { "cutout", "Cutout" } } };
    };

    enum class CullMode
    {
        None,
        Back,
        Front
    };

    template <>
    struct EnumNames<CullMode>
    {
        static constexpr std::array<EnumName, 3> Values = { { { "none", "None" }, { "back", "Back" }, { "front", "Front" } } };
    };

    struct MaterialSettings
    {
        MaterialRenderMode RenderMode = MaterialRenderMode::Opaque;
        CullMode Cull = CullMode::Back;

        bool operator==(const MaterialSettings&) const = default;
    };
}
