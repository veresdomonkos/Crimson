#pragma once
#include <cstddef>
#include <cstring>
#include <functional>
#include <optional>
#include <string_view>
#include <type_traits>

#include <glm/vec2.hpp>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/types.hpp"

namespace crimson::editor::ui::drag_drop
{
    enum class DropLook
    {
        Default,

        // The target draws no highlight, as it draws its own with Highlight
        None
    };

    namespace detail
    {
        void Source(std::string_view type, const void* data, std::size_t size, std::string_view label, std::string_view icon, Color iconColor);

        // Copies what is dropped into out, on the frame it is dropped, if the function takes it. ImGui clears its copy as
        // the target ends, so nothing may point into it afterwards.
        bool Accept(std::string_view type, void* out, std::size_t size, DropLook look, const std::function<bool(const void*)>& accepts);

        bool AcceptArea(std::string_view type, void* out, std::size_t size, const Rect& area, const std::function<bool(const void*)>& takes);

        // What is being dragged, if it is of the type
        const void* Peek(std::string_view type, std::size_t size);
    }

    // Makes the last item a thing to drag, which is shown as its icon and the label beside the pointer while dragged
    template <typename T> requires std::is_trivially_copyable_v<T>
    void Source(std::string_view type, const T& payload, std::string_view label, std::string_view icon = {}, Color iconColor = theme::Text)
    {
        detail::Source(type, &payload, sizeof(T), label, icon, iconColor);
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

    // Makes the area of the window being drawn accept what is dragged over it, for what decides itself where it goes, by
    // the mouse's place in it. takes is asked each frame the mouse is there and says whether letting go now would drop it,
    // which is what the label at the pointer tells. Returns it on the frame it is dropped.
    template <typename T, typename Takes> requires std::is_trivially_copyable_v<T>
    [[nodiscard]] std::optional<T> AcceptArea(std::string_view type, const Rect& area, Takes takes)
    {
        T value;
        const bool dropped = detail::AcceptArea(type, &value, sizeof(T), area, [&takes](const void* payload)
        {
            T candidate;
            std::memcpy(&candidate, payload, sizeof(T));
            return takes(candidate);
        });

        if (!dropped)
            return std::nullopt;

        return value;
    }

    // Where the drag that is going on was grabbed
    [[nodiscard]] glm::vec2 GrabbedAt();

    // While something is dragged, scrolls the window being drawn when the mouse is at its top or bottom edge
    void ScrollAtEdges();

    // The line between two rows that what is dragged would go to, from x to the right edge of the window
    void InsertionLine(float x, float y);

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
    void Highlight(const Rect& rect);
}
