#include "crimson/editor/rotation_angles.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace crimson::editor
{
    // Fields show three decimals
    constexpr double kShownDegrees = 0.001;

    // What storing a rotation as floats can turn it by, and what taking it out of matrices many times can, as each new parent
    // does. Near 90 degrees around Y the second is enough to take angles for rounder ones than they are, as a wrong X and Z
    // together turn it by very little.
    constexpr double kFloatRounding = 0.00005;
    constexpr double kMatrixRounding = 0.0003;

    // Of the steps that angles are rounded to, from the roundest
    constexpr std::array kStepsPerDegree = { 1.0, 10.0, 100.0, 1000.0 };

    // In doubles, as the rounding of floats is what is looked for
    static glm::dquat Precise(const glm::quat& rotation)
    {
        return glm::normalize(glm::dquat(rotation));
    }

    static glm::dquat RotationOf(const glm::dvec3& degrees)
    {
        return glm::dquat(glm::radians(degrees));
    }

    // From the vector part, as the cosine of a small angle can't be told from 1. A rotation and its negative are the same.
    static double DegreesBetween(const glm::dquat& a, const glm::dquat& b)
    {
        const glm::dquat turn = glm::inverse(a) * b;
        return glm::degrees(2.0 * std::asin(std::min(1.0, glm::length(glm::dvec3(turn.x, turn.y, turn.z)))));
    }

    static double RoundTo(double degrees, double stepsPerDegree)
    {
        return std::round(degrees * stepsPerDegree) / stepsPerDegree;
    }

    // The roundest angle that is no further from this one than the rounding, or the angle itself
    static double Clean(double degrees, double rounding)
    {
        for (const double steps : kStepsPerDegree)
        {
            if (const double round = RoundTo(degrees, steps); std::abs(round - degrees) <= rounding)
                return round;
        }

        return degrees;
    }

    // More than -180, and up to 180
    static double WithinHalfTurn(double degrees)
    {
        const double within = std::remainder(degrees, 360.0);
        return within == -180.0 ? 180.0 : within;
    }

    // With Y between -90 and 90
    static glm::dvec3 AnglesOf(const glm::dquat& q)
    {
        // Halves of X - Z and X + Z, each of which has a length that says how well it is known. One of them is lost at 90
        // degrees around Y, where X and Z turn around the same axis, but never both.
        const glm::dvec2 difference(q.w + q.y, q.x - q.z);
        const glm::dvec2 sum(q.w - q.y, q.x + q.z);

        const double halfDifference = std::atan2(difference.y, difference.x);
        const double halfSum = std::atan2(sum.y, sum.x);
        const double y = 2.0 * std::atan2(glm::length(difference), glm::length(sum));

        return glm::degrees(glm::dvec3(halfSum + halfDifference, y, halfSum - halfDifference)) - glm::dvec3(0.0, 90.0, 0.0);
    }

    // The same rotation but for the rounding, with a round X or Z. Nothing if neither is round.
    static std::optional<glm::dvec3> CleanWithin(const glm::dquat& rotation, const glm::dvec3& angles, double rounding)
    {
        const double y = Clean(angles.y, rounding);

        // Near 90 degrees around Y, X and Z are only known together: turning both changes almost nothing. So when one is
        // rounded, the other goes along.
        const double together = y < 0.0 ? -1.0 : 1.0;

        const auto turned = [&](double x) -> std::optional<glm::dvec3>
        {
            const glm::dvec3 clean(Clean(angles.x + x, rounding), y, Clean(angles.z + together * x, rounding));
            return DegreesBetween(RotationOf(clean), rotation) <= rounding ? std::optional(clean) : std::nullopt;
        };

        if (const auto withoutZ = turned(-together * angles.z))
            return withoutZ;

        for (const double steps : kStepsPerDegree)
        {
            if (const auto roundX = turned(RoundTo(angles.x, steps) - angles.x))
                return roundX;

            if (const auto roundZ = turned(together * (RoundTo(angles.z, steps) - angles.z)))
                return roundZ;
        }

        return std::nullopt;
    }

    // To a tenth of a degree, as most angles that are typed or snapped to are
    static bool HasRoundXZ(const glm::dvec3& degrees)
    {
        constexpr double kSteps = 10.0;
        return RoundTo(degrees.x, kSteps) == degrees.x && RoundTo(degrees.z, kSteps) == degrees.z;
    }

    // The same rotation in the roundest angles
    static glm::dvec3 CleanAngles(const glm::dquat& rotation)
    {
        const glm::dvec3 angles = AnglesOf(rotation);

        const auto stored = CleanWithin(rotation, angles, kFloatRounding);
        if (stored && HasRoundXZ(*stored))
            return *stored;

        // More rounding is only allowed for when it makes both X and Z round. Near 90 degrees around Y, that also
        // happens to angles with more decimals, as both turn by almost the same: a third decimal can be lost from about 75 degrees
        // on, and a second from about 88.5, where (12.31, 89, 56.71) shows as (12.3, 89, 56.7).
        const auto fromMatrix = CleanWithin(rotation, angles, kMatrixRounding);
        if (fromMatrix && HasRoundXZ(*fromMatrix))
            return *fromMatrix;

        return stored ? *stored : fromMatrix.value_or(angles);
    }

    namespace rotation_angles
    {
        glm::vec3 ToDegrees(const glm::quat& rotation)
        {
            const glm::dvec3 clean = CleanAngles(Precise(rotation));
            const glm::dvec3 angles(WithinHalfTurn(clean.x), clean.y, WithinHalfTurn(clean.z));

            // The other angles of the same rotation, which are smaller when it is mostly around Y: 120 and not 180, 60, 180
            const glm::dvec3 other(WithinHalfTurn(angles.x + 180.0), (angles.y < 0.0 ? -180.0 : 180.0) - angles.y, WithinHalfTurn(angles.z + 180.0));

            const auto size = [](const glm::dvec3& degrees) { return std::abs(degrees.x) + std::abs(degrees.y) + std::abs(degrees.z); };
            return CleanZeros(size(other) < size(angles) - kShownDegrees ? other : angles);
        }

        glm::vec3 CleanZeros(glm::vec3 degrees)
        {
            for (int axis = 0; axis < 3; ++axis)
            {
                if (std::abs(degrees[axis]) < kShownDegrees * 0.5)
                    degrees[axis] = 0.0f;
            }

            return degrees;
        }

        glm::quat FromDegrees(const glm::vec3& degrees)
        {
            return glm::quat(RotationOf(glm::dvec3(degrees)));
        }

        bool Same(const glm::quat& a, const glm::quat& b)
        {
            return DegreesBetween(Precise(a), Precise(b)) < kShownDegrees;
        }
    }
}
