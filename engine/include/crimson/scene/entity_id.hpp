#pragma once
#include <functional>
#include <string>
#include <string_view>

#include "crimson/asset_manager/asset_id.hpp"

namespace crimson
{
    // The persistent id of an entity of a scene: it stays the same through saving and loading, and means nothing outside
    // that scene. It has the same bytes and text as an AssetID, but is not one, so the two can't be mixed up.
    struct EntityID
    {
        AssetID Value;

        explicit operator bool() const { return static_cast<bool>(Value); }
        bool operator==(const EntityID&) const = default;

        [[nodiscard]] static EntityID Generate() { return { AssetID::Generate() }; }

        // Lowercase xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx
        [[nodiscard]] std::string ToString() const { return Value.ToString(); }

        // Throws std::invalid_argument unless the text is exactly that, in either case
        [[nodiscard]] static EntityID FromString(std::string_view text) { return { AssetID::FromString(text) }; }
    };
}

template <>
struct std::hash<crimson::EntityID>
{
    size_t operator()(const crimson::EntityID& id) const noexcept
    {
        return std::hash<crimson::AssetID>{}(id.Value);
    }
};
