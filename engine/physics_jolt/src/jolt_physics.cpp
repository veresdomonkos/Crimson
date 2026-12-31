#include "crimson/physics_jolt/jolt_physics.hpp"

#include "change_reader.hpp"
#include "contacts.hpp"
#include "crimson/physics/physics_components.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/derived_components.hpp"
#include "jolt_runtime.hpp"
#include "physics_world.hpp"

namespace crimson
{
    struct JoltPhysics::Readers
    {
        explicit Readers(SceneEntities& entities)
            : Restored(entities), Shown(entities), Colliders(entities), Triggers(entities), Bodies(entities), Moved(entities) {}

        ChangeReader<WorldTransformComponent> Restored;
        ChangeReader<WorldTransformComponent> Shown;

        // Of the step
        ChangeReader<ColliderComponent> Colliders;
        ChangeReader<TriggerComponent> Triggers;
        ChangeReader<RigidBodyComponent> Bodies;
        ChangeReader<WorldTransformComponent> Moved;
    };

    JoltPhysics::JoltPhysics(const PhysicsSettings& settings, const AssetManager& assets)
    {
        StartJolt();
        m_world = std::make_unique<PhysicsWorld>(settings, assets);
    }

    JoltPhysics::~JoltPhysics() = default;

    static glm::vec3 PositionOf(ConstEntity entity)
    {
        return glm::vec3(entity.Get<WorldTransformComponent>().Matrix[3]);
    }

    void JoltPhysics::AddForce(ConstEntity body, const glm::vec3& force)
    {
        if (body)
            m_world->Ask(body).Force.Linear += force;
    }

    void JoltPhysics::AddForceAt(ConstEntity body, const glm::vec3& force, const glm::vec3& point)
    {
        if (body)
            m_world->Ask(body).Force.AddAt(force, point - PositionOf(body));
    }

    void JoltPhysics::AddTorque(ConstEntity body, const glm::vec3& torque)
    {
        if (body)
            m_world->Ask(body).Force.Turn += torque;
    }

    void JoltPhysics::AddImpulse(ConstEntity body, const glm::vec3& impulse)
    {
        if (body)
            m_world->Ask(body).Impulse.Linear += impulse;
    }

    void JoltPhysics::AddImpulseAt(ConstEntity body, const glm::vec3& impulse, const glm::vec3& point)
    {
        if (body)
            m_world->Ask(body).Impulse.AddAt(impulse, point - PositionOf(body));
    }

    void JoltPhysics::AddAngularImpulse(ConstEntity body, const glm::vec3& impulse)
    {
        if (body)
            m_world->Ask(body).Impulse.Turn += impulse;
    }

    glm::vec3 JoltPhysics::GetVelocity(ConstEntity body) const
    {
        return m_world->VelocityOf(body);
    }

    glm::vec3 JoltPhysics::GetVelocityAt(ConstEntity body, const glm::vec3& point) const
    {
        const Body* found = m_world->FindRigidBody(body);
        if (!found)
            return m_world->VelocityOf(body);

        const glm::vec3 fromCenter = point - PositionOf(body) - CenterOfMassOf(*found);
        return m_world->VelocityOf(body) + glm::cross(m_world->AngularVelocityOf(body), fromCenter);
    }

    glm::vec3 JoltPhysics::GetAngularVelocity(ConstEntity body) const
    {
        return m_world->AngularVelocityOf(body);
    }

    void JoltPhysics::SetVelocity(ConstEntity body, const glm::vec3& velocity)
    {
        if (!body)
            return;

        Asked& asked = m_world->Ask(body);
        asked.Velocity = velocity;
        asked.Impulse.Linear = {};
    }

    void JoltPhysics::SetAngularVelocity(ConstEntity body, const glm::vec3& velocity)
    {
        if (!body)
            return;

        Asked& asked = m_world->Ask(body);
        asked.AngularVelocity = velocity;
        asked.Impulse.Turn = asked.Impulse.AtPoints = {};
    }

    void JoltPhysics::Teleport(Entity entity, const glm::vec3& position, const std::optional<glm::quat>& rotation)
    {
        if (entity)
            m_world->Place(entity, position, rotation);
    }

    void JoltPhysics::SetRotation(Entity entity, const glm::quat& rotation)
    {
        if (entity)
            m_world->Place(entity, {}, rotation);
    }

    std::optional<PhysicsHit> JoltPhysics::Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance, const QueryFilter& filter) const
    {
        return m_world->Raycast(origin, direction, distance, filter);
    }

    std::optional<PhysicsHit> JoltPhysics::SphereCast(const glm::vec3& origin, float radius, const glm::vec3& direction, float distance,
                                                  const QueryFilter& filter) const
    {
        return m_world->SphereCast(origin, radius, direction, distance, filter);
    }

    std::optional<PhysicsHit> JoltPhysics::BoxCast(const glm::vec3& origin, const glm::vec3& halfExtents, const glm::quat& rotation,
                                               const glm::vec3& direction, float distance, const QueryFilter& filter) const
    {
        return m_world->BoxCast(origin, halfExtents, rotation, direction, distance, filter);
    }

    std::vector<PhysicsOverlap> JoltPhysics::OverlapSphere(const glm::vec3& center, float radius, const QueryFilter& filter) const
    {
        return m_world->OverlapSphere(center, radius, filter);
    }

    std::vector<PhysicsOverlap> JoltPhysics::OverlapBox(const glm::vec3& center, const glm::vec3& halfExtents, const glm::quat& rotation,
                                                    const QueryFilter& filter) const
    {
        return m_world->OverlapBox(center, halfExtents, rotation, filter);
    }

    void JoltPhysics::Attach(RunningScope& scope)
    {
        m_entities = scope.Top().GetEntities();
        m_readers = std::make_unique<Readers>(*m_entities);
    }

    void JoltPhysics::BeginStep()
    {
        m_world->WritePoses(*m_entities, m_readers->Restored.Take(), 1.0f);
    }

    void JoltPhysics::Show(float fraction)
    {
        m_world->WritePoses(*m_entities, m_readers->Shown.Take(), fraction);
    }

    void JoltPhysics::Step(float seconds)
    {
        const std::vector<ContactEvent> events = m_world->Step(*m_entities, m_readers->Colliders.Take(), m_readers->Triggers.Take(),
                                                               m_readers->Bodies.Take(), m_readers->Moved.Take(), seconds);
        for (const ContactEvent& event : events)
            Send(event);

        // A step tells everything about what was destroyed before it
        std::erase_if(m_touches, [&](const auto& touches) { return !m_entities->Valid(touches.first); });
    }

    void JoltPhysics::Send(const ContactEvent& event)
    {
        const auto tell = [&](const TouchSide& self, const TouchSide& other, bool isA)
        {
            // Of a pair of colliders, those are told that are a part of another entity's body, which is told of the pair of bodies
            if (!event.IsOfBodies && self.Collider == self.Body)
                return;

            const auto touches = m_touches.find((event.IsOfBodies ? self.Body : self.Collider).GetRaw());
            if (touches == m_touches.end())
                return;

            if (event.IsTrigger)
            {
                (event.IsEnter ? touches->second.TriggerEnter : touches->second.TriggerExit).Send({ .Self = self, .Other = other, .IsArea = isA });
                return;
            }

            (event.IsEnter ? touches->second.CollisionEnter : touches->second.CollisionExit).Send(
                { .Self = self, .Other = other, .Point = event.Point, .Normal = isA ? -event.Normal : event.Normal,
                  .Speed = event.Speed, .Impulse = event.Impulse });
        };

        tell(event.A, event.B, true);
        tell(event.B, event.A, false);
    }
}
