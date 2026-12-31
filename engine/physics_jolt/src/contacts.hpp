#pragma once
#include <Jolt/Jolt.h>

#include <compare>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <vector>

#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <entt/entity/entity.hpp>
#include <glm/glm.hpp>

#include "body.hpp"
#include "crimson/physics/physics.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    // What a step began or ended, for a pair of bodies or a pair of their colliders. Of a trigger, A is its side.
    struct ContactEvent
    {
        bool IsEnter;
        bool IsTrigger;
        bool IsOfBodies;
        TouchSide A, B;
        glm::vec3 Point{ 0.0f };
        glm::vec3 Normal{ 0.0f }; // from A to B
        float Speed = 0.0f;
        float Impulse = 0.0f;
    };

    // Works out what began and ended to touch, by the difference between the pairs of colliders that touch after one step and after
    // the next. Not by Jolt's removed contacts, as Jolt removes those of bodies that fall asleep too.
    //
    // Jolt calls it on its threads, where it only reads the bodies.
    class ContactTracker final : public JPH::ContactListener
    {
    public:
        // One of the two bodies an entity can have, its sensor sorted first
        struct BodyKey
        {
            bool IsSolid;
            entt::entity Entity;

            auto operator<=>(const BodyKey&) const = default;
        };

        // Null for one that there is no more
        using FindBody = std::function<const Body*(const BodyKey& key)>;

        JPH::ValidateResult OnContactValidate(const JPH::Body& body1, const JPH::Body& body2, JPH::RVec3Arg baseOffset,
                                              const JPH::CollideShapeResult& result) override;
        void OnContactAdded(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold,
                            JPH::ContactSettings& settings) override;
        void OnContactPersisted(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold,
                                JPH::ContactSettings& settings) override;

        // A collider that went through a trigger within the step, at the fraction of its way, without touching it before or after
        void Crossed(float fraction, entt::entity area, entt::entity trigger, entt::entity body, const Part& collider);

        // After a step: what it began and ended, in the order to be told
        [[nodiscard]] std::vector<ContactEvent> Finish(const SceneEntities& entities, const FindBody& find);
    private:
        // Of two bodies, A the lower one, so a sensor is A
        struct BodyPair
        {
            BodyKey A, B;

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

        [[nodiscard]] static BodyKey KeyOf(const JPH::Body& body);

        // Whether the second is A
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

        struct Crossing
        {
            float Fraction;
            ColliderPair Pair;
            Touch What;
        };

        std::vector<Crossing> m_crossed;

        Touches m_touching; // after the last step
    };
}
