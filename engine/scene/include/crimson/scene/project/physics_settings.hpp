#pragma once
#include <cstddef>
#include <expected>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

#include "crimson/reflection/collision_layer_id.hpp"

namespace crimson
{
    // Colliders of a layer collide with those of the layers it doesn't ignore
    struct CollisionLayer
    {
        CollisionLayerID Id;
        std::string Name;

        bool operator==(const CollisionLayer&) const = default;
    };

    // Two layers in the order of their ids, or one twice, so that a pair is there only once. physics_settings::SetCollide makes them.
    struct LayerPair
    {
        CollisionLayerID A;
        CollisionLayerID B;

        bool operator==(const LayerPair&) const = default;
    };

    // The project's gravity and its collision layers, which are defined only here
    struct PhysicsSettings
    {
        glm::vec3 Gravity{ 0.0f, -9.81f, 0.0f };

        std::vector<CollisionLayer> Layers;
        std::vector<LayerPair> Ignored; // every other pair collides, so a new layer collides with all of them

        bool operator==(const PhysicsSettings&) const = default;
    };

    // What a project starts with. The ids are the same in every project, so that a component can have one as a default.
    namespace default_layers
    {
        // Every project has it, under whatever name
        inline constexpr CollisionLayerID kDefault{ { { 0x39, 0x2e, 0x5c, 0x83, 0x0c, 0x92, 0x4c, 0xd4, 0xbe, 0x00, 0xbc, 0x8d, 0x34, 0xa5, 0x5b, 0x5e } } };
        inline constexpr CollisionLayerID kPlayer{ { { 0x23, 0x6e, 0x33, 0xb7, 0xf9, 0x06, 0x4f, 0x36, 0xad, 0xd3, 0xcf, 0x57, 0x4e, 0x75, 0xd4, 0x2e } } };
    }

    namespace physics_settings
    {
        // Physics keeps the layers of a body in the bits of one number
        inline constexpr std::size_t kMaxLayers = 30;

        // The default layers, which collide with each other
        [[nodiscard]] PhysicsSettings Starter();

        [[nodiscard]] bool Collide(const PhysicsSettings& settings, CollisionLayerID a, CollisionLayerID b);
        void SetCollide(PhysicsSettings& settings, CollisionLayerID a, CollisionLayerID b, bool collide);

        // With what it ignores. Not for Default, which every project has.
        void Remove(PhysicsSettings& settings, CollisionLayerID layer);

        // The error says what is wrong with the first thing that can't be read, and nothing is read then
        [[nodiscard]] std::expected<PhysicsSettings, std::string> Read(const nlohmann::ordered_json& json);
        [[nodiscard]] nlohmann::ordered_json Write(const PhysicsSettings& settings);
    }
}
