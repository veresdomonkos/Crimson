#pragma once
#include <Jolt/Jolt.h>

#include <compare>
#include <functional>
#include <map>
#include <mutex>
#include <set>

#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <entt/entity/entity.hpp>
#include <glm/glm.hpp>

#include "body.hpp"
#include "crimson/physics/physics.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    // Works out what began and ended to touch, by the difference between the pairs of colliders that touch after one step and after
    // the next. Not by Jolt's removed contacts, as Jolt removes those of bodies that fall asleep too.
    //
    // Jolt calls it on its threads, where it only reads the bodies.
    class ContactTracker final : public JPH::ContactListener
    {
    public:
        // Null for an entity that has no body any more
        using FindBody = std::function<const Body*(entt::entity entity)>;

        JPH::ValidateResult OnContactValidate(const JPH::Body& body1, const JPH::Body& body2, JPH::RVec3Arg baseOffset,
                                              const JPH::CollideShapeResult& result) override;
        void OnContactAdded(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold,
                            JPH::ContactSettings& settings) override;
        void OnContactPersisted(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold,
                                JPH::ContactSettings& settings) override;

        // After a step: adds what it began and ended
        void Finish(const SceneEntities& entities, const FindBody& find, ContactEvents& events);
    private:
        // Of two bodies by their entities, A the lower one
        struct BodyPair
        {
            entt::entity A, B;

            auto operator<=>(const BodyPair&) const = default;
        };

        struct ColliderPair
        {
            BodyPair Bodies;
            entt::entity ColliderA, ColliderB;

            auto operator<=>(const ColliderPair&) const = default;
        };

        struct Touch
        {
            PhysicsMaterialID MaterialA, MaterialB;
            glm::vec3 Point{ 0.0f };
            glm::vec3 Normal{ 0.0f }; // from A to B
            float Speed = 0.0f;
        };

        using Touches = std::map<ColliderPair, Touch>;

        // Whether the second is A, as the lower entity
        [[nodiscard]] static bool IsSwapped(const JPH::Body& body1, const JPH::Body& body2);
        [[nodiscard]] static ColliderPair PairOf(const JPH::Body& body1, const JPH::SubShapeID& subShape1,
                                                 const JPH::Body& body2, const JPH::SubShapeID& subShape2);

        // A manifold of a pair that wasn't validated in this step comes from Jolt's cache, which only says one collider of each
        void Note(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold);

        // Whether a pair that wasn't found in this step touches still
        [[nodiscard]] bool IsStillTouching(const ColliderPair& pair, const FindBody& find) const;
    private:
        std::mutex m_mutex; // for what the threads note

        Touches m_found;                      // in this step
        std::set<BodyPair> m_carried;         // whose colliders Jolt didn't look for again
        std::map<BodyPair, float> m_impulses; // of the contacts that are new

        Touches m_touching; // after the last step
    };
}
