#pragma once
#include <Jolt/Jolt.h>

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <entt/entity/entity.hpp>
#include <glm/glm.hpp>

#include "body_pose.hpp"
#include "crimson/physics/physics_components.hpp"
#include "crimson/scene/entity.hpp"

namespace crimson
{
    // A collider of a body, or a trigger of a sensor
    struct Part
    {
        entt::entity Entity = entt::null;
        CollisionShape Form;
        PhysicsMaterialID Material; // none of a trigger

        glm::mat4 Local{ 1.0f }; // from the collider's entity to the body's
        Pose Place;              // of the shape in the body, whose scale is in it

        uint32_t Layer = 0; // its bit
        float Friction = 0.0f;
        float Bounciness = 0.0f;

        // Or why there is none, which is logged once
        std::expected<JPH::RefConst<JPH::Shape>, std::string> Shape;
    };

    // What is kept for an entity that is in the simulation: one with a rigid body, or a collider or trigger without one above it.
    // Colliders are in one body and triggers in another, a sensor, which is kinematic under a rigid body and put where that is. Jolt's
    // body has its address, so it stays where it is. Jolt's threads read the parts, so they only change between two steps.
    struct Body
    {
        entt::entity Entity = entt::null;
        JPH::Body* Jolt = nullptr;

        std::optional<RigidBodyComponent> Settings; // none for what stands still, and a kinematic one for a sensor that doesn't
        bool IsSensor = false;

        // In the order of the compound's sub shapes, and after them the ones without a shape
        std::vector<Part> Parts;

        // What the Transform has besides the pose, so scale and shear, as the shapes were made for it: in the world, the entity's own,
        // and what its parent brought
        glm::mat3 Rest{ 1.0f };
        glm::vec3 Scale{ 1.0f };
        glm::mat3 ParentRest{ 1.0f };

        // Exactly where it was in the world after the last step, whatever its Transform shows
        Pose World;

        // The way it made in the last step, which is drawn. It is measured from its parent for a kinematic body, which so follows
        // it, and from the world (null) for a dynamic one. A new body is the game's, so its parent's, until its first step. One that
        // is teleported or gets another parent is measured from the world until the next step. Only StandInWorld sets null.
        entt::entity Space = entt::null;
        Pose From;
        Pose To;

        // What physics put in the Transform last, or took from it in the step, and the parent it had
        Pose InTransform;
        entt::entity InTransformUnder = entt::null;
        bool WasReported = false; // that something else wrote there

        bool Moving = false; // whether it is in the world's list of those

        [[nodiscard]] bool IsStatic() const { return !Settings; }
        [[nodiscard]] bool IsKinematic() const { return Settings && Settings->Kinematic; }
        [[nodiscard]] bool IsDynamic() const { return Settings && !Settings->Kinematic; }
    };

    // Gone or switched off, which has nothing in the simulation
    [[nodiscard]] bool IsOff(ConstEntity entity);

    [[nodiscard]] const Body& BodyOf(const JPH::Body& body);
    [[nodiscard]] Body& BodyOf(JPH::Body& body);

    // From the entity's origin, in the world's directions
    [[nodiscard]] glm::vec3 CenterOfMassOf(const Body& body);

    // The collider that the sub shape is. It has to be one of the body's, and not the compound itself.
    [[nodiscard]] const Part& PartOf(const JPH::Body& body, const JPH::SubShapeID& subShape);
}
