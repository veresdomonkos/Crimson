#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace crimson::editor
{
    // How a rotation is shown and typed: as angles in degrees, which turn around X first, then Y, then Z
    namespace rotation_angles
    {
        // Of the angles that give the rotation, the ones to show: small ones, and the round ones if they give the same rotation
        // but for the rounding of its floats. So 90 is never shown as 89.99, and 0 has no minus sign. Not always the angles it
        // was made from, as a rotation has several, and at 90 degrees around Y any number of them.
        [[nodiscard]] glm::vec3 ToDegrees(const glm::quat& rotation);

        [[nodiscard]] glm::quat FromDegrees(const glm::vec3& degrees);

        // Whether they are closer than what the angles show, so that only rounding tells them apart
        [[nodiscard]] bool Same(const glm::quat& a, const glm::quat& b);
    }

    // Angles as they were typed, which their rotation doesn't say, like 270 or 360, and the rotation they gave
    struct TypedAngles
    {
        glm::quat Rotation;
        glm::vec3 Degrees;
    };
}
