#include "crimson/scene/project/physics_settings.hpp"

#include <algorithm>
#include <cassert>
#include <format>
#include <stdexcept>
#include <utility>

#include "crimson/assets/value_json.hpp"

namespace crimson::physics_settings
{
    static LayerPair PairOf(CollisionLayerID a, CollisionLayerID b)
    {
        return b.Uuid.Bytes < a.Uuid.Bytes ? LayerPair{ b, a } : LayerPair{ a, b };
    }

    static bool Has(const PhysicsSettings& settings, CollisionLayerID layer)
    {
        return std::ranges::contains(settings.Layers, layer, &CollisionLayer::Id);
    }

    PhysicsSettings Starter()
    {
        return { .Layers = { { default_layers::kDefault, "Default" }, { default_layers::kPlayer, "Player" } } };
    }

    bool Collide(const PhysicsSettings& settings, CollisionLayerID a, CollisionLayerID b)
    {
        return !std::ranges::contains(settings.Ignored, PairOf(a, b));
    }

    void SetCollide(PhysicsSettings& settings, CollisionLayerID a, CollisionLayerID b, bool collide)
    {
        const LayerPair pair = PairOf(a, b);
        std::erase(settings.Ignored, pair);

        if (!collide)
            settings.Ignored.push_back(pair);
    }

    void Remove(PhysicsSettings& settings, CollisionLayerID layer)
    {
        assert(layer != default_layers::kDefault && "Every project has the Default layer");

        std::erase_if(settings.Layers, [&](const CollisionLayer& other) { return other.Id == layer; });
        std::erase_if(settings.Ignored, [&](const LayerPair& pair) { return pair.A == layer || pair.B == layer; });
    }

    std::expected<PhysicsSettings, std::string> Read(const nlohmann::ordered_json& json)
    {
        try
        {
            PhysicsSettings settings;

            const Json& gravity = json.at("gravity");
            settings.Gravity = { gravity.at(0).get<float>(), gravity.at(1).get<float>(), gravity.at(2).get<float>() };

            for (const Json& entry : json.at("layers"))
            {
                CollisionLayer layer{ .Id = CollisionLayerID::FromString(entry.at("id").get<std::string>()), .Name = entry.at("name").get<std::string>() };
                if (Has(settings, layer.Id))
                    throw std::runtime_error(std::format("'{}' has the id of another one", layer.Name));

                settings.Layers.push_back(std::move(layer));
            }

            if (settings.Layers.size() > kMaxLayers)
                throw std::runtime_error(std::format("there are {} layers, and at most {} are possible", settings.Layers.size(), kMaxLayers));

            if (!Has(settings, default_layers::kDefault))
                throw std::runtime_error(std::format("the default layer {} isn't there", default_layers::kDefault.ToString()));

            for (const Json& entry : json.at("ignored"))
            {
                const auto a = CollisionLayerID::FromString(entry.at(0).get<std::string>());
                const auto b = CollisionLayerID::FromString(entry.at(1).get<std::string>());

                for (const CollisionLayerID layer : { a, b })
                {
                    if (!Has(settings, layer))
                        throw std::runtime_error(std::format("there is no layer {} to ignore", layer.ToString()));
                }

                SetCollide(settings, a, b, false);
            }

            return settings;
        }
        catch (const std::exception& error)
        {
            return std::unexpected(error.what());
        }
    }

    nlohmann::ordered_json Write(const PhysicsSettings& settings)
    {
        Json layers = Json::array();
        for (const CollisionLayer& layer : settings.Layers)
            layers.push_back({ { "id", layer.Id.ToString() }, { "name", layer.Name } });

        Json ignored = Json::array();
        for (const LayerPair& pair : settings.Ignored)
            ignored.push_back(Json::array({ pair.A.ToString(), pair.B.ToString() }));

        const glm::vec3& gravity = settings.Gravity;
        return {
            { "gravity", Json::array({ ShortNumber(gravity.x), ShortNumber(gravity.y), ShortNumber(gravity.z) }) },
            { "layers", std::move(layers) },
            { "ignored", std::move(ignored) }
        };
    }
}
