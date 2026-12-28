#pragma once
#include <memory>
#include <optional>
#include <vector>

#include "change_reader.hpp"
#include "contacts.hpp"
#include "crimson/assets/asset_manager.hpp"
#include "crimson/physics/physics.hpp"
#include "crimson/runtime/container.hpp"
#include "crimson/runtime/stepped.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    class PhysicsWorld;

    // The Physics of a running scene, which Jolt simulates
    class JoltPhysics final : public Physics, public Stepped, public Scoped
    {
    public:
        JoltPhysics(const PhysicsSettings& settings, const AssetManager& assets);
        ~JoltPhysics() override;

        void AddForce(ConstEntity body, const glm::vec3& force) override;
        void AddForceAt(ConstEntity body, const glm::vec3& force, const glm::vec3& point) override;
        void AddTorque(ConstEntity body, const glm::vec3& torque) override;

        void AddImpulse(ConstEntity body, const glm::vec3& impulse) override;
        void AddImpulseAt(ConstEntity body, const glm::vec3& impulse, const glm::vec3& point) override;
        void AddAngularImpulse(ConstEntity body, const glm::vec3& impulse) override;

        [[nodiscard]] glm::vec3 GetVelocity(ConstEntity body) const override;
        [[nodiscard]] glm::vec3 GetVelocityAt(ConstEntity body, const glm::vec3& point) const override;
        [[nodiscard]] glm::vec3 GetAngularVelocity(ConstEntity body) const override;

        void SetVelocity(ConstEntity body, const glm::vec3& velocity) override;
        void SetAngularVelocity(ConstEntity body, const glm::vec3& velocity) override;

        void Teleport(Entity entity, const glm::vec3& position, const std::optional<glm::quat>& rotation) override;
        void SetRotation(Entity entity, const glm::quat& rotation) override;

        [[nodiscard]] std::optional<PhysicsHit> Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance,
                                                        const QueryFilter& filter) const override;
        [[nodiscard]] std::optional<PhysicsHit> SphereCast(const glm::vec3& origin, float radius, const glm::vec3& direction, float distance,
                                                           const QueryFilter& filter) const override;
        [[nodiscard]] std::optional<PhysicsHit> BoxCast(const glm::vec3& origin, const glm::vec3& halfExtents, const glm::quat& rotation,
                                                        const glm::vec3& direction, float distance, const QueryFilter& filter) const override;

        [[nodiscard]] std::vector<PhysicsOverlap> OverlapSphere(const glm::vec3& center, float radius, const QueryFilter& filter) const override;
        [[nodiscard]] std::vector<PhysicsOverlap> OverlapBox(const glm::vec3& center, const glm::vec3& halfExtents, const glm::quat& rotation,
                                                             const QueryFilter& filter) const override;

        // The scene that it moves
        void Attach(Container& scope) override;

        void Restore() override;
        void Step(float seconds) override;
        void Show(float fraction) override;
    private:
        // What is new in the scene, for each part of a frame that has to know
        struct Readers
        {
            explicit Readers(SceneEntities& entities);

            ChangeReader<WorldTransformComponent> Restored;
            ChangeReader<WorldTransformComponent> Shown;

            // Of the step
            ChangeReader<ColliderComponent> Colliders;
            ChangeReader<TriggerComponent> Triggers;
            ChangeReader<RigidBodyComponent> Bodies;
            ChangeReader<WorldTransformComponent> Moved;
        };

        // Tells the entities of both sides, as each sees it
        void Send(const ContactEvent& event);
    private:
        std::unique_ptr<PhysicsWorld> m_world;
        SceneEntities* m_entities = nullptr;
        std::unique_ptr<Readers> m_readers;
    };

    inline void Describe(TypeBuilder<JoltPhysics>& physics) { physics.Named("Jolt Physics"); }
}
