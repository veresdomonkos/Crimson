#pragma once
#include <array>
#include <functional>
#include <string>
#include <string_view>

#include "crimson/core/enum_names.hpp"
#include "crimson/types/asset_id.hpp"

namespace crimson
{
    // The persistent id of one of the project's input actions, which stays the same when the action is renamed. It has the same
    // bytes and text as an AssetID, but is not one, so the two can't be mixed up.
    struct ActionID
    {
        AssetID Uuid;

        explicit operator bool() const { return static_cast<bool>(Uuid); }
        bool operator==(const ActionID&) const = default;

        [[nodiscard]] static ActionID Generate() { return { AssetID::Generate() }; }

        // Lowercase xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx
        [[nodiscard]] std::string ToString() const { return Uuid.ToString(); }

        // Throws std::invalid_argument unless the text is exactly that, in either case
        [[nodiscard]] static ActionID FromString(std::string_view text) { return { AssetID::FromString(text) }; }
    };

    // What an action gives to who asks for it
    enum class ActionKind
    {
        Button,    // held or not, like jumping
        Axis,      // -1 to 1, like leaning
        Direction, // two axes, like walking
        Motion     // how far to turn in this frame, like looking around
    };

    template <>
    struct EnumNames<ActionKind>
    {
        static constexpr std::array Values = {
            EnumName{ "button", "Button" }, EnumName{ "axis", "Axis" }, EnumName{ "direction", "Direction" }, EnumName{ "motion", "Motion" }
        };
    };

    // The id of an action of one kind, so that asking a button for a direction doesn't compile
    template <ActionKind K>
    struct TypedActionID
    {
        ActionID Id;

        explicit operator bool() const { return static_cast<bool>(Id); }
        bool operator==(const TypedActionID&) const = default;
    };

    using InputButton = TypedActionID<ActionKind::Button>;
    using InputAxis = TypedActionID<ActionKind::Axis>;
    using InputDirection = TypedActionID<ActionKind::Direction>;
    using InputMotion = TypedActionID<ActionKind::Motion>;
}

template <>
struct std::hash<crimson::ActionID>
{
    size_t operator()(const crimson::ActionID& id) const noexcept
    {
        return std::hash<crimson::AssetID>{}(id.Uuid);
    }
};
