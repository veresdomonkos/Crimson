#pragma once
#include <string_view>

#include <glm/vec2.hpp>

#include "crimson/editor/ui/types.hpp"

// Boxes that lie over what is under them
namespace crimson::editor::ui
{
    // A bar of tools in the top left corner of a picture, drawn while it lives. What is under it can't be pointed at.
    class FloatingBar
    {
    public:
        explicit FloatingBar(const Rect& picture);
        ~FloatingBar();

        FloatingBar(const FloatingBar&) = delete;
        FloatingBar& operator=(const FloatingBar&) = delete;

        // Before the next item on the line
        void Gap() const;
    };

    // A card of numbers in the top right corner of a picture, drawn while it lives
    class PictureCard
    {
    public:
        explicit PictureCard(const Rect& picture);
        ~PictureCard();

        PictureCard(const PictureCard&) = delete;
        PictureCard& operator=(const PictureCard&) = delete;

        void Headline(std::string_view text);

        // A muted label, and its value at the right
        void Line(std::string_view label, std::string_view value);

        // A line with an arrow that opens more of the card. Returns true when it was clicked.
        [[nodiscard]] bool Fold(std::string_view label, bool open);
    private:
        bool m_visible;
    };

    struct NotificationOptions
    {
        const char* Icon = nullptr;
        Color IconColor;
        std::string_view Text;
        std::string_view Note; // small and muted, under the text
        int Count = 1; // shown from two on
        float Alpha = 1.0f;
        float ShownFor = 0.0f; // seconds since it was first shown, in which it slides into its place
    };

    struct NotificationResult
    {
        bool Hovered = false;
        bool Clicked = false; // anywhere but on its x
        bool Closed = false; // by its x
        float Height = 0.0f;
    };

    // A box over everything, with its bottom right corner at a point of the screen. The slot tells the ones shown at once apart.
    // With a note it lights up under the pointer, as a click on it does what the note says.
    [[nodiscard]] NotificationResult NotificationCard(int slot, glm::vec2 bottomRight, const NotificationOptions& options);

    // Where the bottom right corner of the newest notification is, and what is between two
    [[nodiscard]] glm::vec2 NotificationCorner();
    [[nodiscard]] float NotificationGap();
}
