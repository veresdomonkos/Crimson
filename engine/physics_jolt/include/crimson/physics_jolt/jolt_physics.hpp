#pragma once
#include <memory>
#include <optional>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/physics/physics.hpp"
#include "crimson/game/running_scope.hpp"
#include "crimson/game/frame_part.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/project/physics_settings.hpp"
#include "crimson/scene/scene_entities.hpp"
#include "crimson/reflection/type_builder.hpp"

namespace crimson
{
    class PhysicsWorld;
    struct ContactEvent;

    // The Physics of a running scene, which Jolt simulates. The assets have to outlive it.
    class JoltPhysics final : public Physics, public FramePart, public Scoped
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
        void Attach(RunningScope& scope) override;

        // Puts what is drawn between two steps back exactly where the last one left it
        void BeginStep() override;

        void Step(float seconds) override;

        // Draws what moves between the last two steps
        void Show(float fraction) override;
    private:
        // What is new in the scene, for each part of a frame that has to know
        struct Readers;

        // Tells the entities of both sides, as each sees it
        void Send(const ContactEvent& event);
    private:
        std::unique_ptr<PhysicsWorld> m_world;
        SceneEntities* m_entities = nullptr;
        std::unique_ptr<Readers> m_readers;
    };

    inline void Describe(TypeBuilder<JoltPhysics>& physics) { physics.Named("Jolt Physics"); }
}
