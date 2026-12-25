#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "crimson/core/events.hpp"
#include "crimson/renderer/desktop.hpp"
#include "crimson/renderer/graphics_api.hpp"

// Only named here, so that what includes this doesn't need SDL's headers
struct SDL_Gamepad;
struct SDL_Window;
union SDL_Event;

namespace crimson::sdl
{
    class SDLRuntime;
}

namespace crimson::backends
{
    // Hidden windows are never shown, for tests and for drawing without a screen: their back buffer can be read back, their
    // scale is 1, their clipboard is their own and they get none of the user's input
    enum class WindowMode { Visible, Hidden };

    // The user's desktop: it starts the graphics once, opens any number of windows and hands each its own events. Gamepads
    // belong to no window, so all windows hear of them. A program has one.
    class SDLDesktop final : public Desktop
    {
    public:
        // Starts the first of the APIs that can. Throws why each couldn't when none can.
        explicit SDLDesktop(const std::vector<GraphicsApi>& apis, WindowMode mode = WindowMode::Visible);
        ~SDLDesktop() override;

        SDLDesktop(const SDLDesktop&) = delete;
        SDLDesktop& operator=(const SDLDesktop&) = delete;

        [[nodiscard]] GraphicsBackend& Graphics() override { return m_graphics; }
        [[nodiscard]] OpenedWindow OpenWindow(const WindowData& data) override;

        // Sends the windows what happened since the last call
        void PollEvents();
    private:
        struct CloseGamepad
        {
            void operator()(SDL_Gamepad* gamepad) const;
        };

        struct GamepadSlot
        {
            std::unique_ptr<SDL_Gamepad, CloseGamepad> Gamepad; // null while the slot is free
            GamepadState State;
        };

        // A window's surface, with what removes it again before the window closes
        struct CreatedSurface
        {
            crimson::Surface Surface;
            std::function<void()> Remove;
        };

        void StartVulkan();
        void StartOpenGL();

        void OnGamepadAdded(const SDL_Event& event);
        void OnGamepadRemoved(const SDL_Event& event);
        void OnGamepadButton(const SDL_Event& event);
        void OnGamepadAxis(const SDL_Event& event);

        // The slot of an open gamepad, by SDL's id of it, or null
        [[nodiscard]] GamepadSlot* FindGamepad(std::uint32_t id);

        // Tells every window the slot's state as it is now
        void SendState(const GamepadSlot& slot) const;
    private:
        const WindowMode m_mode;
        std::uint64_t m_windowFlags = 0; // SDL_WindowFlags of the windows, for the API that started

        // Before what uses SDL, which has to be gone when SDL ends
        std::unique_ptr<sdl::SDLRuntime> m_runtime;
        GraphicsBackend m_graphics;

        // Set by the API that started, where the real types of its backend are known
        std::function<CreatedSurface(SDL_Window*)> m_createSurface;

        // Fixed slots, so that a gamepad keeps its index when another one is taken out
        std::array<GamepadSlot, kGamepadCount> m_gamepads;
    };
}
