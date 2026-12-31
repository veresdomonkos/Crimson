#pragma once
#include <array>

#include "crimson/core/enum_names.hpp"
#include "crimson/reflection/persistent_id.hpp"

namespace crimson
{
    // The persistent id of one of the project's input actions, which stays the same when the action is renamed
    using ActionID = PersistentID<struct ActionTag>;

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
