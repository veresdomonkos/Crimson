#include "crimson/backends/sdl_desktop.hpp"

#include <algorithm>
#include <format>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

// Before SDL's, which declares Vulkan's types itself otherwise
#include "vulkan/vulkan_device.hpp"
#include "vulkan/vulkan_renderer.hpp"
#include "vulkan/vulkan_resource_manager.hpp"

#include "opengl/opengl_device.hpp"
#include "opengl/opengl_renderer.hpp"
#include "opengl/opengl_resource_manager.hpp"

#include "sdl_window.hpp"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_vulkan.h>

#include "crimson/core/log.hpp"
#include "crimson/core/profiler.hpp"
#include "sdl_input.hpp"
#include "sdl_opengl_context.hpp"
#include "sdl_runtime.hpp"

namespace crimson::backends
{
    SDLDesktop::SDLDesktop(const std::vector<GraphicsApi>& apis, WindowMode mode)
        : m_mode(mode), m_runtime(std::make_unique<sdl::SDLRuntime>())
    {
        std::string reasons;

        for (const GraphicsApi api : apis)
        {
            const char* name = api == GraphicsApi::Vulkan ? "Vulkan" : "OpenGL";

            try
            {
                switch (api)
                {
                    case GraphicsApi::Vulkan: StartVulkan(); break;
                    case GraphicsApi::OpenGL: StartOpenGL(); break;
                }

                return;
            }
            catch (const std::exception& error)
            {
                LOG_ERROR("[Desktop] {} couldn't start: {}", name, error.what());
                reasons += std::format(" {}: {}.", name, error.what());
            }
        }

        throw std::runtime_error("No graphics API could start." + reasons);
    }

    SDLDesktop::~SDLDesktop() = default;

    void SDLDesktop::StartVulkan()
    {
        vulkan::VulkanPresentSupport present;

        if (m_mode == WindowMode::Visible)
        {
            // In this order, as SDL can only say what it needs once the library is loaded
            if (!SDL_Vulkan_LoadLibrary(nullptr))
                sdl::Fail("Can't load Vulkan");

            Uint32 count = 0;
            const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&count);
            if (!extensions)
                sdl::Fail("Can't get the Vulkan extensions of the desktop");

            present = { { extensions, extensions + count }, SDL_Vulkan_GetPresentationSupport };
        }

        auto device = std::make_unique<vulkan::VulkanDevice>(present);
        auto resources = std::make_unique<vulkan::VulkanResourceManager>(*device);
        auto renderer = std::make_unique<vulkan::VulkanRenderer>(*device, *resources);

        m_windowFlags = m_mode == WindowMode::Visible ? SDL_WINDOW_VULKAN : 0;
        m_createSurface = [device = device.get(), resources = resources.get(), mode = m_mode](SDL_Window* window)
        {
            vk::raii::SurfaceKHR windowSurface{ nullptr };

            if (mode == WindowMode::Visible)
            {
                VkSurfaceKHR created = VK_NULL_HANDLE;
                if (!SDL_Vulkan_CreateSurface(window, static_cast<VkInstance>(*device->GetInstance()), nullptr, &created))
                    sdl::Fail("Can't make a Vulkan surface");

                windowSurface = vk::raii::SurfaceKHR(device->GetInstance(), created);
            }

            const Surface surface = resources->CreateSurface(std::move(windowSurface), sdl::PixelSizeOf(window));
            return CreatedSurface{ surface, [resources, handle = surface.Handle()] { resources->DestroySurface(handle); } };
        };

        m_graphics = { GraphicsApi::Vulkan, std::move(device), std::move(resources), std::move(renderer) };
    }

    void SDLDesktop::StartOpenGL()
    {
        auto context = std::make_unique<sdl::SDLOpenGLContext>();
        const SDL_GLContext borrowed = context->Get();

        auto device = std::make_unique<opengl::OpenGLDevice>(std::move(context));
        auto resources = std::make_unique<opengl::OpenGLResourceManager>();
        auto renderer = std::make_unique<opengl::OpenGLRenderer>(*device, *resources);

        m_windowFlags = m_mode == WindowMode::Visible ? SDL_WINDOW_OPENGL : 0;
        m_createSurface = [device = device.get(), resources = resources.get(), borrowed, mode = m_mode](SDL_Window* window)
        {
            opengl::OpenGLSurface presented;

            if (mode == WindowMode::Visible)
            {
                presented.MakeCurrent = [window, borrowed]
                {
                    // A change of window takes time, and most passes draw to the one that is current
                    if (SDL_GL_GetCurrentWindow() != window)
                        sdl::Expect(SDL_GL_MakeCurrent(window, borrowed), "Can't draw to the window");
                };
                presented.Swap = [window, applied = std::optional<VSync>()](VSync vsync) mutable
                {
                    // Each window has its own swap interval, and this one is current, as only that can be swapped
                    if (applied != vsync)
                    {
                        applied = vsync;

                        // Not an error, as a driver may decide it alone
                        if (!SDL_GL_SetSwapInterval(vsync == VSync::On ? 1 : 0))
                            LOG_WARN("[Window] Can't change the swap interval: {}", SDL_GetError());
                    }

                    sdl::Expect(SDL_GL_SwapWindow(window), "Can't show the frame");
                };

                // A window that can't be drawn to fails as it opens, and not at its first frame
                if (!SDL_GL_MakeCurrent(window, borrowed))
                    sdl::Fail("Can't draw to the window with OpenGL");
            }

            const Surface surface = resources->CreateSurface(std::move(presented), sdl::PixelSizeOf(window));

            return CreatedSurface{ surface, [device, resources, handle = surface.Handle()]
            {
                // The window that closes may be the current one, and there has to be one after it
                device->GetContext().MakeCurrent();
                resources->DestroySurface(handle);
            } };
        };

        m_graphics = { GraphicsApi::OpenGL, std::move(device), std::move(resources), std::move(renderer) };
    }

    void SDLDesktop::CloseGamepad::operator()(SDL_Gamepad* gamepad) const
    {
        SDL_CloseGamepad(gamepad);
    }

    OpenedWindow SDLDesktop::OpenWindow(const WindowData& data)
    {
        std::unique_ptr<sdl::SDLWindow> window = m_mode == WindowMode::Hidden
            ? std::make_unique<sdl::SDLHiddenWindow>(data)
            : std::make_unique<sdl::SDLWindow>(data, m_windowFlags);

        if (data.Place)
            data.Place(*window);

        CreatedSurface created = m_createSurface(window->Get());
        window->SetCloseCallback(std::move(created.Remove));

        return { std::move(window), created.Surface };
    }

    void SDLDesktop::PollEvents()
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

    void SDLDesktop::OnGamepadAdded(const SDL_Event& event)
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

    void SDLDesktop::OnGamepadRemoved(const SDL_Event& event)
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
    void SDLDesktop::OnGamepadButton(const SDL_Event& event)
    {
        GamepadSlot* slot = FindGamepad(event.gbutton.which);
        const std::optional<GamepadButton> button = sdl::ToGamepadButton(static_cast<SDL_GamepadButton>(event.gbutton.button));
        if (!slot || !button)
            return;

        slot->State.Buttons.set(static_cast<std::size_t>(*button), event.gbutton.down);
        SendState(*slot);
    }

    void SDLDesktop::OnGamepadAxis(const SDL_Event& event)
    {
        GamepadSlot* slot = FindGamepad(event.gaxis.which);
        if (!slot)
            return;

        sdl::SetAxis(slot->State, static_cast<SDL_GamepadAxis>(event.gaxis.axis), event.gaxis.value);
        SendState(*slot);
    }

    SDLDesktop::GamepadSlot* SDLDesktop::FindGamepad(std::uint32_t id)
    {
        const auto found = std::ranges::find_if(m_gamepads, [id](const GamepadSlot& slot)
        {
            return slot.Gamepad && SDL_GetGamepadID(slot.Gamepad.get()) == id;
        });

        return found != m_gamepads.end() ? &*found : nullptr;
    }

    void SDLDesktop::SendState(const GamepadSlot& slot) const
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
