#pragma once
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

#include "crimson/reflection/asset_id.hpp"

namespace crimson
{
    // An id that stays the same through saving and loading, of the one kind of thing its tag names. It has the same bytes and
    // text as an AssetID, but is not one, so the ids of two kinds can't be mixed up.
    template <typename Tag>
    struct PersistentID
    {
        AssetID Uuid;

        explicit operator bool() const { return static_cast<bool>(Uuid); }
        bool operator==(const PersistentID&) const = default;

        [[nodiscard]] static PersistentID Generate() { return { AssetID::Generate() }; }

        // Lowercase xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx
        [[nodiscard]] std::string ToString() const { return Uuid.ToString(); }

        // Throws std::invalid_argument unless the text is exactly that, in either case
        [[nodiscard]] static PersistentID FromString(std::string_view text) { return { AssetID::FromString(text) }; }
    };
}

template <typename Tag>
struct std::hash<crimson::PersistentID<Tag>>
{
    std::size_t operator()(const crimson::PersistentID<Tag>& id) const noexcept
    {
        return std::hash<crimson::AssetID>{}(id.Uuid);
    }
};
