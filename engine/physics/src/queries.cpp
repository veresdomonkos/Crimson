#include "physics_world.hpp"

#include <algorithm>
#include <utility>

#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLockInterface.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/ShapeFilter.h>

#include "jolt_convert.hpp"

namespace crimson
{
    namespace
    {
        // Which colliders a query finds: Jolt asks for each body, and then for the shapes in it
        class QueryShapes final : public JPH::BodyFilter, public JPH::ShapeFilter
        {
        public:
            QueryShapes(const JPH::PhysicsSystem& system, const SceneEntities& entities, const QueryFilter& filter, uint32_t layers)
                : m_system(system), m_entities(entities), m_filter(filter), m_layers(layers) {}

            bool ShouldCollideLocked(const JPH::Body& body) const override
            {
                const Body& found = BodyOf(body);

                // A rigid body without a collider of its own has no part to ask about
                if (body.GetShape()->GetSubType() == JPH::EShapeSubType::Empty)
                    return false;

                if (body.IsSensor() && !m_filter.Triggers)
                    return false;

                const ConstEntity owner = m_entities.GetEntity(found.Entity);
                return !IsOff(owner) && std::ranges::find(m_filter.Ignore, owner) == m_filter.Ignore.end();
            }

            // Of a ray
            bool ShouldCollide(const JPH::Shape* shape, const JPH::SubShapeID& subShape) const override
            {
                const JPH::Body& body = *m_system.GetBodyLockInterfaceNoLock().TryGetBody(mBodyID2);

                // The compound of a body is asked for before the colliders in it
                if (shape == body.GetShape() && shape->GetSubType() == JPH::EShapeSubType::StaticCompound)
                    return true;

                const Part& part = PartOf(body, subShape);
                return (part.Layer & m_layers) && !IsOff(m_entities.GetEntity(part.Entity));
            }

            // Of a shape
            bool ShouldCollide(const JPH::Shape*, const JPH::SubShapeID&, const JPH::Shape* shape, const JPH::SubShapeID& subShape) const override
            {
                return ShouldCollide(shape, subShape);
            }
        private:
            const JPH::PhysicsSystem& m_system;
            const SceneEntities& m_entities;
            const QueryFilter& m_filter;
            uint32_t m_layers;
        };
    }

    uint32_t PhysicsWorld::BitsOf(const std::vector<CollisionLayerID>& layers)
    {
        uint32_t bits = layers.empty() ? ~0u : 0u;
        for (const CollisionLayerID layer : layers)
            bits |= m_layers.BitOf(layer);

        return bits;
    }

    PhysicsHit PhysicsWorld::HitOf(JPH::BodyID id, const JPH::SubShapeID& subShape, const glm::vec3& point, const glm::vec3& normal, float distance) const
    {
        const JPH::Body& body = *m_system.GetBodyLockInterfaceNoLock().TryGetBody(id);
        const Part& part = PartOf(body, subShape);

        return { .Body = m_entities->GetEntity(BodyOf(body).Entity), .Collider = m_entities->GetEntity(part.Entity),
                 .Point = point, .Normal = normal, .Distance = distance, .Material = part.Collider.Material };
    }

    std::optional<PhysicsHit> PhysicsWorld::Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance, const QueryFilter& filter)
    {
        const float length = glm::length(direction);
        if (!m_entities || length == 0.0f || distance <= 0.0f)
            return {};

        const glm::vec3 way = direction / length;
        const QueryShapes shapes(m_system, *m_entities, filter, BitsOf(filter.Layers));
        const JPH::RRayCast ray{ ToJolt(origin), ToJolt(way * distance) };

        JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> collector;
        m_system.GetNarrowPhaseQueryNoLock().CastRay(ray, JPH::RayCastSettings(), collector, {}, {}, shapes, shapes);
        if (!collector.HadHit())
            return {};

        const JPH::RayCastResult& hit = collector.mHit;
        const JPH::Vec3 point = ray.GetPointOnRay(hit.mFraction);

        // One that starts inside hits at once, where there is no surface to say a normal
        const JPH::Body& body = *m_system.GetBodyLockInterfaceNoLock().TryGetBody(hit.mBodyID);
        const glm::vec3 normal = hit.mFraction > 0.0f ? FromJolt(body.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, point)) : -way;

        return HitOf(hit.mBodyID, hit.mSubShapeID2, FromJolt(point), normal, hit.mFraction * distance);
    }

    std::optional<PhysicsHit> PhysicsWorld::Cast(const JPH::Shape& shape, const Pose& from, const glm::vec3& direction, float distance, const QueryFilter& filter)
    {
        const float length = glm::length(direction);
        if (!m_entities || length == 0.0f || distance <= 0.0f)
            return {};

        const glm::vec3 way = direction / length;
        const QueryShapes shapes(m_system, *m_entities, filter, BitsOf(filter.Layers));
        const JPH::RShapeCast cast = JPH::RShapeCast::sFromWorldTransform(&shape, JPH::Vec3::sOne(),
            JPH::RMat44::sRotationTranslation(ToJolt(from.Rotation), ToJolt(from.Position)), ToJolt(way * distance));

        JPH::ShapeCastSettings settings;
        settings.mReturnDeepestPoint = true; // for the normal of what it starts in

        JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
        m_system.GetNarrowPhaseQueryNoLock().CastShape(cast, settings, ToJolt(from.Position), collector, {}, {}, shapes, shapes);
        if (!collector.HadHit())
            return {};

        const JPH::ShapeCastResult& hit = collector.mHit;
        const glm::vec3 axis = FromJolt(hit.mPenetrationAxis); // the way out for what was hit
        const glm::vec3 normal = glm::length(axis) > 0.0f ? -glm::normalize(axis) : -way;

        return HitOf(hit.mBodyID2, hit.mSubShapeID2, from.Position + FromJolt(hit.mContactPointOn2), normal, hit.mFraction * distance);
    }

    std::optional<PhysicsHit> PhysicsWorld::SphereCast(const glm::vec3& origin, float radius, const glm::vec3& direction, float distance, const QueryFilter& filter)
    {
        if (radius <= 0.0f)
            return {};

        const JPH::Ref<JPH::Shape> sphere = new JPH::SphereShape(radius);
        return Cast(*sphere, { origin }, direction, distance, filter);
    }

    std::optional<PhysicsHit> PhysicsWorld::BoxCast(const glm::vec3& origin, const glm::vec3& halfExtents, const glm::quat& rotation,
                                                    const glm::vec3& direction, float distance, const QueryFilter& filter)
    {
        if (std::min({ halfExtents.x, halfExtents.y, halfExtents.z }) <= 0.0f)
            return {};

        const JPH::Ref<JPH::Shape> box = new JPH::BoxShape(ToJolt(halfExtents), 0.0f);
        return Cast(*box, { origin, glm::normalize(rotation) }, direction, distance, filter);
    }

    std::vector<PhysicsOverlap> PhysicsWorld::Overlap(const JPH::Shape& shape, const Pose& at, const QueryFilter& filter)
    {
        std::vector<PhysicsOverlap> found;
        if (!m_entities)
            return found;

        const QueryShapes shapes(m_system, *m_entities, filter, BitsOf(filter.Layers));
        const JPH::RMat44 transform = JPH::RMat44::sRotationTranslation(ToJolt(at.Rotation), ToJolt(at.Position));

        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
        m_system.GetNarrowPhaseQueryNoLock().CollideShape(&shape, JPH::Vec3::sOne(), transform, JPH::CollideShapeSettings(),
                                                          ToJolt(at.Position), collector, {}, {}, shapes, shapes);

        for (const JPH::CollideShapeResult& hit : collector.mHits)
        {
            const JPH::Body& body = *m_system.GetBodyLockInterfaceNoLock().TryGetBody(hit.mBodyID2);
            const Part& part = PartOf(body, hit.mSubShapeID2);
            found.push_back({ m_entities->GetEntity(BodyOf(body).Entity), m_entities->GetEntity(part.Entity) });
        }

        // Each collider once, also a mesh that is hit by several of its triangles, and in an order that is always the same
        const auto keyOf = [](const PhysicsOverlap& overlap) { return std::pair(overlap.Body.GetRaw(), overlap.Collider.GetRaw()); };
        std::ranges::sort(found, {}, keyOf);
        const auto again = std::ranges::unique(found, {}, keyOf);
        found.erase(again.begin(), again.end());
        return found;
    }

    std::vector<PhysicsOverlap> PhysicsWorld::OverlapSphere(const glm::vec3& center, float radius, const QueryFilter& filter)
    {
        if (radius <= 0.0f)
            return {};

        const JPH::Ref<JPH::Shape> sphere = new JPH::SphereShape(radius);
        return Overlap(*sphere, { center }, filter);
    }

    std::vector<PhysicsOverlap> PhysicsWorld::OverlapBox(const glm::vec3& center, const glm::vec3& halfExtents, const glm::quat& rotation,
                                                         const QueryFilter& filter)
    {
        if (std::min({ halfExtents.x, halfExtents.y, halfExtents.z }) <= 0.0f)
            return {};

        const JPH::Ref<JPH::Shape> box = new JPH::BoxShape(ToJolt(halfExtents), 0.0f);
        return Overlap(*box, { center, glm::normalize(rotation) }, filter);
    }
}
