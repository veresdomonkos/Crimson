#pragma once
#include <memory>
#include <optional>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/runtime/changes.hpp"
#include "crimson/runtime/scene_part.hpp"
#include "crimson/runtime/scope.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/project/physics_settings.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    class PhysicsWorld;

    // Which colliders a query finds
    struct QueryFilter
    {
        std::vector<CollisionLayerID> Layers; // the ones in any of these, or in any layer if empty
        std::vector<ConstEntity> Ignore;      // bodies, with all their colliders
        bool Triggers = false;                // whether triggers are found too
    };

    // What a ray or a cast hit first
    struct PhysicsHit
    {
        ConstEntity Body;     // the entity of the rigid body, or the collider's own without one
        ConstEntity Collider;
        glm::vec3 Point;      // in the world, on the collider
        glm::vec3 Normal;     // out of the collider. Back along the way for a ray that starts inside.
        float Distance;       // how far it went
        PhysicsMaterialID Material;
    };

    struct PhysicsOverlap
    {
        ConstEntity Body;
        ConstEntity Collider;
    };

    // Moves the entities with a RigidBodyComponent, and asks and pushes them.
    //
    // One side has the position and rotation of an entity at a time. Without a rigid body it is the game. A dynamic one is physics',
    // from its first step on, and its parent doesn't move it. A kinematic one is the game's in the fixed stages, through its Transform
    // or its parent, and pushes what is in the way of that movement. In the others physics draws it. What is written at another time is
    // put back, with an error. Everyone reads: in a fixed stage where the body is, and in the others where it is drawn, between the
    // last two steps.
    //
    // What the components say and what is asked for here counts in the next step, in any order, and a getter has it counted in. Only a
    // set velocity replaces the impulses asked for before it, SetVelocity their push and SetAngularVelocity their turn. A body that
    // becomes kinematic stops. One that is let go goes on from where it was at the last step, with its speed.
    //
    // Nothing happens for an entity that is gone or switched off. Pushing one that isn't a dynamic body when the step begins logs an
    // error.
    class Physics
    {
    public:
        Physics(const PhysicsSettings& settings, const AssetManager& assets);
        ~Physics();

        Physics(const Physics&) = delete;
        Physics& operator=(const Physics&) = delete;

        // In newtons, for the next step only, so a steady one is added in Fixed. At the center of mass, if no point in the world
        // is given.
        void AddForce(ConstEntity body, const glm::vec3& force);
        void AddForceAt(ConstEntity body, const glm::vec3& force, const glm::vec3& point);
        void AddTorque(ConstEntity body, const glm::vec3& torque);

        // One push, in newton seconds, from any stage
        void AddImpulse(ConstEntity body, const glm::vec3& impulse);
        void AddImpulseAt(ConstEntity body, const glm::vec3& impulse, const glm::vec3& point);
        void AddAngularImpulse(ConstEntity body, const glm::vec3& impulse);

        // Of the center of mass, which isn't the entity's origin if the colliders aren't around that. Zero for what isn't a body.
        [[nodiscard]] glm::vec3 GetVelocity(ConstEntity body) const;
        [[nodiscard]] glm::vec3 GetVelocityAt(ConstEntity body, const glm::vec3& point) const;
        [[nodiscard]] glm::vec3 GetAngularVelocity(ConstEntity body) const; // in radians per second

        void SetVelocity(ConstEntity body, const glm::vec3& velocity);
        void SetAngularVelocity(ConstEntity body, const glm::vec3& velocity);

        // Puts the entity's origin there in the world at once, without going through what is between. It keeps its velocity, and its
        // rotation if none is given. What is under it goes along in the same way, but for a dynamic body, which stays where it is with
        // all that is under that. For any entity, in any stage.
        void Teleport(Entity entity, const glm::vec3& position, const std::optional<glm::quat>& rotation = {});

        // At once, while its position goes on. This is how a body is turned smoothly in Update. Kinematic bodies, so also those under it,
        // turn there in the next step and push. Teleport with a rotation doesn't.
        void SetRotation(Entity entity, const glm::quat& rotation);

        // The closest collider along the way, from its origin and as long as the distance. The direction needn't be of length 1.
        // Queries find the colliders where the last step left them, so nothing before the first one, and not what was added since.
        // What is gone or switched off isn't found. A ray that starts in a collider hits it at once.
        [[nodiscard]] std::optional<PhysicsHit> Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance,
                                                        const QueryFilter& filter = {}) const;

        // The same for a shape that is moved along the way
        [[nodiscard]] std::optional<PhysicsHit> SphereCast(const glm::vec3& origin, float radius, const glm::vec3& direction, float distance,
                                                           const QueryFilter& filter = {}) const;
        [[nodiscard]] std::optional<PhysicsHit> BoxCast(const glm::vec3& origin, const glm::vec3& halfExtents, const glm::quat& rotation,
                                                        const glm::vec3& direction, float distance, const QueryFilter& filter = {}) const;

        // Every collider that the shape overlaps, each once
        [[nodiscard]] std::vector<PhysicsOverlap> OverlapSphere(const glm::vec3& center, float radius, const QueryFilter& filter = {}) const;
        [[nodiscard]] std::vector<PhysicsOverlap> OverlapBox(const glm::vec3& center, const glm::vec3& halfExtents, const glm::quat& rotation,
                                                             const QueryFilter& filter = {}) const;

        // For the systems of AddPhysics
        void Step(ScenePart& scene, const Changes<ColliderComponent>& colliders, const Changes<RigidBodyComponent>& bodies,
                  const Changes<WorldTransformComponent>& moved, float seconds);
        void WritePoses(ScenePart& scene, const Changes<WorldTransformComponent>& moved, float fraction);
    private:
        std::unique_ptr<PhysicsWorld> m_world;
    };

    inline void Describe(TypeBuilder<Physics>& physics) { physics.Named("Physics"); }

    // Gives the engine's scope the Physics and the systems that keep it and the scene in step. After the input's, as they are the
    // first of their stages. The assets have to outlive the scope.
    void AddPhysics(Scope& engine, const PhysicsSettings& settings, const AssetManager& assets);
}
