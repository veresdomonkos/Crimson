#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>

#include <glm/vec2.hpp>

#include "crimson/core/events.hpp"
#include "crimson/core/keys.hpp"

namespace crimson
{
    // What the mouse cursor looks like over the window. The diagonals are named by where they point to, up being the top
    // of the screen: ResizeDiagonalUp runs from bottom left to top right, ResizeDiagonalDown from top left to bottom right.
    enum class CursorShape
    {
        Arrow, TextInput, ResizeAll, ResizeVertical, ResizeHorizontal, ResizeDiagonalUp, ResizeDiagonalDown, Hand, NotAllowed
    };

    // The windowing system a window belongs to, which says what a native handle of it is
    enum class WindowSystem { Win32, X11, Cocoa };

    // The operating system's own window, for what has to name it outside the engine, such as the parent of a native
    // dialog. Native holds an HWND, an X11 Window or an NSWindow*.
    struct OSWindowHandle
    {
        WindowSystem Kind;
        std::uintptr_t Native;
    };

    // Where in the window text is being typed, for the input method to show its candidates next to it
    struct TextInputArea
    {
        glm::vec2 Position{ 0.0f };
        float LineHeight = 0.0f;
    };

    // One size of a window's icon
    struct WindowIcon
    {
        uint32_t Width = 0;
        uint32_t Height = 0;
        std::span<const std::byte> Pixels; // RGBA, row by row from the top
    };

    class Window;

    struct WindowData
    {
        std::string Title;
        uint32_t Width;
        uint32_t Height;

        // Sizes and places the new window before anything is made to draw to it, so that is made only once
        std::function<void(Window&)> Place = {};
    };

    class Window
	{
	public:
		virtual ~Window() = default;

        // What gets the window's events from now on. None gets them while there is no callback.
        virtual void SetEventCallback(EventCallback callback) = 0;

        // A window opens hidden, so that it is first seen as it is meant to be. Does nothing once it is shown.
        virtual void Show() = 0;

	    virtual uint32_t Width() const = 0;
	    virtual uint32_t Height() const = 0;

	    virtual void SetTitle(const std::string& title) = 0;
	    virtual void SetSize(uint32_t width, uint32_t height) = 0;

        // Makes it this size, or the largest of the same shape that fits on its monitor, and puts it in the middle of that
        virtual void FitToScreen(uint32_t width, uint32_t height) = 0;

        // What the window can't be made smaller than, in the unit of SetSize, though never more than fits on its monitor.
        // Zero is no limit. Some Linux window managers ignore it.
        virtual void SetMinimumSize(uint32_t width, uint32_t height) = 0;

        // The picture of the window in the taskbar and the window switcher, in as many sizes as there are, largest first.
        // Some platforms have no icon per window.
        virtual void SetIcon(std::span<const WindowIcon> sizes) = 0;

	    // A normal window filling the screen, with its title bar and the taskbar still there
	    virtual void Maximize() = 0;
	    virtual void Restore() = 0;

	    [[nodiscard]] virtual bool IsFocused() const = 0;

        // False while nothing of it can be seen, as it is minimized or covered, so there is no need to draw
        [[nodiscard]] virtual bool IsVisible() const = 0;

        // The size of what is drawn to, which can be more than Width and Height on a scaled screen
        [[nodiscard]] virtual glm::uvec2 PixelSize() const = 0;

	    // How much bigger than at 100% things should be drawn, from the monitor's scaling, such as 1.5 at 150%
	    [[nodiscard]] virtual float GetContentScale() const = 0;

        // A locked cursor is hidden and stays where it was locked, while the mouse can keep moving forever without
        // stopping at the edge of the screen. The mouse move events keep reporting how far it moved.
        virtual void SetCursorLocked(bool locked) = 0;
        [[nodiscard]] virtual bool IsCursorLocked() const = 0;

        // A locked cursor is hidden, and has the shape once it is unlocked
        virtual void SetCursorShape(CursorShape shape) = 0;

        // Asks for TextInputEvents, for what is typed at the area, or for no more. Without it the keys are only keys, and don't
        // go through the input method that Chinese, for one, is typed with.
        virtual void SetTextInput(std::optional<TextInputArea> area) = 0;

        // What is printed on the key in the layout in use, like Z in place of Y on a Hungarian one, or its name when it prints
        // nothing. Asked again each time it is shown, as the layout can be switched any time.
        [[nodiscard]] virtual std::string GetKeyLabel(KeyPosition position) const = 0;

        [[nodiscard]] virtual std::string GetClipboardText() const = 0;
        virtual void SetClipboardText(const std::string& text) = 0;

        [[nodiscard]] virtual OSWindowHandle GetOSHandle() const = 0;
	};
}
