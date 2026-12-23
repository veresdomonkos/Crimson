#pragma once
#include <cstddef>
#include <cstring>
#include <functional>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>

#include "crimson/editor/ui/types.hpp"

namespace crimson::editor::ui::drag_drop
{
    enum class DropLook
    {
        Default,

        // The target draws no highlight, as it draws its own with Highlight
        None
    };

    // Where on a row something is dropped: before it, onto it, or after it
    enum class RowZone
    {
        Before,
        Into,
        After
    };

    namespace detail
    {
        void Source(std::string_view type, const void* data, std::size_t size, std::string_view label);

        // Copies what is dropped into out, on the frame it is dropped, if the function takes it. ImGui clears its copy as
        // the target ends, so nothing may point into it afterwards.
        bool Accept(std::string_view type, void* out, std::size_t size, DropLook look, const std::function<bool(const void*)>& accepts);

        // Accept on a row, which also says the zone it is dropped in, and draws where it goes while the mouse is over it
        bool AcceptRow(std::string_view type, void* out, std::size_t size, bool into, RowZone& zone, const std::function<bool(const void*)>& accepts);

        // What is being dragged, if it is of the type
        const void* Peek(std::string_view type, std::size_t size);
    }

    // Makes the last item a thing to drag, which is shown as the label while dragged
    template <typename T> requires std::is_trivially_copyable_v<T>
    void Source(std::string_view type, const T& payload, std::string_view label)
    {
        detail::Source(type, &payload, sizeof(T), label);
    }

    // Makes the last item accept what is dropped on it, unless it is disabled. Returns it on the frame it is dropped, if the
    // predicate takes it.
    template <typename T, typename Accepts> requires std::is_trivially_copyable_v<T>
    [[nodiscard]] std::optional<T> Accept(std::string_view type, Accepts accepts, DropLook look = DropLook::Default)
    {
        T value;
        const bool dropped = detail::Accept(type, &value, sizeof(T), look, [&accepts](const void* payload)
        {
            T candidate;
            std::memcpy(&candidate, payload, sizeof(T));
            return accepts(candidate);
        });

        if (!dropped)
            return std::nullopt;

        return value;
    }

    template <typename T> requires std::is_trivially_copyable_v<T>
    [[nodiscard]] std::optional<T> Accept(std::string_view type, DropLook look = DropLook::Default)
    {
        return Accept<T>(type, [](const T&) { return true; }, look);
    }

    // The zone of a row the mouse is at. A row that takes things onto it has its top quarter as before and its bottom quarter
    // as after, and the rest as into. One that doesn't has its top half as before and the rest as after.
    [[nodiscard]] RowZone ZoneAt(const Rect& row, float mouseY, bool into);

    // Makes the last item, a row of a list, accept what is dropped on it, by where in the row it is: the line a drop between
    // rows would go at is drawn for before and after, and a highlight for into, which only a row that takes things onto it
    // (into) has. Returns it and its zone on the frame it is dropped, if the predicate takes it.
    template <typename T, typename Accepts> requires std::is_trivially_copyable_v<T>
    [[nodiscard]] std::optional<std::pair<T, RowZone>> AcceptRow(std::string_view type, bool into, Accepts accepts)
    {
        T value;
        RowZone zone = RowZone::Into;
        const bool dropped = detail::AcceptRow(type, &value, sizeof(T), into, zone, [&accepts](const void* payload)
        {
            T candidate;
            std::memcpy(&candidate, payload, sizeof(T));
            return accepts(candidate);
        });

        if (!dropped)
            return std::nullopt;

        return std::pair(value, zone);
    }

    // What is being dragged right now, if it is of the type, wherever the mouse is
    template <typename T> requires std::is_trivially_copyable_v<T>
    [[nodiscard]] std::optional<T> Dragged(std::string_view type)
    {
        const void* data = detail::Peek(type, sizeof(T));
        if (!data)
            return std::nullopt;

        T value;
        std::memcpy(&value, data, sizeof(T));
        return value;
    }

    // The highlight of a drop target with rounded corners, while the mouse is over it. ImGui's own is square, which suits
    // windows and rows, so a rounded target accepts with DropLook::None and draws this. Nothing while the last item is
    // disabled, as it takes no drop.
    void Highlight(const Rect& rect, float rounding);
}
