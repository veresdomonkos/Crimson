#pragma once
#include <string_view>

namespace crimson
{
    // One value of an enum, in files and in the Inspector
    struct EnumName
    {
        std::string_view Key;   // in files, like "directional"
        std::string_view Label; // in the Inspector, like "Directional"
    };

    // What an enum's values are called, written next to the enum as a specialization with
    // `static constexpr std::array<EnumName, N> Values`, in the order of the enum's values, which count up from 0. There is
    // no definition for other types, so only an enum that says its names can be a field.
    template <typename E>
    struct EnumNames;
}
