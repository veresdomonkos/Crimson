#include "body_pose.hpp"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

namespace crimson
{
    constexpr float kFlat = 0.000001f;

    SplitMatrix Split(const glm::mat4& matrix)
    {
        TransformComponent parts;
        parts.SetFromMatrix(matrix);

        return { .Where = { parts.Position, parts.Rotation }, .Scale = parts.Scale,
                 .Rest = glm::mat3_cast(glm::conjugate(parts.Rotation)) * glm::mat3(matrix) };
    }

    bool IsFlat(const glm::mat3& matrix)
    {
        const glm::vec3 lengths(glm::length(matrix[0]), glm::length(matrix[1]), glm::length(matrix[2]));
        if (std::min({ lengths.x, lengths.y, lengths.z }) < kFlat)
            return true;

        // Turned under something flat no column is 0, and rounding keeps the determinant from being it
        return std::abs(glm::determinant(matrix)) < kFlat * lengths.x * lengths.y * lengths.z;
    }

    glm::mat4 Placed::Matrix() const
    {
        glm::mat4 matrix(glm::mat3_cast(Where.Rotation) * Rest);
        matrix[3] = glm::vec4(Where.Position, 1.0f);
        return matrix;
    }

    glm::mat4 MovementBetween(const Placed& from, const Placed& to)
    {
        // Turning under an uneven scale changes the shear too
        const glm::mat3 reshaped = IsFlat(from.Rest) ? glm::mat3(1.0f) : to.Rest * glm::inverse(from.Rest);
        return Placed{ to.Where, reshaped }.Matrix() * glm::inverse(Placed{ from.Where }.Matrix());
    }

    Placed Moved(const Placed& placed, const glm::mat4& movement)
    {
        if (IsFlat(placed.Rest))
            return { Split(movement * Placed{ placed.Where }.Matrix()).Where, placed.Rest };

        const SplitMatrix moved = Split(movement * placed.Matrix());
        return { moved.Where, moved.Rest };
    }

    bool IsSameRest(const glm::mat3& a, const glm::mat3& b)
    {
        constexpr float kRounding = 0.0001f;
        float largest = 0.0f;
        float difference = 0.0f;

        for (int column = 0; column < 3; ++column)
        {
            for (int row = 0; row < 3; ++row)
            {
                largest = std::max(largest, std::abs(a[column][row]));
                difference = std::max(difference, std::abs(a[column][row] - b[column][row]));
            }
        }

        return difference <= kRounding * largest;
    }

    Pose Blend(const Pose& from, const Pose& to, float fraction)
    {
        Pose blended = to;
        if (fraction < 1.0f && from.Position != to.Position)
            blended.Position = glm::mix(from.Position, to.Position, fraction);
        if (fraction < 1.0f && from.Rotation != to.Rotation)
            blended.Rotation = glm::normalize(glm::slerp(from.Rotation, to.Rotation, fraction));

        return blended;
    }

    Pose LocalOf(const Pose& world, const glm::mat3& rest, const glm::mat4& parentWorld, const TransformComponent& local)
    {
        const glm::vec3 scale = glm::abs(local.Scale);

        if (IsFlat(glm::mat3(parentWorld)))
            return { local.Position, local.Rotation };

        const glm::mat4 matrix = glm::inverse(parentWorld) * Placed{ world, rest }.Matrix();

        if (std::min({ scale.x, scale.y, scale.z }) < kFlat || IsFlat(rest))
            return { glm::vec3(matrix[3]), glm::normalize(glm::conjugate(Split(parentWorld).Where.Rotation) * world.Rotation) };

        const glm::mat3 rotation(glm::normalize(glm::vec3(matrix[0]) / local.Scale.x), glm::normalize(glm::vec3(matrix[1]) / local.Scale.y),
                                 glm::normalize(glm::vec3(matrix[2]) / local.Scale.z));
        return { glm::vec3(matrix[3]), glm::normalize(glm::quat_cast(rotation)) };
    }
}
