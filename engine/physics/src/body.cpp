#include "body.hpp"

#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>

#include "crimson/scene/derived_components.hpp"
#include "jolt_convert.hpp"

namespace crimson
{
    bool IsOff(ConstEntity entity)
    {
        return !entity || entity.Has<InactiveInHierarchyComponent>();
    }

    const Body& BodyOf(const JPH::Body& body)
    {
        return *reinterpret_cast<const Body*>(body.GetUserData());
    }

    Body& BodyOf(JPH::Body& body)
    {
        return *reinterpret_cast<Body*>(body.GetUserData());
    }

    glm::vec3 CenterOfMassOf(const Body& body)
    {
        return FromJolt(body.Jolt->GetCenterOfMassPosition() - body.Jolt->GetPosition());
    }

    const Part& PartOf(const JPH::Body& body, const JPH::SubShapeID& subShape)
    {
        const std::vector<Part>& parts = BodyOf(body).Parts;

        // One part is no compound (StaticCompoundShapeSettings::Create)
        if (body.GetShape()->GetSubType() != JPH::EShapeSubType::StaticCompound)
            return parts.front();

        JPH::SubShapeID remainder;
        return parts[static_cast<const JPH::StaticCompoundShape*>(body.GetShape())->GetSubShapeIndexFromID(subShape, remainder)];
    }
}
