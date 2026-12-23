#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <format>
#include <random>
#include <sstream>
#include <string>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "crimson/editor/rotation_angles.hpp"

using namespace crimson::editor;

// The angles as a field of the Inspector shows them
static std::string Shown(const glm::vec3& degrees)
{
    return std::format("{:.3f} {:.3f} {:.3f}", degrees.x, degrees.y, degrees.z);
}

static std::string Shown(const glm::quat& rotation)
{
    return Shown(rotation_angles::ToDegrees(rotation));
}

// The rotation after its matrix went through a parent's and was taken apart, as after a drag of the gizmo or a new parent
static glm::quat ThroughMatrix(const glm::quat& rotation)
{
    const glm::mat4 parent = glm::translate(glm::mat4(1.0f), glm::vec3(3.0f, 4.0f, 5.0f))
        * glm::mat4_cast(rotation_angles::FromDegrees(glm::vec3(20.0f, 33.0f, 40.0f))) * glm::scale(glm::mat4(1.0f), glm::vec3(2.0f));

    glm::mat3 local(glm::inverse(parent) * (parent * glm::mat4_cast(rotation) * glm::scale(glm::mat4(1.0f), glm::vec3(1.5f, 2.0f, 3.0f))));
    for (int axis = 0; axis < 3; ++axis)
        local[axis] = glm::normalize(local[axis]);

    return glm::normalize(glm::quat_cast(local));
}

// Whether each angle has at most that many steps in a degree, but for how a float holds it
static bool IsOnSteps(const glm::vec3& degrees, float stepsPerDegree)
{
    for (int axis = 0; axis < 3; ++axis)
    {
        const float steps = degrees[axis] * stepsPerDegree;
        if (std::abs(steps - std::round(steps)) > 0.001f)
            return false;
    }

    return true;
}

TEST_CASE("Clean angles are shown as clean angles, on every axis and also near 90 degrees around Y", "[rotation angles]")
{
    int notClean = 0;
    int wrong = 0;
    std::string first;

    for (const float y : { 0.0f, 15.0f, 30.0f, 45.0f, 60.0f, 89.0f, 89.5f, 90.0f, 90.5f, 120.0f, 180.0f, -45.0f, -89.5f, -90.0f, -91.0f, -135.0f })
    {
        for (float x = -180.0f; x <= 360.0f; x += 7.5f)
        {
            for (float z = -180.0f; z <= 180.0f; z += 7.5f)
            {
                const glm::quat rotation = rotation_angles::FromDegrees({ x, y, z });

                // The negative is the same rotation, and the last is how files of version 1 are read
                for (const glm::quat& same : { rotation, -rotation, glm::quat(glm::radians(glm::vec3(x, y, z))) })
                {
                    const glm::vec3 degrees = rotation_angles::ToDegrees(same);
                    const bool clean = IsOnSteps(degrees, 2.0f) && !Shown(degrees).contains("-0.000");

                    if (!clean && first.empty())
                        first = Shown(glm::vec3(x, y, z)) + " as " + Shown(degrees);

                    notClean += !clean;
                    wrong += !rotation_angles::Same(rotation_angles::FromDegrees(degrees), same);
                }
            }
        }
    }

    INFO(first);
    CHECK(notClean == 0);
    CHECK(wrong == 0);
}

TEST_CASE("Angles that are the smallest of their rotation are shown as they were typed", "[rotation angles]")
{
    int different = 0;

    // Closer to 90 than this, floats can't tell X and Z apart to half a degree
    for (const float y : { 0.0f, 0.001f, 12.345f, 33.3f, 75.0f, 89.9f, 89.99f, -30.0f, -89.9f, -89.99f })
    {
        for (float x = -82.5f; x <= 82.5f; x += 7.5f)
        {
            for (float z = -82.5f; z <= 82.5f; z += 7.5f)
                different += Shown(rotation_angles::FromDegrees({ x, y, z })) != Shown(glm::vec3(x, y, z));
        }
    }

    CHECK(different == 0);
    CHECK(Shown(rotation_angles::FromDegrees({ 12.34f, 89.0f, 56.78f })) == "12.340 89.000 56.780");
}

TEST_CASE("Of a rotation's angles, the small ones are shown", "[rotation angles]")
{
    const auto shown = [](float x, float y, float z) { return Shown(rotation_angles::FromDegrees({ x, y, z })); };

    CHECK(shown(0.0f, 120.0f, 0.0f) == "0.000 120.000 0.000");
    CHECK(shown(180.0f, 60.0f, 180.0f) == "0.000 120.000 0.000");
    CHECK(shown(0.0f, 180.0f, 0.0f) == "0.000 180.000 0.000");
    CHECK(shown(-180.0f, 0.0f, 0.0f) == "180.000 0.000 0.000");
    CHECK(shown(270.0f, 0.0f, 360.0f) == "-90.000 0.000 0.000");

    // X and Z turn around the same axis here, so X alone says it
    CHECK(shown(30.0f, 90.0f, 0.0f) == "30.000 90.000 0.000");
    CHECK(shown(30.0f, 90.0f, 10.0f) == "20.000 90.000 0.000");
    CHECK(shown(30.0f, -90.0f, 10.0f) == "40.000 -90.000 0.000");
}

TEST_CASE("A clean angle stays clean beside one that isn't", "[rotation angles]")
{
    CHECK(Shown(rotation_angles::FromDegrees({ 90.0f, 33.33371f, 45.0f })) == "90.000 33.334 45.000");
    CHECK(Shown(rotation_angles::FromDegrees({ 90.0f, 89.93337f, 45.0f })) == "90.000 89.933 45.000");
    CHECK(Shown(rotation_angles::FromDegrees({ 33.33371f, 89.9f, 45.0f })) == "33.334 89.900 45.000");
}

TEST_CASE("Any rotation is shown as its own angles, and never with a minus on a zero", "[rotation angles]")
{
    std::mt19937 random(1);
    std::uniform_real_distribution<float> any(-180.0f, 180.0f);
    std::uniform_real_distribution<float> exponent(-6.0f, -2.0f);

    int wrong = 0;
    int negativeZeros = 0;

    for (int count = 0; count < 20000; ++count)
    {
        glm::vec3 degrees(any(random), any(random), any(random));

        // An angle next to 0 on each axis, and then Y next to 90
        const float small = std::pow(10.0f, exponent(random));
        if (count % 4 < 3)
            degrees[count % 4] = count % 8 < 4 ? small : -small;
        else
            degrees.y = 90.0f - small;

        const glm::quat rotation = rotation_angles::FromDegrees(degrees);
        const glm::vec3 shown = rotation_angles::ToDegrees(rotation);

        wrong += !rotation_angles::Same(rotation_angles::FromDegrees(shown), rotation);
        negativeZeros += Shown(shown).contains("-0.000");
    }

    CHECK(wrong == 0);
    CHECK(negativeZeros == 0);
}

TEST_CASE("Clean angles stay clean through many matrices", "[rotation angles]")
{
    int notClean = 0;
    int wrong = 0;
    std::string first;

    for (const float y : { 0.0f, 15.0f, 30.0f, 45.0f, 60.0f, 89.0f, 89.5f, 90.0f, 90.5f, 120.0f, 180.0f, -45.0f, -89.5f, -90.0f, -91.0f, -135.0f })
    {
        for (float x = -180.0f; x <= 180.0f; x += 7.5f)
        {
            for (float z = -180.0f; z <= 180.0f; z += 7.5f)
            {
                // As a file of version 1 gives it, and then after new parents
                glm::quat rotation(glm::radians(glm::vec3(x, y, z)));

                for (int trip = 1; trip <= 10; ++trip)
                {
                    rotation = ThroughMatrix(rotation);
                    wrong += !rotation_angles::Same(rotation_angles::FromDegrees(rotation_angles::ToDegrees(rotation)), rotation);

                    const std::string shown = Shown(rotation);
                    float degrees[3] = {};
                    std::istringstream(shown) >> degrees[0] >> degrees[1] >> degrees[2];

                    if (IsOnSteps({ degrees[0], degrees[1], degrees[2] }, 2.0f) && !shown.contains("-0.000"))
                        continue;

                    ++notClean;
                    if (first.empty())
                        first = std::format("{} as {} after {}", Shown(glm::vec3(x, y, z)), shown, trip);
                }
            }
        }
    }

    INFO(first);
    CHECK(notClean == 0);
    CHECK(wrong == 0);
}

TEST_CASE("Turning in steps stays on them", "[rotation angles]")
{
    for (int axis = 0; axis < 3; ++axis)
    {
        glm::vec3 around(0.0f);
        around[axis] = 1.0f;

        glm::quat rotation = glm::identity<glm::quat>();

        for (int step = 0; step < 48; ++step)
        {
            rotation = ThroughMatrix(glm::angleAxis(glm::radians(15.0f), around) * rotation);

            INFO("step " << step << " around axis " << axis << ": " << Shown(rotation));
            CHECK(IsOnSteps(rotation_angles::ToDegrees(rotation), 1.0f / 15.0f));
        }
    }
}

TEST_CASE("Two rotations are the same up to what the angles show", "[rotation angles]")
{
    const glm::quat rotation = rotation_angles::FromDegrees({ 10.0f, 20.0f, 30.0f });

    CHECK(rotation_angles::Same(rotation, -rotation));
    CHECK(rotation_angles::Same(rotation, ThroughMatrix(rotation)));
    CHECK(rotation_angles::Same(rotation, rotation_angles::FromDegrees({ 370.0f, 20.0f, 30.0f })));
    CHECK_FALSE(rotation_angles::Same(rotation, rotation_angles::FromDegrees({ 10.002f, 20.0f, 30.0f })));
}
