#include "crimson/physics/physics.hpp"

#include "crimson/runtime/system.hpp"
#include "crimson/runtime/time.hpp"
#include "jolt_runtime.hpp"
#include "physics_world.hpp"

namespace crimson
{
    // A system in the engine's scope has the whole scene
    static SceneEntities& EntitiesOf(ScenePart& scene)
    {
        return *scene.Top().GetEntities();
    }

    Physics::Physics(const PhysicsSettings& settings, const AssetManager& assets)
    {
        StartJolt();
        m_world = std::make_unique<PhysicsWorld>(settings, assets);
    }

    Physics::~Physics() = default;

    static glm::vec3 PositionOf(ConstEntity entity)
    {
        return glm::vec3(entity.Get<WorldTransformComponent>().Matrix[3]);
    }

    void Physics::AddForce(ConstEntity body, const glm::vec3& force)
    {
        if (body)
            m_world->Ask(body).Force.Linear += force;
    }

    void Physics::AddForceAt(ConstEntity body, const glm::vec3& force, const glm::vec3& point)
    {
        if (body)
            m_world->Ask(body).Force.AddAt(force, point - PositionOf(body));
    }

    void Physics::AddTorque(ConstEntity body, const glm::vec3& torque)
    {
        if (body)
            m_world->Ask(body).Force.Turn += torque;
    }

    void Physics::AddImpulse(ConstEntity body, const glm::vec3& impulse)
    {
        if (body)
            m_world->Ask(body).Impulse.Linear += impulse;
    }

    void Physics::AddImpulseAt(ConstEntity body, const glm::vec3& impulse, const glm::vec3& point)
    {
        if (body)
            m_world->Ask(body).Impulse.AddAt(impulse, point - PositionOf(body));
    }

    void Physics::AddAngularImpulse(ConstEntity body, const glm::vec3& impulse)
    {
        if (body)
            m_world->Ask(body).Impulse.Turn += impulse;
    }

    glm::vec3 Physics::GetVelocity(ConstEntity body) const
    {
        return m_world->VelocityOf(body);
    }

    glm::vec3 Physics::GetVelocityAt(ConstEntity body, const glm::vec3& point) const
    {
        const Body* found = m_world->FindRigidBody(body);
        if (!found)
            return m_world->VelocityOf(body);

        const glm::vec3 fromCenter = point - PositionOf(body) - CenterOfMassOf(*found);
        return m_world->VelocityOf(body) + glm::cross(m_world->AngularVelocityOf(body), fromCenter);
    }

    glm::vec3 Physics::GetAngularVelocity(ConstEntity body) const
    {
        return m_world->AngularVelocityOf(body);
    }

    void Physics::SetVelocity(ConstEntity body, const glm::vec3& velocity)
    {
        if (!body)
            return;

        Asked& asked = m_world->Ask(body);
        asked.Velocity = velocity;
        asked.Impulse.Linear = {};
    }

    void Physics::SetAngularVelocity(ConstEntity body, const glm::vec3& velocity)
    {
        if (!body)
            return;

        Asked& asked = m_world->Ask(body);
        asked.AngularVelocity = velocity;
        asked.Impulse.Turn = asked.Impulse.AtPoints = {};
    }

    void Physics::Teleport(Entity entity, const glm::vec3& position, const std::optional<glm::quat>& rotation)
    {
        if (entity)
            m_world->Place(entity, position, rotation);
    }

    void Physics::SetRotation(Entity entity, const glm::quat& rotation)
    {
        if (entity)
            m_world->Place(entity, {}, rotation);
    }

    ContactEvents Physics::Step(ScenePart& scene, const Changes<ColliderComponent>& colliders, const Changes<TriggerComponent>& triggers,
                                const Changes<RigidBodyComponent>& bodies, const Changes<WorldTransformComponent>& moved, float seconds)
    {
        return m_world->Step(EntitiesOf(scene), colliders, triggers, bodies, moved, seconds);
    }

    void Physics::WritePoses(ScenePart& scene, const Changes<WorldTransformComponent>& moved, float fraction)
    {
        m_world->WritePoses(EntitiesOf(scene), moved, fraction);
    }

    std::optional<PhysicsHit> Physics::Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance, const QueryFilter& filter) const
    {
        return m_world->Raycast(origin, direction, distance, filter);
    }

    std::optional<PhysicsHit> Physics::SphereCast(const glm::vec3& origin, float radius, const glm::vec3& direction, float distance,
                                                  const QueryFilter& filter) const
    {
        return m_world->SphereCast(origin, radius, direction, distance, filter);
    }

    std::optional<PhysicsHit> Physics::BoxCast(const glm::vec3& origin, const glm::vec3& halfExtents, const glm::quat& rotation,
                                               const glm::vec3& direction, float distance, const QueryFilter& filter) const
    {
        return m_world->BoxCast(origin, halfExtents, rotation, direction, distance, filter);
    }

    std::vector<PhysicsOverlap> Physics::OverlapSphere(const glm::vec3& center, float radius, const QueryFilter& filter) const
    {
        return m_world->OverlapSphere(center, radius, filter);
    }

    std::vector<PhysicsOverlap> Physics::OverlapBox(const glm::vec3& center, const glm::vec3& halfExtents, const glm::quat& rotation,
                                                    const QueryFilter& filter) const
    {
        return m_world->OverlapBox(center, halfExtents, rotation, filter);
    }

    static void RestorePoses(ScenePart& scene, const Changes<WorldTransformComponent>& moved, Physics& physics) { physics.WritePoses(scene, moved, 1.0f); }
    template <typename T>
    static void SendAll(EventSource<T>& source, const std::vector<T>& events)
    {
        for (const T& event : events)
            source.Send(event);

        source.ForgetDestroyed(); // a step tells everything about what was destroyed before it
    }

    static void StepPhysics(ScenePart& scene, const Changes<ColliderComponent>& colliders, const Changes<TriggerComponent>& triggers,
                            const Changes<RigidBodyComponent>& bodies, const Changes<WorldTransformComponent>& moved, Physics& physics,
                            const Time& time, EventSource<Collision>& collisions, EventSource<CollisionContact>& contacts,
                            EventSource<Trigger>& zones, EventSource<TriggerContact>& zoneContacts)
    {
        const ContactEvents events = physics.Step(scene, colliders, triggers, bodies, moved, time.Delta);
        SendAll(collisions, events.Collisions);
        SendAll(contacts, events.CollisionContacts);
        SendAll(zones, events.Triggers);
        SendAll(zoneContacts, events.TriggerContacts);
    }
    static void ShowPoses(ScenePart& scene, const Changes<WorldTransformComponent>& moved, Physics& physics, const Time& time)
    {
        physics.WritePoses(scene, moved, time.StepFraction);
    }

    static const System kRestorePoses{ "RestorePoses", Stage::PreFixed, RestorePoses };

    // Not in Fixed, where it would run before the game's systems, and each force and kinematic movement would count a step late
    static const System kStepPhysics{ "StepPhysics", Stage::PostFixed, StepPhysics };

    static const System kShowPoses{ "ShowPoses", Stage::Update, ShowPoses };

    // Again, for the bodies whose parent was moved in Update
    static const System kHoldPoses{ "HoldPoses", Stage::PostUpdate, ShowPoses };

    void AddPhysics(Scope& engine, const PhysicsSettings& settings, const AssetManager& assets)
    {
        engine.AddService<Physics>(settings, assets);
        engine.AddService<EventSource<Collision>>();
        engine.AddService<EventSource<CollisionContact>>();
        engine.AddService<EventSource<Trigger>>();
        engine.AddService<EventSource<TriggerContact>>();

        engine.AddSystem(kRestorePoses);
        engine.AddSystem(kStepPhysics);
        engine.AddSystem(kShowPoses);
        engine.AddSystem(kHoldPoses);
    }
}
