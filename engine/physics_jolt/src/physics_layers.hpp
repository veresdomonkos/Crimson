#pragma once
#include <Jolt/Jolt.h>

#include <array>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>

#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/SimShapeFilter.h>

#include "crimson/scene/project/physics_settings.hpp"

namespace crimson
{
    // A body has one layer in Jolt, and its colliders can be in several of ours, so Jolt's is the set of them: a bit for each,
    // and the last one for a body that isn't static. All 32 bits are Jolt's invalid layer, so 30 of ours are possible.
    inline constexpr JPH::ObjectLayer kMovingBit = 1u << 31;
    static_assert(sizeof(JPH::ObjectLayer) == sizeof(uint32_t) && physics_settings::kMaxLayers < 31);

    // Which layers collide, from the project's settings
    class LayerTable
    {
    public:
        explicit LayerTable(const PhysicsSettings& settings);

        // The bit of a layer. One that is gone counts as Default, with an error the first time.
        [[nodiscard]] uint32_t BitOf(CollisionLayerID layer);

        // Whether any layer of the one set collides with any of the other
        [[nodiscard]] bool Collide(uint32_t a, uint32_t b) const;
    private:
        std::unordered_map<CollisionLayerID, uint32_t> m_bits;
        std::array<uint32_t, physics_settings::kMaxLayers> m_collides{}; // of each, the ones it does with
        std::unordered_set<CollisionLayerID> m_missing;
    };

    // Two trees, as what stands still seldom has to be sorted again
    class MovingLayers final : public JPH::BroadPhaseLayerInterface
    {
    public:
        static constexpr JPH::BroadPhaseLayer kStill{ 0 };
        static constexpr JPH::BroadPhaseLayer kMoving{ 1 };

        [[nodiscard]] JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
        [[nodiscard]] JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override { return layer & kMovingBit ? kMoving : kStill; }
    };

    class MovingFilter final : public JPH::ObjectVsBroadPhaseLayerFilter
    {
    public:
        [[nodiscard]] bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer other) const override
        {
            return (layer & kMovingBit) || other == MovingLayers::kMoving;
        }
    };

    // Whether two bodies have any colliders that collide
    class BodyFilter final : public JPH::ObjectLayerPairFilter
    {
    public:
        explicit BodyFilter(const LayerTable& layers) : m_layers(layers) {}

        [[nodiscard]] bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override;
    private:
        const LayerTable& m_layers;
    };

    // Whether these two colliders of them do
    class ColliderFilter final : public JPH::SimShapeFilter
    {
    public:
        explicit ColliderFilter(const LayerTable& layers) : m_layers(layers) {}

        [[nodiscard]] bool ShouldCollide(const JPH::Body& bodyA, const JPH::Shape* shapeA, const JPH::SubShapeID& subShapeA,
                                         const JPH::Body& bodyB, const JPH::Shape* shapeB, const JPH::SubShapeID& subShapeB) const override;
    private:
        const LayerTable& m_layers;
    };
}
