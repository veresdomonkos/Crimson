#pragma once
#include <Jolt/Jolt.h>

#include <map>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/EPhysicsUpdateError.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <entt/entity/entity.hpp>

#include "body.hpp"
#include "change_reader.hpp"
#include "collider_shapes.hpp"
#include "contacts.hpp"
#include "crimson/assets/asset_manager.hpp"
#include "crimson/assets/asset_store.hpp"
#include "crimson/physics/physics.hpp"
#include "crimson/physics/physics_components.hpp"
#include "crimson/scene/scene_entities.hpp"
#include "physics_layers.hpp"

namespace crimson
{
    // A push from outside. One at a point is the same push at the entity's origin and a turn, as the center of mass isn't known before
    // the step.
    struct Push
    {
        glm::vec3 Linear{ 0.0f };
        glm::vec3 Turn{ 0.0f };     // around the center of mass, but for those at points
        glm::vec3 AtPoints{ 0.0f }; // the ones in Linear whose Turn is around the origin

        void AddAt(const glm::vec3& push, const glm::vec3& fromOrigin);
        [[nodiscard]] glm::vec3 TurnAround(const glm::vec3& center) const { return Turn - glm::cross(center, AtPoints); }
    };

    // What code asked for since the last step
    struct Asked
    {
        std::optional<glm::vec3> Velocity;
        std::optional<glm::vec3> AngularVelocity;
        Push Impulse; // on top of the velocities
        Push Force;   // all through the step
    };

    // Jolt's world, and what keeps it and a scene in step.
    //
    // Everything that changes a body, so what its components say, where the game put it and what was asked for, is taken in when a step
    // begins, while every Transform is exact. Only Teleport and SetRotation count at once. Refresh is the one way a body comes to be
    // what the components say, and WritePose the one way it gets into its Transform.
    //
    // On Jolt's threads run only Jolt, the filters and the combine functions, which read the bodies here and never the scene,
    // the assets or the log.
    class PhysicsWorld
    {
    public:
        using ColliderChanges = Changes<ColliderComponent>;
        using TriggerChanges = Changes<TriggerComponent>;
        using BodyChanges = Changes<RigidBodyComponent>;
        using WorldChanges = Changes<WorldTransformComponent>;

        // After StartJolt
        PhysicsWorld(const PhysicsSettings& settings, const AssetManager& assets);

        // The body as the last step left it, for who asks. Null for an entity without one, and for one that is gone or off.
        [[nodiscard]] const Body* FindRigidBody(ConstEntity entity) const;

        // For who pushes. It counts in the next step, so the body, its parts and its place can come after it.
        [[nodiscard]] Asked& Ask(ConstEntity entity) { return m_asked[entity.GetRaw()]; }

        // With what was asked for since the last step
        [[nodiscard]] glm::vec3 VelocityOf(ConstEntity entity) const;
        [[nodiscard]] glm::vec3 AngularVelocityOf(ConstEntity entity) const;

        // As Physics has them
        [[nodiscard]] std::optional<PhysicsHit> Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance, const QueryFilter& filter);
        [[nodiscard]] std::optional<PhysicsHit> SphereCast(const glm::vec3& origin, float radius, const glm::vec3& direction, float distance,
                                                           const QueryFilter& filter);
        [[nodiscard]] std::optional<PhysicsHit> BoxCast(const glm::vec3& origin, const glm::vec3& halfExtents, const glm::quat& rotation,
                                                        const glm::vec3& direction, float distance, const QueryFilter& filter);
        [[nodiscard]] std::vector<PhysicsOverlap> OverlapSphere(const glm::vec3& center, float radius, const QueryFilter& filter);
        [[nodiscard]] std::vector<PhysicsOverlap> OverlapBox(const glm::vec3& center, const glm::vec3& halfExtents, const glm::quat& rotation,
                                                             const QueryFilter& filter);

        // At once. What is left out stays physics' own. What is under the entity goes along by the same movement, but for a dynamic body
        // and what is under that. With a position all of it is there without a way, and with only a rotation the kinematic ones turn
        // there in the step, and push.
        void Place(Entity entity, const std::optional<glm::vec3>& position, const std::optional<glm::quat>& rotation);

        [[nodiscard]] std::vector<ContactEvent> Step(SceneEntities& entities, const ColliderChanges& colliders, const TriggerChanges& triggers,
                                                     const BodyChanges& bodies, const WorldChanges& moved, float seconds);

        // Puts the bodies in their Transforms as they are this far between the last two steps, where 1 is exactly the last one. Those
        // that move, and those whose place in the world something else changed.
        void WritePoses(SceneEntities& entities, const WorldChanges& moved, float fraction);
    private:
        // Entities whose bodies aren't as the scene says, each once and in the order they were found, as the order in which
        // bodies are made has a say in what the simulation does
        class StaleBodies
        {
        public:
            void Add(entt::entity entity)
            {
                if (m_known.insert(entity).second)
                    m_entities.push_back(entity);
            }

            [[nodiscard]] const std::vector<entt::entity>& InOrder() const { return m_entities; }

            void Clear()
            {
                m_entities.clear();
                m_known.clear();
            }
        private:
            std::vector<entt::entity> m_entities;
            std::unordered_set<entt::entity> m_known;
        };

        // The bodies of one kind, and which of them has each collider, or each trigger
        struct BodySet
        {
            bool IsSensors = false;
            std::map<entt::entity, Body> Bodies; // by the owner, and gone through in an order that is always the same
            std::unordered_map<entt::entity, entt::entity> OwnerOf; // by the collider or trigger
        };

        // What Place does to what is under the entity
        struct Movement
        {
            glm::mat4 Exact; // in the world as the last step left it
            glm::mat4 Back;  // for what stays: from where it is drawn now to where it was
            bool IsJump;
        };

        [[nodiscard]] JPH::BodyInterface& Interface() { return m_system.GetBodyInterfaceNoLock(); }
        [[nodiscard]] static Body* Find(BodySet& set, entt::entity entity);
        [[nodiscard]] Body* Find(entt::entity entity) { return Find(m_solids, entity); }

        // Where it was after the last step, with what the game did since to an entity that isn't a body
        [[nodiscard]] Placed ExactOf(ConstEntity entity);

        void PlaceUnder(Entity entity, const Movement& movement);
        void TakeAlong(Body& body, ConstEntity entity, const Movement& movement);

        // The layers as bits, all of them if there is none
        [[nodiscard]] uint32_t BitsOf(const std::vector<CollisionLayerID>& layers);
        [[nodiscard]] PhysicsHit HitOf(JPH::BodyID id, const JPH::SubShapeID& subShape, const glm::vec3& point, const glm::vec3& normal, float distance) const;
        [[nodiscard]] std::optional<PhysicsHit> Cast(const JPH::Shape& shape, const Pose& from, const glm::vec3& direction, float distance,
                                                     const QueryFilter& filter);
        [[nodiscard]] std::vector<PhysicsOverlap> Overlap(const JPH::Shape& shape, const Pose& at, const QueryFilter& filter);

        // Makes the entity's body and sensor, or adjusts the ones it has, or removes them. The body, or null if it has none then.
        // Velocity and pose stay. The bodies that it took colliders or triggers from, or that get those it let go, are stale after it.
        Body* Refresh(const SceneEntities& entities, entt::entity handle);
        Body* RefreshIn(BodySet& set, const SceneEntities& entities, entt::entity handle);
        Body* Make(BodySet& set, ConstEntity entity, const RigidBodyComponent* settings);
        void Adjust(Body& body, const JPH::Shape* shape);
        void Remove(BodySet& set, entt::entity entity);
        static void LetGoOfColliders(BodySet& set, const Body& body);

        [[nodiscard]] std::vector<Part> MakeParts(ConstEntity owner, const Body& body, const glm::mat3& rest);

        void AddStaleByAssets();
        void AddStaleByColliders(const ColliderChanges& colliders, const TriggerChanges& triggers, const BodyChanges& bodies);
        void AddStaleByMoves(const WorldChanges& moved);

        // The one the collider or trigger is a part of, or was, unless that has it as it is now
        void AddOwner(BodySet& set, ConstEntity shape);

        // Null if nothing was asked for, or it won't count, as the entity isn't a dynamic body
        [[nodiscard]] const Asked* AskedOf(ConstEntity entity) const;

        // The parts of the step, in their order: what the components say, where the game put the bodies and what it asked for, and
        // then Jolt's own
        void RefreshStale(const SceneEntities& entities, const ColliderChanges& colliders, const TriggerChanges& triggers,
                          const BodyChanges& bodies, const WorldChanges& moved);
        void TakeAll(const SceneEntities& entities, const WorldChanges& moved, float seconds);
        void PushAll(const SceneEntities& entities, float seconds);
        void UpdateJolt(float seconds);

        // Takes what the game did with the body since the last step
        void Take(Body& body, ConstEntity entity, float seconds);

        // Gives a kinematic body the speed that brings it to World in the step, and so wakes it. One that is there has none and can fall
        // asleep, which lets what lies on it do so too.
        void MoveInJolt(const Body& body, float seconds);

        // Puts the sensors under rigid bodies where their owners are, or are about to be
        void PlaceSensors(const SceneEntities& entities);

        // Tells the tracker the triggers that a fast body went through in the step, which Jolt's own continuous collision leaves out
        void SweepFast();
        void Sweep(const Body& body, const Part& part, const glm::vec3& way);

        void ReadBack(const JPH::BodyIDVector& active);

        // Measures it from the world from now on, where it stands still at World until the step. The only place that does, as Jolt has to
        // have it there too.
        void StandInWorld(Body& body);

        void WritePose(SceneEntities& entities, Body& body, float fraction);
        void PutInTransform(Entity entity, Body& body, const Pose& local);

        // For what is under a body that was written: dynamic bodies stay where they are, and kinematic ones came along
        void WritePosesUnder(SceneEntities& entities, ConstEntity entity, float fraction);

        void PutInJolt(const Body& body, JPH::EActivation activation);
        void AddMoving(Body& body);

        // Jolt lets what rested on something sleep on when that goes or changes
        void WakeAround(JPH::AABox bounds);
    private:
        LayerTable m_layers;
        MovingLayers m_movingLayers;
        MovingFilter m_movingFilter;
        BodyFilter m_bodyFilter{ m_layers };
        ColliderFilter m_colliderFilter{ m_layers };

        ContactTracker m_contacts;
        ColliderShapes m_shapes;
        const AssetManager& m_assets;
        AssetChangeReader<Mesh> m_meshes;
        AssetChangeReader<PhysicsMaterial> m_materials;

        JPH::TempAllocatorImplWithMallocFallback m_memory;
        JPH::JobSystemThreadPool m_jobs;
        JPH::PhysicsSystem m_system;

        BodySet m_solids;
        BodySet m_sensors{ .IsSensors = true };
        std::map<entt::entity, Asked> m_asked; // for the next step, in an order that is always the same
        StaleBodies m_stale; // to be refreshed in the next step

        std::vector<Body*> m_moving; // what Jolt moved in the last step, and what is to be taken in the next

        const SceneEntities* m_entities = nullptr; // that it was stepped with, for the queries

        bool m_hasStepped = false;
        JPH::EPhysicsUpdateError m_lastError = JPH::EPhysicsUpdateError::None;
    };
}
