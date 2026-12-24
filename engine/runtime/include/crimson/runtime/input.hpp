#pragma once
#include "crimson/core/input.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    // The keyboard and mouse a game reads, as a service of its engine scope. Here, as core doesn't know types.
    inline void Describe(TypeBuilder<Input>& input) { input.Named("Input"); }
}
