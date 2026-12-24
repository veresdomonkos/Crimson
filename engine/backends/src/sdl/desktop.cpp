#include "crimson/backends/desktop.hpp"

#include <algorithm>
#include <span>
#include <utility>

#include "sdl_window.hpp"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>

#include "crimson/core/log.hpp"
#include "crimson/core/profiler.hpp"
#include "graphics_backends.hpp"
#include "sdl_input.hpp"
#include "sdl_runtime.hpp"

namespace crimson::backends
{
    Desktop::Desktop() : m_runtime(std::make_shared<sdl::SDLRuntime>())
    {
    }

    Desktop::~Desktop() = default;

    void Desktop::CloseGamepad::operator()(SDL_Gamepad* gamepad) const
    {
        SDL_CloseGamepad(gamepad);
    }

    Display Desktop::OpenDisplay(GraphicsApi api, const WindowData& data)
    {
        // The window is local until the backend is made, so it is destroyed on unwind if the backend throws
        auto window = std::make_unique<sdl::SDLWindow>(m_runtime, api, data);
        std::unique_ptr<GraphicsBackend> graphics = MakeGraphicsBackend(api, *window);

        return Display{ std::move(window), std::move(graphics) };
    }

    void Desktop::PollEvents()
    {
        CRIMSON_PROFILE_SCOPE("Poll Events");

        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            switch (event.type)
            {
                case SDL_EVENT_GAMEPAD_ADDED:       OnGamepadAdded(event); break;
                case SDL_EVENT_GAMEPAD_REMOVED:     OnGamepadRemoved(event); break;
                case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                case SDL_EVENT_GAMEPAD_BUTTON_UP:   OnGamepadButton(event); break;
                case SDL_EVENT_GAMEPAD_AXIS_MOTION: OnGamepadAxis(event); break;
                default:
                    if (sdl::SDLWindow* window = sdl::SDLWindow::From(SDL_GetWindowFromEvent(&event)))
                        window->Handle(event);
                    break;
            }
        }
    }

    void Desktop::OnGamepadAdded(const SDL_Event& event)
    {
        const auto free = std::ranges::find_if(m_gamepads, [](const GamepadSlot& slot) { return !slot.Gamepad; });
        if (free == m_gamepads.end())
        {
            LOG_WARN("[Input] No more than {} gamepads can be used at once", kGamepadCount);
            return;
        }

        free->Gamepad.reset(SDL_OpenGamepad(event.gdevice.which));
        if (!free->Gamepad)
        {
            LOG_ERROR("[Input] Can't use a gamepad: {}", SDL_GetError());
            return;
        }

        const char* name = SDL_GetGamepadName(free->Gamepad.get());
        LOG_INFO("[Input] Gamepad connected: {}", name ? name : "unknown");

        free->State = { .Device = sdl::ToInputDevice(SDL_GetGamepadType(free->Gamepad.get())) };
        SendState(*free);
    }

    void Desktop::OnGamepadRemoved(const SDL_Event& event)
    {
        GamepadSlot* slot = FindGamepad(event.gdevice.which);
        if (!slot)
            return;

        LOG_INFO("[Input] Gamepad disconnected");

        // At rest, or what was held on it would stay held
        *slot = {};
        SendState(*slot);
    }

    // Each change is sent on its own, as a button that is tapped can be up again before the next poll
    void Desktop::OnGamepadButton(const SDL_Event& event)
    {
        GamepadSlot* slot = FindGamepad(event.gbutton.which);
        const std::optional<GamepadButton> button = sdl::ToGamepadButton(static_cast<SDL_GamepadButton>(event.gbutton.button));
        if (!slot || !button)
            return;

        slot->State.Buttons.set(static_cast<std::size_t>(*button), event.gbutton.down);
        SendState(*slot);
    }

    void Desktop::OnGamepadAxis(const SDL_Event& event)
    {
        GamepadSlot* slot = FindGamepad(event.gaxis.which);
        if (!slot)
            return;

        sdl::SetAxis(slot->State, static_cast<SDL_GamepadAxis>(event.gaxis.axis), event.gaxis.value);
        SendState(*slot);
    }

    Desktop::GamepadSlot* Desktop::FindGamepad(std::uint32_t id)
    {
        const auto found = std::ranges::find_if(m_gamepads, [id](const GamepadSlot& slot)
        {
            return slot.Gamepad && SDL_GetGamepadID(slot.Gamepad.get()) == id;
        });

        return found != m_gamepads.end() ? &*found : nullptr;
    }

    void Desktop::SendState(const GamepadSlot& slot) const
    {
        GamepadEvent event(static_cast<std::size_t>(&slot - m_gamepads.data()), slot.State);

        int count = 0;
        const std::unique_ptr<SDL_Window*, decltype(&SDL_free)> windows(SDL_GetWindows(&count), SDL_free);

        for (SDL_Window* window : std::span(windows.get(), static_cast<std::size_t>(count)))
        {
            if (const sdl::SDLWindow* ours = sdl::SDLWindow::From(window))
                ours->Send(event);
        }
    }
}
