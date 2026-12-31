#include "physics_layers.hpp"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cstddef>

#include "body.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    static uint32_t LayersOf(const JPH::Body& body)
    {
        return body.GetObjectLayer() & ~kMovingBit;
    }

    // The set of the whole body for its compound, as Jolt asks for that before the shapes in it
    static uint32_t LayersOf(const JPH::Body& body, const JPH::Shape* shape, const JPH::SubShapeID& subShape)
    {
        return shape == body.GetShape() ? LayersOf(body) : PartOf(body, subShape).Layer;
    }

    LayerTable::LayerTable(const PhysicsSettings& settings)
    {
        assert(settings.Layers.size() <= physics_settings::kMaxLayers);

        for (std::size_t index = 0; index < settings.Layers.size(); ++index)
        {
            m_bits.emplace(settings.Layers[index].Id, 1u << index);

            for (std::size_t other = 0; other < settings.Layers.size(); ++other)
            {
                if (physics_settings::Collide(settings, settings.Layers[index].Id, settings.Layers[other].Id))
                    m_collides[index] |= 1u << other;
            }
        }

        // Settings without layers, for a project whose own can't be read: all colliders are in one, and collide
        if (m_bits.emplace(default_layers::kDefault, 1u).second)
            m_collides[0] |= 1u;
    }

    uint32_t LayerTable::BitOf(CollisionLayerID layer)
    {
        if (const auto found = m_bits.find(layer); found != m_bits.end())
            return found->second;

        if (m_missing.insert(layer).second)
            LOG_ERROR("[Physics] There is no collision layer {}, so its colliders are in the default one", layer.ToString());

        return m_bits.at(default_layers::kDefault);
    }

    bool LayerTable::Collide(uint32_t a, uint32_t b) const
    {
        for (; a != 0; a &= a - 1)
        {
            if (m_collides[static_cast<std::size_t>(std::countr_zero(a))] & b)
                return true;
        }

        return false;
    }

    bool BodyFilter::ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const
    {
        return ((a | b) & kMovingBit) && m_layers.Collide(a & ~kMovingBit, b & ~kMovingBit);
    }

    bool ColliderFilter::ShouldCollide(const JPH::Body& bodyA, const JPH::Shape* shapeA, const JPH::SubShapeID& subShapeA,
                                       const JPH::Body& bodyB, const JPH::Shape* shapeB, const JPH::SubShapeID& subShapeB) const
    {
        // Only rigid bodies enter a trigger, and never their own
        if (bodyA.IsSensor() || bodyB.IsSensor())
        {
            const JPH::Body& other = bodyA.IsSensor() ? bodyB : bodyA;
            if (other.IsSensor() || other.IsStatic() || BodyOf(bodyA).Entity == BodyOf(bodyB).Entity)
                return false;
        }

        // The usual pair, which BodyFilter let through already
        if (std::has_single_bit(LayersOf(bodyA)) && std::has_single_bit(LayersOf(bodyB)))
            return true;

        return m_layers.Collide(LayersOf(bodyA, shapeA, subShapeA), LayersOf(bodyB, shapeB, subShapeB));
    }
}
