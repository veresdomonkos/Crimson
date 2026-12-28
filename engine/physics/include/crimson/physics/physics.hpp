#pragma once
#include <array>
#include <memory>
#include <optional>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/runtime/changes.hpp"
#include "crimson/runtime/events.hpp"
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

    // Physics sends what began and ended to touch after each step, as Events. Every Enter gets its Exit, also when an entity is
    // destroyed or switched off. A destroyed one tests as false by then, and still compares equal.
    enum class TouchPhase { Enter, Exit };

    struct TouchSide
    {
        ConstEntity Body;     // the entity of the rigid body, or the collider's own without one
        ConstEntity Collider;
        PhysicsMaterialID Material;
    };

    // What two bodies began or ended to touch, once for the pair however many colliders they have. Point, Normal, Speed and Impulse
    // are zero for an Exit.
    struct Collision
    {
        TouchPhase Phase;
        TouchSide A, B;
        glm::vec3 Point{ 0.0f };  // in the world
        glm::vec3 Normal{ 0.0f }; // from A to B
        float Speed = 0.0f;       // that they closed in with
        float Impulse = 0.0f;     // in newton seconds, estimated for the two on their own, so weak in a pile
    };

    // The same for each pair of their colliders
    struct CollisionContact
    {
        TouchPhase Phase;
        TouchSide A, B;
        glm::vec3 Point{ 0.0f };
        glm::vec3 Normal{ 0.0f };
        float Speed = 0.0f;
    };

    // What a body began or ended to be in, once for the pair however many triggers and colliders they have. Area is the trigger's
    // side: the rigid body its triggers are a part of, or the trigger's own entity, with the trigger as its Collider and no
    // material. Only rigid bodies enter, dynamic and kinematic ones, and never their own.
    struct Trigger
    {
        TouchPhase Phase;
        TouchSide Area, Other;
    };

    // The same for each pair of a trigger and a collider
    struct TriggerContact
    {
        TouchPhase Phase;
        TouchSide Area, Other;
    };

    [[nodiscard]] inline std::array<ConstEntity, 4> EntitiesIn(const Trigger& event)
    {
        return { event.Area.Body, event.Area.Collider, event.Other.Body, event.Other.Collider };
    }

    [[nodiscard]] inline std::array<ConstEntity, 4> EntitiesIn(const TriggerContact& event)
    {
        return { event.Area.Body, event.Area.Collider, event.Other.Body, event.Other.Collider };
    }

    [[nodiscard]] inline std::array<ConstEntity, 4> EntitiesIn(const Collision& event)
    {
        return { event.A.Body, event.A.Collider, event.B.Body, event.B.Collider };
    }

    [[nodiscard]] inline std::array<ConstEntity, 4> EntitiesIn(const CollisionContact& event)
    {
        return { event.A.Body, event.A.Collider, event.B.Body, event.B.Collider };
    }

    // What one step began and ended, in the order to be sent
    struct ContactEvents
    {
        std::vector<Collision> Collisions;
        std::vector<CollisionContact> CollisionContacts;
        std::vector<Trigger> Triggers;
        std::vector<TriggerContact> TriggerContacts;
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
        [[nodiscard]] ContactEvents Step(ScenePart& scene, const Changes<ColliderComponent>& colliders, const Changes<TriggerComponent>& triggers,
                                         const Changes<RigidBodyComponent>& bodies, const Changes<WorldTransformComponent>& moved, float seconds);
        void WritePoses(ScenePart& scene, const Changes<WorldTransformComponent>& moved, float fraction);
    private:
        std::unique_ptr<PhysicsWorld> m_world;
    };

    inline void Describe(TypeBuilder<Physics>& physics) { physics.Named("Physics"); }

    // Gives the engine's scope the Physics, the sources of its events and the systems that keep it and the scene in step. After the input's, as they are the
    // first of their stages. The assets have to outlive the scope.
    void AddPhysics(Scope& engine, const PhysicsSettings& settings, const AssetManager& assets);
}
