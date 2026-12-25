#pragma once
#include <Jolt/Jolt.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace crimson
{
    inline JPH::Vec3 ToJolt(const glm::vec3& value) { return JPH::Vec3(value.x, value.y, value.z); }
    inline JPH::Quat ToJolt(const glm::quat& value) { return JPH::Quat(value.x, value.y, value.z, value.w); }

    inline glm::vec3 FromJolt(JPH::Vec3Arg value) { return glm::vec3(value.GetX(), value.GetY(), value.GetZ()); }
    inline glm::quat FromJolt(JPH::QuatArg value) { return glm::quat(value.GetW(), value.GetX(), value.GetY(), value.GetZ()); }
}
