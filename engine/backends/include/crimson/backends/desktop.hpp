#pragma once

#include <array>
#include <cstdint>
#include <memory>

#include "crimson/backends/display.hpp"
#include "crimson/core/events.hpp"
#include "crimson/core/window.hpp"
#include "crimson/renderer/graphics_api.hpp"

// Only named here, so that what includes this doesn't need SDL's headers
struct SDL_Gamepad;
union SDL_Event;

namespace crimson::sdl
{
    class SDLRuntime;
}

namespace crimson::backends
{
    // The user's desktop: it opens the windows, and hands each its own events. Gamepads belong to no window, so all windows
    // hear of them. A program has one, and what it opened still works after it is gone, but gets no more events.
    class Desktop
    {
    public:
        // Throws when there is no desktop to open windows on
        Desktop();
        ~Desktop();

        Desktop(const Desktop&) = delete;
        Desktop& operator=(const Desktop&) = delete;

        // Opens a window for the graphics API and makes the backend that draws to it. It throws when either can't start,
        // and nothing half-made is left behind. A caller that wants another API calls it again.
        [[nodiscard]] Display OpenDisplay(GraphicsApi api, const WindowData& data);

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

        void OnGamepadAdded(const SDL_Event& event);
        void OnGamepadRemoved(const SDL_Event& event);
        void OnGamepadButton(const SDL_Event& event);
        void OnGamepadAxis(const SDL_Event& event);

        // The slot of an open gamepad, by SDL's id of it, or null
        [[nodiscard]] GamepadSlot* FindGamepad(std::uint32_t id);

        // Tells every window the slot's state as it is now
        void SendState(const GamepadSlot& slot) const;
    private:
        // First, as the gamepads are closed before SDL is
        std::shared_ptr<sdl::SDLRuntime> m_runtime;

        // Fixed slots, so that a gamepad keeps its index when another one is taken out
        std::array<GamepadSlot, kGamepadCount> m_gamepads;
    };
}
