#pragma once
#include <glm/glm.hpp>

namespace crimson
{
    // A color in linear RGB, which a field shows as one rather than as a vector
    struct Color
    {
        glm::vec3 Rgb{1.0f};

        bool operator==(const Color&) const = default;
    };
}
