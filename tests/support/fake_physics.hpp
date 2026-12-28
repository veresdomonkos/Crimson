#pragma once
#include <optional>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include <crimson/physics/physics.hpp>
#include <crimson/runtime/stepped.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/types/type_builder.hpp>

namespace crimson::tests
{
    // A Physics that simulates nothing, for testing game code: queries answer what the test says, and the test says what touches.
    // It remembers the velocities it is given, as those of bodies of 1 kg.
    class FakePhysics final : public Physics, public Stepped
    {
    public:
        std::optional<PhysicsHit> Hit;        // of every ray and cast that is long enough
        std::vector<PhysicsOverlap> Overlaps; // of every overlap
        int Steps = 0;

        // Tells both that they hit each other. Without the other, it is something that isn't in the scene.
        void Collide(ConstEntity entity, float speed, ConstEntity other = {})
        {
            const TouchSide self{ entity, entity, {} };
            const TouchSide otherSide{ other, other, {} };
            OnCollisionEnter(entity).Send({ .Self = self, .Other = otherSide, .Speed = speed });
            if (other)
                OnCollisionEnter(other).Send({ .Self = otherSide, .Other = self, .Speed = speed });
        }

        // Tells both that the visitor went into the trigger, or out of it
        void GoIn(ConstEntity trigger, ConstEntity visitor) { Tell(&Physics::OnTriggerEnter, trigger, visitor); }
        void GoOut(ConstEntity trigger, ConstEntity visitor) { Tell(&Physics::OnTriggerExit, trigger, visitor); }

        void AddForce(ConstEntity, const glm::vec3&) override {}
        void AddForceAt(ConstEntity, const glm::vec3&, const glm::vec3&) override {}
        void AddTorque(ConstEntity, const glm::vec3&) override {}
        void AddImpulse(ConstEntity body, const glm::vec3& impulse) override { m_velocities[body.GetRaw()] += impulse; }
        void AddImpulseAt(ConstEntity body, const glm::vec3& impulse, const glm::vec3&) override { AddImpulse(body, impulse); }
        void AddAngularImpulse(ConstEntity, const glm::vec3&) override {}

        [[nodiscard]] glm::vec3 GetVelocity(ConstEntity body) const override { return Of(m_velocities, body); }
        [[nodiscard]] glm::vec3 GetVelocityAt(ConstEntity body, const glm::vec3&) const override { return GetVelocity(body); }
        [[nodiscard]] glm::vec3 GetAngularVelocity(ConstEntity body) const override { return Of(m_angularVelocities, body); }

        void SetVelocity(ConstEntity body, const glm::vec3& velocity) override { m_velocities[body.GetRaw()] = velocity; }
        void SetAngularVelocity(ConstEntity body, const glm::vec3& velocity) override { m_angularVelocities[body.GetRaw()] = velocity; }

        // Under a parent that is where the world begins
        void Teleport(Entity entity, const glm::vec3& position, const std::optional<glm::quat>& rotation) override
        {
            entity.Patch<TransformComponent>([&](TransformComponent& transform)
            {
                transform.Position = position;
                transform.Rotation = rotation.value_or(transform.Rotation);
            });
        }

        void SetRotation(Entity entity, const glm::quat& rotation) override
        {
            entity.Patch<TransformComponent>([&](TransformComponent& transform) { transform.Rotation = rotation; });
        }

        [[nodiscard]] std::optional<PhysicsHit> Raycast(const glm::vec3&, const glm::vec3&, float distance, const QueryFilter&) const override
        {
            return Within(distance);
        }

        [[nodiscard]] std::optional<PhysicsHit> SphereCast(const glm::vec3&, float, const glm::vec3&, float distance, const QueryFilter&) const override
        {
            return Within(distance);
        }

        [[nodiscard]] std::optional<PhysicsHit> BoxCast(const glm::vec3&, const glm::vec3&, const glm::quat&, const glm::vec3&, float distance,
                                                        const QueryFilter&) const override
        {
            return Within(distance);
        }

        [[nodiscard]] std::vector<PhysicsOverlap> OverlapSphere(const glm::vec3&, float, const QueryFilter&) const override { return Overlaps; }
        [[nodiscard]] std::vector<PhysicsOverlap> OverlapBox(const glm::vec3&, const glm::vec3&, const glm::quat&, const QueryFilter&) const override
        {
            return Overlaps;
        }

        void Restore() override {}
        void Step(float) override { ++Steps; }
        void Show(float) override {}
    private:
        using Velocities = std::unordered_map<entt::entity, glm::vec3>;

        [[nodiscard]] static glm::vec3 Of(const Velocities& velocities, ConstEntity body)
        {
            const auto found = velocities.find(body.GetRaw());
            return found != velocities.end() ? found->second : glm::vec3(0.0f);
        }

        [[nodiscard]] std::optional<PhysicsHit> Within(float distance) const
        {
            return Hit && Hit->Distance <= distance ? Hit : std::nullopt;
        }

        void Tell(Event<Trigger>& (Physics::* event)(ConstEntity), ConstEntity trigger, ConstEntity visitor)
        {
            const TouchSide area{ trigger, trigger, {} };
            const TouchSide other{ visitor, visitor, {} };
            (this->*event)(trigger).Send({ .Self = area, .Other = other, .IsArea = true });
            (this->*event)(visitor).Send({ .Self = other, .Other = area, .IsArea = false });
        }
    private:
        Velocities m_velocities;
        Velocities m_angularVelocities;
    };

    inline void Describe(TypeBuilder<FakePhysics>& physics) { physics.Named("Fake Physics"); }
}
