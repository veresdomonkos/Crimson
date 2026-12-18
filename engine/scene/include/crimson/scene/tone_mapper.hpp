#pragma once
#include <array>

#include "crimson/core/enum_names.hpp"

namespace crimson
{
    // How the linear HDR scene is fitted into what a display can show
    enum class ToneMapper
    {
        Gt7,
        None // only clamps
    };

    template <>
    struct EnumNames<ToneMapper>
    {
        static constexpr std::array<EnumName, 2> Values = { { { "gt7", "GT7" }, { "none", "None" } } };
    };
}
