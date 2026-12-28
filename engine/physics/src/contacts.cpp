#include "contacts.hpp"

#include <algorithm>
#include <utility>

#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/EstimateCollisionResponse.h>

#include "jolt_convert.hpp"

namespace crimson
{
    static JPH::Vec3 VelocityAt(const JPH::Body& body, JPH::RVec3Arg point)
    {
        return body.IsStatic() ? JPH::Vec3::sZero() : body.GetPointVelocity(point);
    }

    ContactTracker::BodyKey ContactTracker::KeyOf(const JPH::Body& body)
    {
        return { !body.IsSensor(), BodyOf(body).Entity };
    }

    bool ContactTracker::IsSwapped(const JPH::Body& body1, const JPH::Body& body2)
    {
        return KeyOf(body2) < KeyOf(body1);
    }

    ContactTracker::ColliderPair ContactTracker::PairOf(const JPH::Body& body1, const JPH::SubShapeID& subShape1,
                                                        const JPH::Body& body2, const JPH::SubShapeID& subShape2)
    {
        const entt::entity first = PartOf(body1, subShape1).Entity;
        const entt::entity second = PartOf(body2, subShape2).Entity;

        if (IsSwapped(body1, body2))
            return { { KeyOf(body2), KeyOf(body1) }, second, first };

        return { { KeyOf(body1), KeyOf(body2) }, first, second };
    }

    JPH::ValidateResult ContactTracker::OnContactValidate(const JPH::Body& body1, const JPH::Body& body2, JPH::RVec3Arg baseOffset,
                                                          const JPH::CollideShapeResult& result)
    {
        const JPH::RVec3 point = baseOffset + 0.5f * (result.mContactPointOn1 + result.mContactPointOn2);
        const JPH::Vec3 normal = result.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero()); // from the first to the second
        const float speed = std::max(0.0f, (VelocityAt(body1, point) - VelocityAt(body2, point)).Dot(normal));

        const bool swapped = IsSwapped(body1, body2);
        Touch touch{ .MaterialA = PartOf(body1, result.mSubShapeID1).Material,
                     .MaterialB = PartOf(body2, result.mSubShapeID2).Material,
                     .Point = FromJolt(point), .Normal = FromJolt(swapped ? -normal : normal), .Speed = speed };
        if (swapped)
            std::swap(touch.MaterialA, touch.MaterialB);

        const ColliderPair pair = PairOf(body1, result.mSubShapeID1, body2, result.mSubShapeID2);

        const std::scoped_lock lock(m_mutex);

        // A mesh is hit by each of its triangles
        const auto [found, isNew] = m_found.try_emplace(pair, touch);
        if (!isNew && touch.Speed > found->second.Speed)
            found->second = touch;

        // Each one, as Jolt puts several into one manifold, which only says one of them
        return JPH::ValidateResult::AcceptContact;
    }

    void ContactTracker::OnContactAdded(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold,
                                        JPH::ContactSettings& settings)
    {
        Note(body1, body2, manifold);
        if (settings.mIsSensor)
            return;

        JPH::CollisionEstimationResult estimate;
        JPH::EstimateCollisionResponse(body1, body2, manifold, estimate, settings);

        float impulse = 0.0f;
        for (const float atPoint : estimate.mContactImpulse)
            impulse += atPoint;

        const BodyPair bodies = PairOf(body1, manifold.mSubShapeID1, body2, manifold.mSubShapeID2).Bodies;

        const std::scoped_lock lock(m_mutex);
        m_impulses[bodies] += impulse;
    }

    void ContactTracker::OnContactPersisted(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold,
                                            JPH::ContactSettings&)
    {
        Note(body1, body2, manifold);
    }

    void ContactTracker::Note(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold)
    {
        const ColliderPair pair = PairOf(body1, manifold.mSubShapeID1, body2, manifold.mSubShapeID2);

        const std::scoped_lock lock(m_mutex);
        if (!m_found.contains(pair))
            m_carried.insert(pair.Bodies);
    }

    void ContactTracker::Crossed(float fraction, entt::entity area, entt::entity trigger, entt::entity body, const Part& collider)
    {
        m_crossed.push_back({ fraction, { { { false, area }, { true, body } }, trigger, collider.Entity }, { .MaterialB = collider.Material } });
    }

    bool ContactTracker::IsStillTouching(const ColliderPair& pair, const FindBody& find) const
    {
        const Body* a = find(pair.Bodies.A);
        const Body* b = find(pair.Bodies.B);
        const auto has = [](const Body* body, entt::entity collider)
        {
            return body && std::ranges::contains(body->Parts, collider, &Part::Entity);
        };

        if (!has(a, pair.ColliderA) || !has(b, pair.ColliderB))
            return false;

        // Jolt doesn't look for the contacts of bodies that sleep
        return m_carried.contains(pair.Bodies) || (!a->Jolt->IsActive() && !b->Jolt->IsActive());
    }

    void ContactTracker::Finish(const SceneEntities& entities, const FindBody& find, ContactEvents& events)
    {
        for (const auto& [pair, touch] : m_touching)
        {
            if (!m_found.contains(pair) && IsStillTouching(pair, find))
                m_found.emplace(pair, touch);
        }

        // An entity that is gone by now makes a handle that says so
        const auto side = [&](entt::entity body, entt::entity collider, PhysicsMaterialID material)
        {
            return TouchSide{ entities.GetEntity(body), entities.GetEntity(collider), material };
        };
        const auto sideA = [&](const ColliderPair& pair, const Touch& touch) { return side(pair.Bodies.A.Entity, pair.ColliderA, touch.MaterialA); };
        const auto sideB = [&](const ColliderPair& pair, const Touch& touch) { return side(pair.Bodies.B.Entity, pair.ColliderB, touch.MaterialB); };

        // Per pair of colliders
        const auto addContact = [&](TouchPhase phase, const ColliderPair& pair, const Touch& touch)
        {
            if (!pair.Bodies.A.IsSolid)
            {
                events.TriggerContacts.push_back({ .Phase = phase, .Area = sideA(pair, touch), .Other = sideB(pair, touch) });
                return;
            }

            CollisionContact contact{ .Phase = phase, .A = sideA(pair, touch), .B = sideB(pair, touch) };
            if (phase == TouchPhase::Enter)
            {
                contact.Point = touch.Point;
                contact.Normal = touch.Normal;
                contact.Speed = touch.Speed;
            }

            events.CollisionContacts.push_back(contact);
        };

        // Per pair of bodies
        const auto addPair = [&](TouchPhase phase, const ColliderPair& pair, const Touch& touch)
        {
            if (!pair.Bodies.A.IsSolid)
            {
                events.Triggers.push_back({ .Phase = phase, .Area = sideA(pair, touch), .Other = sideB(pair, touch) });
                return;
            }

            Collision collision{ .Phase = phase, .A = sideA(pair, touch), .B = sideB(pair, touch) };
            if (phase == TouchPhase::Enter)
            {
                const auto impulse = m_impulses.find(pair.Bodies);
                collision.Point = touch.Point;
                collision.Normal = touch.Normal;
                collision.Speed = touch.Speed;
                collision.Impulse = impulse != m_impulses.end() ? impulse->second : 0.0f;
            }

            events.Collisions.push_back(collision);
        };

        // Each pair of bodies once, with its pair of colliders that is the fastest
        const auto byBodies = [](const Touches& touches)
        {
            std::map<BodyPair, const Touches::value_type*> found;
            for (const Touches::value_type& entry : touches)
            {
                const auto [kept, isNew] = found.try_emplace(entry.first.Bodies, &entry);
                if (!isNew && entry.second.Speed > kept->second->second.Speed)
                    kept->second = &entry;
            }

            return found;
        };

        const auto before = byBodies(m_touching);
        const auto now = byBodies(m_found);

        // What ended first, and then what began
        for (const auto& [pair, touch] : m_touching)
        {
            if (!m_found.contains(pair))
                addContact(TouchPhase::Exit, pair, touch);
        }

        for (const auto& [pair, touch] : m_found)
        {
            if (!m_touching.contains(pair))
                addContact(TouchPhase::Enter, pair, touch);
        }

        for (const auto& [bodies, entry] : before)
        {
            if (!now.contains(bodies))
                addPair(TouchPhase::Exit, entry->first, entry->second);
        }

        for (const auto& [bodies, entry] : now)
        {
            if (!before.contains(bodies))
                addPair(TouchPhase::Enter, entry->first, entry->second);
        }

        // What was gone through, in the order it was reached, unless the two touched anyway
        std::ranges::sort(m_crossed, {}, [](const Crossing& crossing) { return std::pair(crossing.Fraction, crossing.Pair); });

        std::set<BodyPair> passed;
        for (const Crossing& crossing : m_crossed)
        {
            if (m_found.contains(crossing.Pair) || m_touching.contains(crossing.Pair))
                continue;

            addContact(TouchPhase::Enter, crossing.Pair, crossing.What);
            addContact(TouchPhase::Exit, crossing.Pair, crossing.What);

            const BodyPair& bodies = crossing.Pair.Bodies;
            if (!before.contains(bodies) && !now.contains(bodies) && passed.insert(bodies).second)
            {
                addPair(TouchPhase::Enter, crossing.Pair, crossing.What);
                addPair(TouchPhase::Exit, crossing.Pair, crossing.What);
            }
        }

        m_touching = std::move(m_found);
        m_found.clear();
        m_carried.clear();
        m_impulses.clear();
        m_crossed.clear();
    }
}
