#pragma once
#include <concepts>
#include <optional>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/assets/physics_material.hpp"
#include "crimson/runtime/behaviour.hpp"
#include "crimson/runtime/event.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/project/physics_settings.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    class Game;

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

    // One of the two that touch
    struct TouchSide
    {
        ConstEntity Body;     // the entity of the rigid body, or the collider's own without one
        ConstEntity Collider; // or the trigger
        PhysicsMaterialID Material; // of the collider
    };

    // That two began or ended to touch, as the entity that is told sees it. All but the sides is zero for the end.
    struct Collision
    {
        TouchSide Self, Other;
        glm::vec3 Point{ 0.0f };  // in the world
        glm::vec3 Normal{ 0.0f }; // out of the other, so it points up for what lands on a floor
        float Speed = 0.0f;       // that they closed in with
        float Impulse = 0.0f;     // in newton seconds, estimated for the two on their own, so weak in a pile. Only between bodies.
    };

    // That a body began or ended to be in a trigger, as the entity that is told sees it. Only rigid bodies enter, dynamic and
    // kinematic ones, and never their own.
    struct Trigger
    {
        TouchSide Self, Other;
        bool IsArea = true; // whether the trigger is on this side, or else this went into the other's
    };

    // What an entity is told of what it touches. Every enter gets its exit, also when an entity is destroyed or switched off. A
    // destroyed one tests as false by then, and still compares equal.
    //
    // A rigid body is told once for each other body, however many colliders and triggers they have. So is a collider or a trigger
    // without one, which is a body of its own. One that is a part of a rigid body on an entity above it is told once for each
    // collider or trigger that itself touches.
    struct EntityTouches
    {
        Event<Collision> CollisionEnter;
        Event<Collision> CollisionExit;
        Event<Trigger> TriggerEnter;
        Event<Trigger> TriggerExit;
    };

    // Moves the entities with a RigidBodyComponent, and asks and pushes them.
    //
    // One side has the position and rotation of an entity at a time. Without a rigid body it is the game. A dynamic one is physics',
    // from its first step on, and its parent doesn't move it. A kinematic one is the game's in BeforePhysics, through its
    // Transform or its parent, and pushes what is in the way of that movement. At other times physics draws it. What is written then is
    // put back, with an error. Everyone reads: around physics where the body is, and in Update and LateUpdate where it is drawn,
    // between the last two steps.
    //
    // What the components say and what is asked for here counts in the next step, in any order, and a getter has it counted in. Only a
    // set velocity replaces the impulses asked for before it, SetVelocity their push and SetAngularVelocity their turn. A body that
    // becomes kinematic stops. One that is let go goes on from where it was at the last step, with its speed.
    //
    // Nothing happens for an entity that is gone or switched off. Pushing one that isn't a dynamic body when the step begins logs an
    // error.
    //
    // It is an interface, so that a test of a game can have a fake one, which answers what the test says and tells of made-up touches.
    class Physics
    {
    public:
        Physics() = default;
        virtual ~Physics() = default;

        Physics(const Physics&) = delete;
        Physics& operator=(const Physics&) = delete;

        // In newtons, for the next step only, so a steady one is added in BeforePhysics. At the center of mass, if no point in the world
        // is given.
        virtual void AddForce(ConstEntity body, const glm::vec3& force) = 0;
        virtual void AddForceAt(ConstEntity body, const glm::vec3& force, const glm::vec3& point) = 0;
        virtual void AddTorque(ConstEntity body, const glm::vec3& torque) = 0;

        // One push, in newton seconds, at any time
        virtual void AddImpulse(ConstEntity body, const glm::vec3& impulse) = 0;
        virtual void AddImpulseAt(ConstEntity body, const glm::vec3& impulse, const glm::vec3& point) = 0;
        virtual void AddAngularImpulse(ConstEntity body, const glm::vec3& impulse) = 0;

        // Of the center of mass, which isn't the entity's origin if the colliders aren't around that. Zero for what isn't a body.
        [[nodiscard]] virtual glm::vec3 GetVelocity(ConstEntity body) const = 0;
        [[nodiscard]] virtual glm::vec3 GetVelocityAt(ConstEntity body, const glm::vec3& point) const = 0;
        [[nodiscard]] virtual glm::vec3 GetAngularVelocity(ConstEntity body) const = 0; // in radians per second

        virtual void SetVelocity(ConstEntity body, const glm::vec3& velocity) = 0;
        virtual void SetAngularVelocity(ConstEntity body, const glm::vec3& velocity) = 0;

        // Puts the entity's origin there in the world at once, without going through what is between. It keeps its velocity, and its
        // rotation if none is given. What is under it goes along in the same way, but for a dynamic body, which stays where it is with
        // all that is under that. For any entity, at any time.
        virtual void Teleport(Entity entity, const glm::vec3& position, const std::optional<glm::quat>& rotation = {}) = 0;

        // At once, while its position goes on. This is how a body is turned smoothly in Update. Kinematic bodies, so also those under it,
        // turn there in the next step and push. Teleport with a rotation doesn't.
        virtual void SetRotation(Entity entity, const glm::quat& rotation) = 0;

        // The closest collider along the way, from its origin and as long as the distance. The direction needn't be of length 1.
        // Queries find the colliders where the last step left them, so nothing before the first one, and not what was added since.
        // What is gone or switched off isn't found. A ray that starts in a collider hits it at once.
        [[nodiscard]] virtual std::optional<PhysicsHit> Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance,
                                                        const QueryFilter& filter = {}) const = 0;

        // The same for a shape that is moved along the way
        [[nodiscard]] virtual std::optional<PhysicsHit> SphereCast(const glm::vec3& origin, float radius, const glm::vec3& direction, float distance,
                                                           const QueryFilter& filter = {}) const = 0;
        [[nodiscard]] virtual std::optional<PhysicsHit> BoxCast(const glm::vec3& origin, const glm::vec3& halfExtents, const glm::quat& rotation,
                                                        const glm::vec3& direction, float distance, const QueryFilter& filter = {}) const = 0;

        // Every collider that the shape overlaps, each once
        [[nodiscard]] virtual std::vector<PhysicsOverlap> OverlapSphere(const glm::vec3& center, float radius, const QueryFilter& filter = {}) const = 0;
        [[nodiscard]] virtual std::vector<PhysicsOverlap> OverlapBox(const glm::vec3& center, const glm::vec3& halfExtents, const glm::quat& rotation,
                                                             const QueryFilter& filter = {}) const = 0;

        // What the entity touches. Subscribe in OnConnected:
        //
        //   m_physics->OnCollisionEnter(this, &Crate::Hit);
        //   m_physics->OnCollisionEnter(floor).Subscribe(this, &Crate::HitFloor);
        //
        // It is told after the step, once everything is where that left it.
        [[nodiscard]] Event<Collision>& OnCollisionEnter(ConstEntity entity) { return m_touches[entity.GetRaw()].CollisionEnter; }
        [[nodiscard]] Event<Collision>& OnCollisionExit(ConstEntity entity) { return m_touches[entity.GetRaw()].CollisionExit; }
        [[nodiscard]] Event<Trigger>& OnTriggerEnter(ConstEntity entity) { return m_touches[entity.GetRaw()].TriggerEnter; }
        [[nodiscard]] Event<Trigger>& OnTriggerExit(ConstEntity entity) { return m_touches[entity.GetRaw()].TriggerExit; }

        // The same for the entity of the behaviour itself
        template <std::derived_from<Behaviour> S, typename Method>
        Subscription OnCollisionEnter(S* listener, Method method) { return OnCollisionEnter(listener->GetEntity()).Subscribe(listener, method); }

        template <std::derived_from<Behaviour> S, typename Method>
        Subscription OnCollisionExit(S* listener, Method method) { return OnCollisionExit(listener->GetEntity()).Subscribe(listener, method); }

        template <std::derived_from<Behaviour> S, typename Method>
        Subscription OnTriggerEnter(S* listener, Method method) { return OnTriggerEnter(listener->GetEntity()).Subscribe(listener, method); }

        template <std::derived_from<Behaviour> S, typename Method>
        Subscription OnTriggerExit(S* listener, Method method) { return OnTriggerExit(listener->GetEntity()).Subscribe(listener, method); }
    protected:
        // By the entity, of those that someone asked for. For who implements it to send to, and to let go of what is destroyed.
        std::unordered_map<entt::entity, EntityTouches> m_touches;
    };

    inline void Describe(TypeBuilder<Physics>& physics) { physics.Named("Physics"); }

    // Gives a game the Physics, which it steps, before it starts. The assets have to outlive it.
    void AddPhysics(Game& game, const PhysicsSettings& settings, const AssetManager& assets);
}
