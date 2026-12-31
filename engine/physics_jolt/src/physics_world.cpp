#include "physics_world.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <optional>
#include <string>
#include <utility>

#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/EmptyShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/PhysicsSettings.h>

#include "crimson/core/log.hpp"
#include "crimson/physics/physics_components.hpp"
#include "crimson/physics/physics_material.hpp"
#include "entity_name.hpp"
#include "jolt_convert.hpp"

namespace crimson
{
    // What Jolt's own examples have for a real game
    constexpr JPH::uint kMaxBodies = 65536;
    constexpr JPH::uint kMaxBodyPairs = 65536;
    constexpr JPH::uint kMaxContacts = 10240;
    constexpr JPH::uint kStepMemory = 16 * 1024 * 1024;

    constexpr float kLeastMass = 0.001f;

    static ConstEntity ParentOf(ConstEntity entity)
    {
        return entity.GetEntities()->GetEntity(entity.Get<RelationshipComponent>().Parent);
    }

    static glm::mat4 ParentWorldOf(ConstEntity entity)
    {
        const ConstEntity parent = ParentOf(entity);
        return parent ? parent.Get<WorldTransformComponent>().Matrix : glm::mat4(1.0f);
    }

    // As its Transform has it
    static Placed PlacedOf(ConstEntity entity)
    {
        const glm::mat4& matrix = entity.Get<WorldTransformComponent>().Matrix;
        const SplitMatrix split = Split(matrix);
        if (!IsFlat(glm::mat3(matrix)))
            return { split.Where, split.Rest };

        // Flat it doesn't say its rotation, which has to be there when it has a scale again
        const ConstEntity parent = ParentOf(entity);
        const glm::quat& local = entity.Get<TransformComponent>().Rotation;
        const glm::quat rotation = parent ? glm::normalize(PlacedOf(parent).Where.Rotation * local) : local;
        return { { split.Where.Position, rotation }, glm::mat3_cast(glm::conjugate(rotation)) * glm::mat3(matrix) };
    }

    static Pose LocalPoseOf(ConstEntity entity)
    {
        const auto& transform = entity.Get<TransformComponent>();
        return { transform.Position, transform.Rotation };
    }

    // Whether its shapes were made for another scale or shear. Physics turning a body under an uneven scale changes the shear too,
    // and has to leave the shapes as they are.
    static bool HasOtherRest(const Body& body, ConstEntity entity)
    {
        if (!body.IsDynamic())
            return !IsSameRest(PlacedOf(entity).Rest, body.Rest);

        return entity.Get<TransformComponent>().Scale != body.Scale || !IsSameRest(Split(ParentWorldOf(entity)).Rest, body.ParentRest);
    }

    static bool HasShapeFor(ConstEntity entity, bool sensor)
    {
        return sensor ? entity.Has<TriggerComponent>() : entity.Has<ColliderComponent>();
    }

    // The entity whose body the collider, or the trigger, is a part of. Invalid if it is in none.
    static ConstEntity OwnerOf(ConstEntity shape, bool sensor)
    {
        if (IsOff(shape) || !HasShapeFor(shape, sensor))
            return {};

        for (ConstEntity entity = shape; entity; entity = ParentOf(entity))
        {
            if (entity.Has<RigidBodyComponent>())
                return entity;
        }

        return shape;
    }

    static glm::mat4 LocalUpTo(ConstEntity entity, entt::entity owner)
    {
        glm::mat4 local(1.0f);
        for (; entity.GetRaw() != owner; entity = ParentOf(entity))
            local = entity.Get<TransformComponent>().GetLocalMatrix() * local;

        return local;
    }

    // The entity's colliders, or triggers, and those under it that are on, down to the next rigid body
    static void CollectShapes(ConstEntity entity, bool sensor, std::vector<ConstEntity>& shapes)
    {
        if (HasShapeFor(entity, sensor))
            shapes.push_back(entity);

        for (const entt::entity handle : entity.Get<RelationshipComponent>().Children)
        {
            const ConstEntity child = entity.GetEntities()->GetEntity(handle);
            if (!child.Has<RigidBodyComponent>() && !IsOff(child))
                CollectShapes(child, sensor, shapes);
        }
    }

    static bool HasShape(const Part& part)
    {
        return part.Shape.has_value();
    }

    static JPH::RefConst<JPH::Shape> MakeShape(const std::vector<Part>& parts)
    {
        JPH::StaticCompoundShapeSettings settings;
        for (const Part& part : parts)
        {
            if (HasShape(part))
                settings.AddShape(ToJolt(part.Place.Position), ToJolt(part.Place.Rotation), part.Shape->GetPtr());
        }

        if (settings.mSubShapes.empty())
            return new JPH::EmptyShape();

        return settings.Create().Get();
    }

    static JPH::ObjectLayer LayerOf(const Body& body)
    {
        JPH::ObjectLayer layer = body.IsStatic() ? 0 : kMovingBit;
        for (const Part& part : body.Parts)
        {
            if (HasShape(part))
                layer |= part.Layer;
        }

        return layer;
    }

    static JPH::MassProperties MassOf(const Body& body, const JPH::Shape& shape)
    {
        // Physics doesn't move it, so it only has to be valid, which a mesh's own isn't
        if (!body.IsDynamic())
            return { .mMass = 1.0f, .mInertia = JPH::Mat44::sIdentity() };

        JPH::MassProperties mass = shape.GetMassProperties();
        mass.ScaleToMass(std::max(body.Settings->Mass, kLeastMass));
        return mass;
    }

    static JPH::EMotionType MotionOf(const Body& body)
    {
        return body.IsStatic() ? JPH::EMotionType::Static : body.IsKinematic() ? JPH::EMotionType::Kinematic : JPH::EMotionType::Dynamic;
    }

    static JPH::EMotionQuality QualityOf(const Body& body)
    {
        return body.IsDynamic() && body.Settings->Fast ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
    }

    // Jolt makes one contact of those of several parts, with the materials of the first, which is only right if all have the same
    static bool CanMergeContacts(const Body& body)
    {
        return std::ranges::all_of(body.Parts, [&](const Part& part)
        {
            return part.Friction == body.Parts.front().Friction && part.Bounciness == body.Parts.front().Bounciness;
        });
    }

    static JPH::BodyCreationSettings CreationOf(Body& body, const JPH::Shape* shape)
    {
        JPH::BodyCreationSettings creation(shape, ToJolt(body.World.Position), ToJolt(body.World.Rotation), MotionOf(body), LayerOf(body));
        creation.mUserData = reinterpret_cast<JPH::uint64>(&body);
        creation.mAllowDynamicOrKinematic = !body.IsStatic();
        creation.mIsSensor = body.IsSensor;
        creation.mMotionQuality = QualityOf(body);
        creation.mUseManifoldReduction = CanMergeContacts(body);
        creation.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
        creation.mMassPropertiesOverride = MassOf(body, *shape);
        return creation;
    }

    // Whether Jolt has it exactly where it should be, down to the last bit, as any tolerance would swallow a slow movement. Compared by
    // the center of mass, which Jolt keeps in place of the origin.
    static bool IsThereInJolt(const Body& body)
    {
        const JPH::Quat rotation = ToJolt(body.World.Rotation);
        return body.Jolt->GetRotation() == rotation
            && body.Jolt->GetCenterOfMassPosition() == ToJolt(body.World.Position) + rotation * body.Jolt->GetShape()->GetCenterOfMass();
    }

    // How much faster the push makes it spin
    static glm::vec3 TurnedBy(const Body& body, const Push& push)
    {
        return FromJolt(body.Jolt->GetInverseInertia().Multiply3x3(ToJolt(push.TurnAround(CenterOfMassOf(body)))));
    }

    static float CombineFriction(const JPH::Body& a, const JPH::SubShapeID& partA, const JPH::Body& b, const JPH::SubShapeID& partB)
    {
        return std::sqrt(PartOf(a, partA).Friction * PartOf(b, partB).Friction);
    }

    static float CombineBounciness(const JPH::Body& a, const JPH::SubShapeID& partA, const JPH::Body& b, const JPH::SubShapeID& partB)
    {
        return std::max(PartOf(a, partA).Bounciness, PartOf(b, partB).Bounciness);
    }

    PhysicsWorld::PhysicsWorld(const PhysicsSettings& settings, const AssetManager& assets)
        : m_layers(settings), m_shapes(assets), m_assets(assets),
          m_meshes(assets.ReadChanges<Mesh>()), m_materials(assets.ReadChanges<PhysicsMaterial>()),
          m_memory(kStepMemory), m_jobs(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers)
    {
        m_system.Init(kMaxBodies, 0, kMaxBodyPairs, kMaxContacts, m_movingLayers, m_movingFilter, m_bodyFilter);
        m_system.SetGravity(ToJolt(settings.Gravity));
        m_system.SetSimShapeFilter(&m_colliderFilter);
        m_system.SetCombineFriction(CombineFriction);
        m_system.SetCombineRestitution(CombineBounciness);
        m_system.SetContactListener(&m_contacts);
    }

    Body* PhysicsWorld::Find(BodySet& set, entt::entity entity)
    {
        const auto found = set.Bodies.find(entity);
        return found != set.Bodies.end() ? &found->second : nullptr;
    }

    const Body* PhysicsWorld::FindRigidBody(ConstEntity entity) const
    {
        if (IsOff(entity) || !entity.Has<RigidBodyComponent>())
            return nullptr;

        const auto found = m_solids.Bodies.find(entity.GetRaw());
        return found != m_solids.Bodies.end() && !found->second.IsStatic() ? &found->second : nullptr;
    }

    Body* PhysicsWorld::Refresh(const SceneEntities& entities, entt::entity handle)
    {
        Body* body = RefreshIn(m_solids, entities, handle);
        RefreshIn(m_sensors, entities, handle);
        return body;
    }

    Body* PhysicsWorld::RefreshIn(BodySet& set, const SceneEntities& entities, entt::entity handle)
    {
        const ConstEntity entity = entities.GetEntity(handle);
        const RigidBodyComponent* settings = IsOff(entity) ? nullptr : entity.TryGet<RigidBodyComponent>();

        std::vector<entt::entity> before;
        if (const Body* old = Find(set, handle))
            std::ranges::transform(old->Parts, std::back_inserter(before), &Part::Entity);

        // A rigid body always has a solid one, and a sensor only with triggers
        bool isNeeded = settings ? !set.IsSensors : OwnerOf(entity, set.IsSensors) == entity;
        if (settings && set.IsSensors)
        {
            std::vector<ConstEntity> triggers;
            CollectShapes(entity, true, triggers);
            isNeeded = !triggers.empty();
        }

        // A sensor isn't moved by physics, and only stands still without a rigid body
        const RigidBodyComponent kinematic{ .Kinematic = true };
        if (settings && set.IsSensors)
            settings = &kinematic;

        Body* body = nullptr;
        if (isNeeded)
            body = Make(set, entity, settings);
        else
            Remove(set, handle);

        for (const entt::entity shape : before)
        {
            if (set.OwnerOf.contains(shape))
                continue;
            if (const ConstEntity owner = OwnerOf(entities.GetEntity(shape), set.IsSensors))
                m_stale.Add(owner.GetRaw());
        }

        return body;
    }

    Body* PhysicsWorld::Make(BodySet& set, ConstEntity entity, const RigidBodyComponent* settings)
    {
        const entt::entity handle = entity.GetRaw();

        // A static body has no room for a mass and a velocity in Jolt
        if (const Body* old = Find(set, handle); old && old->IsStatic() != !settings)
            Remove(set, handle);

        const auto [found, isNew] = set.Bodies.try_emplace(handle);
        Body& body = found->second;

        const bool wasDynamic = body.IsDynamic();
        body.Entity = handle;
        body.IsSensor = set.IsSensors;
        body.Settings = settings ? std::optional(*settings) : std::nullopt;

        // The game had it until now, so what is in its Transform is no write at the wrong time
        if (isNew || (body.IsDynamic() && !wasDynamic))
        {
            body.InTransform = LocalPoseOf(entity);
            body.InTransformUnder = ParentOf(entity).GetRaw();
        }

        const Placed placed = PlacedOf(entity);
        body.Rest = placed.Rest;
        body.Scale = entity.Get<TransformComponent>().Scale;
        body.ParentRest = Split(ParentWorldOf(entity)).Rest;

        std::vector<Part> parts = MakeParts(entity, body, body.Rest);
        LetGoOfColliders(set, body);

        for (const Part& part : parts)
        {
            // Another body still has it
            if (const auto owner = set.OwnerOf.find(part.Entity); owner != set.OwnerOf.end())
                m_stale.Add(owner->second);

            set.OwnerOf[part.Entity] = handle;
        }

        const JPH::RefConst<JPH::Shape> shape = MakeShape(parts);
        body.Parts = std::move(parts);

        if (isNew)
        {
            body.World = placed.Where;
            body.Space = body.InTransformUnder;

            body.Jolt = Interface().CreateBody(CreationOf(body, shape));
            if (!body.Jolt)
            {
                LOG_ERROR("[Physics] {} isn't simulated, as there are {} bodies already", NameOf(entity), kMaxBodies);
                Remove(set, handle);
                return nullptr;
            }

            Interface().AddBody(body.Jolt->GetID(), body.IsStatic() ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);

            // What sleeps in it would be missed
            if (body.IsSensor)
                WakeAround(body.Jolt->GetWorldSpaceBounds());
        }
        else
        {
            Adjust(body, shape);
        }

        return &body;
    }

    void PhysicsWorld::Adjust(Body& body, const JPH::Shape* shape)
    {
        const JPH::BodyID id = body.Jolt->GetID();
        const JPH::AABox before = body.Jolt->GetWorldSpaceBounds();

        // First, as the shape of what isn't dynamic can be a mesh
        if (body.Jolt->IsDynamic() && !body.IsDynamic())
            Interface().SetMotionType(id, MotionOf(body), JPH::EActivation::DontActivate);

        Interface().SetShape(id, shape, false, JPH::EActivation::DontActivate);
        Interface().SetObjectLayer(id, LayerOf(body));
        Interface().SetUseManifoldReduction(id, CanMergeContacts(body));

        if (!body.IsStatic())
        {
            Interface().SetMotionType(id, MotionOf(body), JPH::EActivation::DontActivate);
            Interface().SetMotionQuality(id, QualityOf(body));
            body.Jolt->GetMotionProperties()->SetMassProperties(JPH::EAllowedDOFs::All, MassOf(body, *shape));
        }

        // Contacts from before have the old layers and materials
        Interface().InvalidateContactCache(id);

        WakeAround(before);
        WakeAround(body.Jolt->GetWorldSpaceBounds());
    }

    void PhysicsWorld::Remove(BodySet& set, entt::entity entity)
    {
        const auto found = set.Bodies.find(entity);
        if (found == set.Bodies.end())
            return;

        Body& body = found->second;
        std::erase(m_moving, &body);

        LetGoOfColliders(set, body);

        if (body.Jolt)
        {
            const JPH::BodyID id = body.Jolt->GetID();
            const JPH::AABox bounds = body.Jolt->GetWorldSpaceBounds();
            Interface().RemoveBody(id);
            Interface().DestroyBody(id);
            WakeAround(bounds);
        }

        set.Bodies.erase(found);
    }

    void PhysicsWorld::LetGoOfColliders(BodySet& set, const Body& body)
    {
        for (const Part& part : body.Parts)
        {
            // Another body can have it by now
            if (const auto owner = set.OwnerOf.find(part.Entity); owner != set.OwnerOf.end() && owner->second == body.Entity)
                set.OwnerOf.erase(owner);
        }
    }

    std::vector<Part> PhysicsWorld::MakeParts(ConstEntity owner, const Body& body, const glm::mat3& rest)
    {
        std::vector<ConstEntity> shapes;
        if (body.IsStatic())
            shapes.push_back(owner);
        else
            CollectShapes(owner, body.IsSensor, shapes);

        std::vector<Part> parts;
        parts.reserve(shapes.size());

        for (const ConstEntity entity : shapes)
        {
            Part part{ .Entity = entity.GetRaw(), .Local = LocalUpTo(entity, owner.GetRaw()) };

            if (body.IsSensor)
            {
                const auto& trigger = entity.Get<TriggerComponent>();
                part.Form = trigger.Shape;
                part.Layer = m_layers.BitOf(trigger.Layer);
            }
            else
            {
                const auto& collider = entity.Get<ColliderComponent>();
                const PhysicsMaterial* asset = m_assets.Find(collider.Material);
                const PhysicsMaterial material = asset ? *asset : PhysicsMaterial{};

                part.Form = collider.Shape;
                part.Material = collider.Material;
                part.Layer = m_layers.BitOf(collider.Layer);
                part.Friction = material.Friction;
                part.Bounciness = material.Bounciness;
            }

            // Relative to the body's pose, so what is left of the scales above is in it
            const glm::mat4 inBody = glm::mat4(rest) * part.Local;
            const SplitMatrix split = Split(inBody);
            part.Place = { glm::vec3(inBody * glm::vec4(CenterOf(part.Form), 1.0f)), split.Where.Rotation };

            // A trigger's mesh is a hull, which has an inside
            part.Shape = m_shapes.Make(part.Form, split.Scale, body.IsDynamic() || body.IsSensor);

            if (!part.Shape)
            {
                const auto before = std::ranges::find(body.Parts, part.Entity, &Part::Entity);
                if (before == body.Parts.end() || before->Shape.has_value() || before->Shape.error() != part.Shape.error())
                    LOG_ERROR("[Physics] The {} of {} is left out: {}", body.IsSensor ? "trigger" : "collider", NameOf(entity), part.Shape.error());
            }

            parts.push_back(std::move(part));
        }

        std::ranges::stable_partition(parts, HasShape);
        return parts;
    }

    void PhysicsWorld::AddStaleByAssets()
    {
        std::unordered_set<AssetID> changed;
        const auto collect = [&](const auto& changes)
        {
            for (const auto* ids : { &changes.Added, &changes.Changed, &changes.Removed })
                changed.insert(ids->begin(), ids->end());
        };

        collect(m_meshes.Take());
        for (const AssetID mesh : changed)
            m_shapes.Forget(mesh);

        collect(m_materials.Take());
        if (changed.empty())
            return;

        for (const BodySet* set : { &m_solids, &m_sensors })
        {
            for (const auto& [entity, body] : set->Bodies)
            {
                if (std::ranges::any_of(body.Parts, [&](const Part& part) { return changed.contains(part.Form.Mesh) || changed.contains(part.Material); }))
                    m_stale.Add(entity);
            }
        }
    }

    void PhysicsWorld::AddStaleByColliders(const ColliderChanges& colliders, const TriggerChanges& triggers, const BodyChanges& bodies)
    {
        for (const entt::entity gone : bodies.Removed())
            m_stale.Add(gone);

        const auto addBody = [&](ConstEntity entity) { m_stale.Add(entity.GetRaw()); };
        std::ranges::for_each(bodies.Added(), addBody);
        std::ranges::for_each(bodies.Changed(), addBody);

        const auto addShapes = [&](const BodySet& set, const auto& changes)
        {
            for (const entt::entity gone : changes.Removed())
            {
                if (const auto owner = set.OwnerOf.find(gone); owner != set.OwnerOf.end())
                    m_stale.Add(owner->second);
            }

            const auto addOwner = [&](ConstEntity entity)
            {
                if (const ConstEntity owner = OwnerOf(entity, set.IsSensors))
                    m_stale.Add(owner.GetRaw());
            };
            std::ranges::for_each(changes.Added(), addOwner);
            std::ranges::for_each(changes.Changed(), addOwner);
        };
        addShapes(m_solids, colliders);
        addShapes(m_sensors, triggers);
    }

    void PhysicsWorld::AddStaleByMoves(const WorldChanges& moved)
    {
        // Also of those that were switched on or off, or came under another parent
        const auto add = [&](ConstEntity entity)
        {
            const Body* body = Find(entity.GetRaw());
            const Body* sensor = Find(m_sensors, entity.GetRaw());

            // The sensor of a rigid body is remade with that
            if (entity.Has<RigidBodyComponent>() && IsOff(entity) == (body != nullptr))
                m_stale.Add(entity.GetRaw());
            else if (!IsOff(entity) && ((body && HasOtherRest(*body, entity)) || (sensor && sensor->IsStatic() && HasOtherRest(*sensor, entity))))
                m_stale.Add(entity.GetRaw());

            if (entity.Has<ColliderComponent>())
                AddOwner(m_solids, entity);
            if (entity.Has<TriggerComponent>())
                AddOwner(m_sensors, entity);
        };

        std::ranges::for_each(moved.Added(), add);
        std::ranges::for_each(moved.Changed(), add);
    }

    void PhysicsWorld::AddOwner(BodySet& set, ConstEntity shape)
    {
        const ConstEntity owner = OwnerOf(shape, set.IsSensors);
        const auto known = set.OwnerOf.find(shape.GetRaw());

        if (known != set.OwnerOf.end() && owner && known->second == owner.GetRaw())
        {
            const Body& body = set.Bodies.at(owner.GetRaw());
            const auto part = std::ranges::find(body.Parts, shape.GetRaw(), &Part::Entity);
            if (part->Local != LocalUpTo(shape, owner.GetRaw()))
                m_stale.Add(owner.GetRaw());
            return;
        }

        if (known != set.OwnerOf.end())
            m_stale.Add(known->second);
        if (owner)
            m_stale.Add(owner.GetRaw());
    }

    void Push::AddAt(const glm::vec3& push, const glm::vec3& fromOrigin)
    {
        Linear += push;
        AtPoints += push;
        Turn += glm::cross(fromOrigin, push);
    }

    const Asked* PhysicsWorld::AskedOf(ConstEntity entity) const
    {
        const RigidBodyComponent* settings = IsOff(entity) ? nullptr : entity.TryGet<RigidBodyComponent>();
        const auto asked = m_asked.find(entity.GetRaw());
        return settings && !settings->Kinematic && asked != m_asked.end() ? &asked->second : nullptr;
    }

    glm::vec3 PhysicsWorld::VelocityOf(ConstEntity entity) const
    {
        const Body* body = FindRigidBody(entity);
        const glm::vec3 velocity = body ? FromJolt(body->Jolt->GetLinearVelocity()) : glm::vec3(0.0f);

        const Asked* asked = AskedOf(entity);
        return asked ? asked->Velocity.value_or(velocity) + asked->Impulse.Linear / std::max(entity.Get<RigidBodyComponent>().Mass, kLeastMass) : velocity;
    }

    glm::vec3 PhysicsWorld::AngularVelocityOf(ConstEntity entity) const
    {
        const Body* body = FindRigidBody(entity);
        const glm::vec3 velocity = body ? FromJolt(body->Jolt->GetAngularVelocity()) : glm::vec3(0.0f);

        const Asked* asked = AskedOf(entity);
        if (!asked)
            return velocity;

        // What an impulse does to it follows from the shapes, which one that isn't dynamic yet gets in the step
        const glm::vec3 set = asked->AngularVelocity.value_or(velocity);
        return body && body->IsDynamic() ? set + TurnedBy(*body, asked->Impulse) : set;
    }

    void PhysicsWorld::Place(Entity entity, const std::optional<glm::vec3>& position, const std::optional<glm::quat>& rotation)
    {
        const SplitMatrix now = Split(entity.Get<WorldTransformComponent>().Matrix);
        const Pose world{ position.value_or(now.Where.Position), glm::normalize(rotation.value_or(now.Where.Rotation)) };
        const Pose local = LocalOf(world, now.Rest, ParentWorldOf(entity), entity.Get<TransformComponent>());
        const Placed exact = ExactOf(entity);
        const Placed drawn = PlacedOf(entity);

        // What isn't given goes on
        const auto put = [&](Pose& pose, const Pose& there)
        {
            if (position)
                pose.Position = there.Position;
            if (rotation)
                pose.Rotation = there.Rotation;
        };

        entity.Patch<TransformComponent>([&](TransformComponent& transform)
        {
            Pose pose{ transform.Position, transform.Rotation };
            put(pose, local);
            transform.Position = pose.Position;
            transform.Rotation = pose.Rotation;
        });

        if (Body* body = Find(entity.GetRaw()); body && !body->IsStatic())
        {
            // A kinematic one that is only turned does that in the step, and pushes
            const bool isAtOnce = position || body->IsDynamic();
            if (isAtOnce)
                WakeAround(body->Jolt->GetWorldSpaceBounds());

            // It is exactly there, wherever a parent that moves is drawn, so it isn't on a way under that until the next step
            if (position && body->Space != entt::null)
                StandInWorld(*body);

            // Both ends, so nothing is drawn on a way there
            const Pose& inSpace = body->Space == entt::null ? world : local;
            put(body->From, inSpace);
            put(body->To, inSpace);
            put(body->InTransform, local);
            put(body->World, world);

            // Turned under an uneven scale it has another shear, and its shapes follow in the next step
            if (const glm::mat3 rest = PlacedOf(entity).Rest; rotation && !IsSameRest(rest, body->Rest))
            {
                body->Rest = rest;
                m_stale.Add(body->Entity);
            }

            if (isAtOnce)
                PutInJolt(*body, JPH::EActivation::Activate);

            AddMoving(*body);
        }

        PlaceUnder(entity, { .Exact = MovementBetween(exact, ExactOf(entity)), .Back = MovementBetween(PlacedOf(entity), drawn), .IsJump = position.has_value() });
    }

    Placed PhysicsWorld::ExactOf(ConstEntity entity)
    {
        if (const Body* body = Find(entity.GetRaw()); body && !body->IsStatic())
            return { body->World, body->Rest };

        const ConstEntity parent = ParentOf(entity);
        const glm::mat4 local = entity.Get<TransformComponent>().GetLocalMatrix();
        const SplitMatrix split = Split(parent ? ExactOf(parent).Matrix() * local : local);
        return { split.Where, split.Rest };
    }

    void PhysicsWorld::PlaceUnder(Entity entity, const Movement& movement)
    {
        SceneEntities& entities = *entity.GetEntities();
        for (const entt::entity handle : entity.Get<RelationshipComponent>().Children)
        {
            const Entity child = entities.GetEntity(handle);
            Body* body = Find(handle);

            // By what the component says now, as the kind counts from the next step on
            if (FindRigidBody(child) && !child.Get<RigidBodyComponent>().Kinematic)
            {
                if (body->Space != entt::null)
                    StandInWorld(*body);

                const Placed there = Moved(PlacedOf(child), movement.Back);
                PutInTransform(child, *body, LocalOf(there.Where, there.Rest, ParentWorldOf(child), child.Get<TransformComponent>()));
                continue;
            }

            if (body && !body->IsStatic())
                TakeAlong(*body, child, movement);

            PlaceUnder(child, movement);
        }
    }

    void PhysicsWorld::TakeAlong(Body& body, ConstEntity entity, const Movement& movement)
    {
        if (movement.IsJump)
        {
            // Not to World, as under a parent moved by physics Jolt has it a step behind, which is its speed in the next step
            const Pose inJolt{ FromJolt(body.Jolt->GetPosition()), FromJolt(body.Jolt->GetRotation()) };
            const Pose there = Moved({ inJolt, body.Rest }, movement.Exact).Where;

            WakeAround(body.Jolt->GetWorldSpaceBounds());
            Interface().SetPositionAndRotation(body.Jolt->GetID(), ToJolt(there.Position), ToJolt(there.Rotation), JPH::EActivation::Activate);
        }

        body.World = Moved({ body.World, body.Rest }, movement.Exact).Where;

        // The way it is on goes along only if it is measured from its parent
        if (body.Space != ParentOf(entity).GetRaw())
            StandInWorld(body);

        AddMoving(body);
    }

    void PhysicsWorld::StandInWorld(Body& body)
    {
        body.Space = entt::null;
        body.From = body.To = body.World;
        PutInJolt(body, JPH::EActivation::Activate); // under a parent moved by physics Jolt has it a step behind, and it may be let go now
    }

    std::vector<ContactEvent> PhysicsWorld::Step(SceneEntities& entities, const ColliderChanges& colliders, const TriggerChanges& triggers,
                                                 const BodyChanges& bodies, const WorldChanges& moved, float seconds)
    {
        m_entities = &entities;
        RefreshStale(entities, colliders, triggers, bodies, moved);
        TakeAll(entities, moved, seconds);
        PushAll(entities, seconds);
        PlaceSensors(entities);
        UpdateJolt(seconds);
        SweepFast();

        const auto find = [this](const ContactTracker::BodyKey& key) { return Find(key.IsSolid ? m_solids : m_sensors, key.Entity); };
        std::vector<ContactEvent> events = m_contacts.Finish(entities, find);

        // Where the bodies are now, for the queries
        PlaceSensors(entities);

        WritePoses(entities, moved, 1.0f);

        std::erase_if(m_moving, [](Body* body)
        {
            body->Moving = body->Jolt->IsActive() || body->From != body->To;
            return !body->Moving;
        });

        return events;
    }

    void PhysicsWorld::RefreshStale(const SceneEntities& entities, const ColliderChanges& colliders, const TriggerChanges& triggers,
                                    const BodyChanges& bodies, const WorldChanges& moved)
    {
        AddStaleByAssets();
        AddStaleByColliders(colliders, triggers, bodies);
        AddStaleByMoves(moved);

        // By index, as a refresh can add others
        for (std::size_t index = 0; index < m_stale.InOrder().size(); ++index)
        {
            if (Body* body = Refresh(entities, m_stale.InOrder()[index]))
                AddMoving(*body);
        }
        m_stale.Clear();
    }

    void PhysicsWorld::TakeAll(const SceneEntities& entities, const WorldChanges& moved, float seconds)
    {
        const auto add = [&](ConstEntity entity)
        {
            if (Body* body = Find(entity.GetRaw()))
                AddMoving(*body);
        };
        std::ranges::for_each(moved.Added(), add);
        std::ranges::for_each(moved.Changed(), add);

        for (Body* body : m_moving)
            Take(*body, entities.GetEntity(body->Entity), seconds);

        // A sensor that stands still is only looked at when something moved it, as a solid one is
        const auto takeSensor = [&](ConstEntity entity)
        {
            if (Body* sensor = Find(m_sensors, entity.GetRaw()); sensor && sensor->IsStatic())
                Take(*sensor, entity, seconds);
        };
        std::ranges::for_each(moved.Added(), takeSensor);
        std::ranges::for_each(moved.Changed(), takeSensor);
    }

    void PhysicsWorld::Take(Body& body, ConstEntity entity, float seconds)
    {
        if (body.IsDynamic())
        {
            // The game had it until now. It goes on from the last step, and not from where the game was about to move it.
            if (body.Space != entt::null)
                StandInWorld(body);

            body.From = body.To = body.World;
            return;
        }

        const Pose world = PlacedOf(entity).Where;
        if (body.IsStatic())
        {
            if (world == body.World)
                return;

            const JPH::AABox before = body.Jolt->GetWorldSpaceBounds();
            body.World = world;
            PutInJolt(body, JPH::EActivation::DontActivate);
            // Jolt doesn't look from what stands still, so what is on it, in it or around it has to be awake
            WakeAround(before);
            WakeAround(body.Jolt->GetWorldSpaceBounds());
            return;
        }

        const Pose local = LocalPoseOf(entity);
        const entt::entity parent = ParentOf(entity).GetRaw();

        // Before BeforePhysics its Transform was exactly where it was after the last step. Under another parent that says nothing.
        body.From = body.InTransformUnder == parent ? body.InTransform : local;
        body.To = body.InTransform = local;
        body.Space = body.InTransformUnder = parent;
        body.World = world;
        MoveInJolt(body, seconds);
    }

    void PhysicsWorld::MoveInJolt(const Body& body, float seconds)
    {
        const JPH::BodyID id = body.Jolt->GetID();
        if (IsThereInJolt(body))
        {
            // Without the rounding that a movement to the same place can have
            Interface().SetLinearAndAngularVelocity(id, JPH::Vec3::sZero(), JPH::Vec3::sZero());
            return;
        }

        Interface().ActivateBody(id); // MoveKinematic leaves one asleep that starts very slowly
        Interface().MoveKinematic(id, ToJolt(body.World.Position), ToJolt(body.World.Rotation), seconds);
    }

    void PhysicsWorld::PushAll(const SceneEntities& entities, float seconds)
    {
        for (const auto& [handle, asked] : std::exchange(m_asked, {}))
        {
            const ConstEntity entity = entities.GetEntity(handle);
            const Body* body = FindRigidBody(entity);
            if (!body || !body->IsDynamic())
            {
                if (!IsOff(entity))
                    LOG_ERROR("[Physics] {} isn't moved by physics, so it can't be pushed or given a velocity", NameOf(entity));
                continue;
            }

            const JPH::Body& jolt = *body->Jolt;
            Push push = asked.Impulse;
            push.Linear += asked.Force.Linear * seconds;
            push.Turn += asked.Force.Turn * seconds;
            push.AtPoints += asked.Force.AtPoints * seconds;

            const glm::vec3 velocity = asked.Velocity.value_or(FromJolt(jolt.GetLinearVelocity()));
            const glm::vec3 angular = asked.AngularVelocity.value_or(FromJolt(jolt.GetAngularVelocity()));
            Interface().SetLinearAndAngularVelocity(jolt.GetID(), ToJolt(velocity + push.Linear * jolt.GetMotionProperties()->GetInverseMass()),
                                                    ToJolt(angular + TurnedBy(*body, push)));
        }
    }

    void PhysicsWorld::UpdateJolt(float seconds)
    {
        if (!std::exchange(m_hasStepped, true))
            m_system.OptimizeBroadPhase();

        // One that fell asleep in the step moved in it too
        JPH::BodyIDVector active;
        m_system.GetActiveBodies(JPH::EBodyType::RigidBody, active);

        const JPH::EPhysicsUpdateError error = m_system.Update(seconds, 1, &m_memory, &m_jobs);
        if (error != m_lastError && error != JPH::EPhysicsUpdateError::None)
            LOG_ERROR("[Physics] More bodies touch than there is room for (Jolt's error {}), so some pass through each other", static_cast<JPH::uint32>(error));
        m_lastError = error;

        ReadBack(active);
        m_system.GetActiveBodies(JPH::EBodyType::RigidBody, active);
        ReadBack(active);

        // Exactly there, as a velocity only gets it close. One that is there already is left alone, as putting it there keeps it awake.
        for (const Body* body : m_moving)
        {
            if (body->IsKinematic() && !IsThereInJolt(*body))
                PutInJolt(*body, JPH::EActivation::DontActivate);
        }
    }

    void PhysicsWorld::PlaceSensors(const SceneEntities& entities)
    {
        for (auto& [handle, sensor] : m_sensors.Bodies)
        {
            if (sensor.IsStatic())
                continue;

            // A dynamic body's Transform may show another place by now, and its own pose says where it is
            const Body* owner = Find(handle);
            const Pose world = owner && !owner->IsStatic() ? owner->World : PlacedOf(entities.GetEntity(handle)).Where;
            if (world == sensor.World)
                continue;

            sensor.World = world;
            PutInJolt(sensor, JPH::EActivation::Activate);
        }
    }

    void PhysicsWorld::ReadBack(const JPH::BodyIDVector& active)
    {
        for (const JPH::BodyID id : active)
        {
            Body& body = BodyOf(*m_system.GetBodyLockInterfaceNoLock().TryGetBody(id));
            if (!body.IsDynamic())
                continue;

            body.To = body.World = { FromJolt(body.Jolt->GetPosition()), glm::normalize(FromJolt(body.Jolt->GetRotation())) };
            AddMoving(body);
        }
    }

    void PhysicsWorld::AddMoving(Body& body)
    {
        if (!std::exchange(body.Moving, true))
            m_moving.push_back(&body);
    }

    void PhysicsWorld::PutInJolt(const Body& body, JPH::EActivation activation)
    {
        Interface().SetPositionAndRotation(body.Jolt->GetID(), ToJolt(body.World.Position), ToJolt(body.World.Rotation), activation);
    }

    void PhysicsWorld::WritePoses(SceneEntities& entities, const WorldChanges& moved, float fraction)
    {
        for (Body* body : m_moving)
            WritePose(entities, *body, fraction);

        const auto write = [&](ConstEntity entity)
        {
            if (Body* body = Find(entity.GetRaw()); body && !body->Moving)
                WritePose(entities, *body, fraction);
        };
        std::ranges::for_each(moved.Added(), write);
        std::ranges::for_each(moved.Changed(), write);
    }

    void PhysicsWorld::WritePose(SceneEntities& entities, Body& body, float fraction)
    {
        // Also one that was switched off or lost its rigid body: it leaves in the next step, from its exact place
        const Entity entity = entities.GetEntity(body.Entity);
        if (!entity || body.IsStatic())
            return;

        const bool isExact = fraction == 1.0f;
        const auto& transform = entity.Get<TransformComponent>();
        const Pose before{ transform.Position, transform.Rotation };
        const entt::entity parent = ParentOf(entity).GetRaw();

        // Under a new parent it is the scene that wrote it
        if (before != body.InTransform && parent == body.InTransformUnder && !std::exchange(body.WasReported, true))
            LOG_ERROR("[Physics] Something wrote the Transform of {} while physics moves it. A dynamic body is moved through Physics, and a kinematic one in BeforePhysics.", NameOf(entity));

        // Another parent since the step: it stays where it was in the world, wherever that is drawn, until the step takes it from there
        if (isExact && body.Space != entt::null && body.Space != parent)
            StandInWorld(body);

        Pose pose = Blend(body.From, body.To, fraction);
        if (body.Space == entt::null)
            pose = LocalOf(pose, body.Rest, ParentWorldOf(entity), transform);
        else if (body.Space != parent) // put under another one since the step, which left it where it was drawn
            pose = before;

        PutInTransform(entity, body, pose);
        if (pose != before)
            WritePosesUnder(entities, entity, fraction);

        if (isExact && body.IsKinematic())
            body.World = PlacedOf(entity).Where;
    }

    void PhysicsWorld::PutInTransform(Entity entity, Body& body, const Pose& local)
    {
        body.InTransform = local;
        body.InTransformUnder = ParentOf(entity).GetRaw();
        if (LocalPoseOf(entity) == local)
            return;

        entity.Patch<TransformComponent>([&](TransformComponent& written)
        {
            written.Position = local.Position;
            written.Rotation = local.Rotation;
        });
    }

    void PhysicsWorld::WritePosesUnder(SceneEntities& entities, ConstEntity entity, float fraction)
    {
        for (const entt::entity handle : entity.Get<RelationshipComponent>().Children)
        {
            const ConstEntity child = entities.GetEntity(handle);
            Body* body = Find(handle);

            // One that isn't measured from its parent stays where it is, and what is under it does too
            if (body && body->Space == entt::null)
            {
                WritePose(entities, *body, fraction);
                continue;
            }

            if (fraction == 1.0f && body && body->IsKinematic() && body->Space == entity.GetRaw())
                body->World = PlacedOf(child).Where;
            WritePosesUnder(entities, child, fraction);
        }
    }

    void PhysicsWorld::WakeAround(JPH::AABox bounds)
    {
        // Shapes touch a little before they do
        bounds.ExpandBy(JPH::Vec3::sReplicate(2.0f * m_system.GetPhysicsSettings().mSpeculativeContactDistance));
        Interface().ActivateBodiesInAABox(bounds, {}, {});
    }
}
