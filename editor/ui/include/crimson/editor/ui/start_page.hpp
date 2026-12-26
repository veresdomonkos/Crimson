#pragma once
#include <string_view>

#include <glm/vec2.hpp>

#include <crimson/renderer/resource_handles.hpp>

// The project manager's page: a narrow list of projects at the left, and the selected one at the right
namespace crimson::editor::ui::start
{
    // A picture and its size in pixels, or none
    struct Picture
    {
        TextureHandle Texture;
        glm::vec2 Size{ 0.0f };
    };

    // The left column, under the logo and the editor's name. What is drawn while it lives is in it, from the search field on.
    class Sidebar
    {
    public:
        Sidebar();
        ~Sidebar();

        Sidebar(const Sidebar&) = delete;
        Sidebar& operator=(const Sidebar&) = delete;
    };

    // The lines of the sidebar, which scroll, from under the search field to the two buttons at its bottom
    class List
    {
    public:
        List();
        ~List();

        List(const List&) = delete;
        List& operator=(const List&) = delete;
    };

    struct LineOptions
    {
        std::string_view Name;
        std::string_view Note; // muted, under the name
        bool Bad = false;      // something is wrong, which the note says
        start::Picture Picture;
        bool Selected = false;
    };

    struct LineResult
    {
        bool Clicked = false;
        bool DoubleClicked = false;
    };

    [[nodiscard]] LineResult Line(std::string_view id, const LineOptions& options);

    // One of the two buttons side by side at the bottom of the sidebar, after its list
    [[nodiscard]] bool FooterButton(std::string_view label);

    // The right side: a large picture that fades into the page, or the logo where there is none, and under it the name.
    // What is drawn while it lives follows.
    class Details
    {
    public:
        Details(std::string_view name, const start::Picture& picture);
        ~Details();

        Details(const Details&) = delete;
        Details& operator=(const Details&) = delete;

        // A muted label and what it says, cut with "..." and a tooltip where it is too long
        void Fact(std::string_view label, std::string_view value, bool bad = false);

        // The next of the buttons under the facts, in a line
        [[nodiscard]] bool Button(std::string_view label, bool main = false);
    private:
        bool m_buttons = false;
    };
}
