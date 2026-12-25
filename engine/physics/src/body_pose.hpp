#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "crimson/scene/components.hpp"

namespace crimson
{
    // What a body has of a transform. Its scale is in its shapes.
    struct Pose
    {
        glm::vec3 Position{ 0.0f };
        glm::quat Rotation = glm::identity<glm::quat>();

        bool operator==(const Pose&) const = default;
    };

    // A matrix taken apart, which is the pose times the rest
    struct SplitMatrix
    {
        Pose Where;
        glm::vec3 Scale;
        glm::mat3 Rest; // the scale, and the shear if there is any
    };

    [[nodiscard]] SplitMatrix Split(const glm::mat4& matrix);

    // Whether it leaves nothing of one direction, as a scale of 0 does, so it has no inverse and says no rotation
    [[nodiscard]] bool IsFlat(const glm::mat3& matrix);

    // Where something is in the world, with its scale and shear
    struct Placed
    {
        Pose Where;
        glm::mat3 Rest{ 1.0f };

        [[nodiscard]] glm::mat4 Matrix() const;
    };

    // What takes everything along that is measured from something that went from one place to the other
    [[nodiscard]] glm::mat4 MovementBetween(const Placed& from, const Placed& to);
    [[nodiscard]] Placed Moved(const Placed& placed, const glm::mat4& movement);

    // Whether two rests are the same but for the rounding of the matrices they came out of
    [[nodiscard]] bool IsSameRest(const glm::mat3& a, const glm::mat3& b);

    // Position and rotation each on its own: exactly the last one at 1, and one that is the same in both comes back without rounding
    [[nodiscard]] Pose Blend(const Pose& from, const Pose& to, float fraction);

    // The local pose that puts an entity with this scale and rest at the pose in the world. The scale is only divided by, so it
    // never drifts. For a parent that is flat, which has no inverse, it is the one it had.
    [[nodiscard]] Pose LocalOf(const Pose& world, const glm::mat3& rest, const glm::mat4& parentWorld, const TransformComponent& local);
}
