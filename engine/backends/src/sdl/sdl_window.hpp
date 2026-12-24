#pragma once

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>

// Before SDL's, which declares Vulkan's types itself otherwise
#include <vulkan/vulkan.h>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_video.h>

#include "crimson/core/window.hpp"
#include "crimson/renderer/graphics_api.hpp"
#include "sdl_runtime.hpp"
#include "window_graphics.hpp"

namespace crimson::sdl
{
    class SDLWindow : public Window, public WindowGraphics
    {
    public:
        // Opens a window made for the API, as OpenGL needs a context and Vulkan has none. It throws when it can't.
        SDLWindow(std::shared_ptr<SDLRuntime> runtime, GraphicsApi api, const WindowData& data);

        // The window that SDL's belongs to, or null for one that isn't ours
        [[nodiscard]] static SDLWindow* From(SDL_Window* window);

        // Sends what one of the window's own SDL events means
        void Handle(const SDL_Event& event);
        void Send(Event& event) const;

        void SetEventCallback(EventCallback callback) override { m_callback = std::move(callback); }

        [[nodiscard]] uint32_t Width() const override;
        [[nodiscard]] uint32_t Height() const override;

        void SetTitle(const std::string& title) override;
        void SetSize(uint32_t width, uint32_t height) override;
        void Maximize() override;
        void Restore() override;
        [[nodiscard]] bool IsFocused() const override;
        [[nodiscard]] float GetContentScale() const override;

        void SetCursorLocked(bool locked) override;
        [[nodiscard]] bool IsCursorLocked() const override;
        void SetCursorShape(CursorShape shape) override;

        void SetTextInput(std::optional<TextInputArea> area) override;
        [[nodiscard]] std::string GetKeyLabel(KeyPosition position) const override;

        [[nodiscard]] std::string GetClipboardText() const override;
        void SetClipboardText(const std::string& text) override;

        [[nodiscard]] OSWindowHandle GetOSHandle() const override;

        // WindowGraphics
        [[nodiscard]] std::vector<const char*> GetVulkanInstanceExtensions() const override;
        [[nodiscard]] VkSurfaceKHR CreateVulkanSurface(VkInstance instance) const override;
        void MakeContextCurrent() override;
        void SetSwapInterval(int interval) override;
        void SwapBuffers() override;
        [[nodiscard]] glm::uvec2 GetFramebufferSize() const override;
        [[nodiscard]] GLLoader GetGLLoader() const override;
    private:
        void OnKey(const SDL_KeyboardEvent& key);
        void OnMouseButton(const SDL_MouseButtonEvent& button);

        // These send the release of what is held, and nothing for what isn't, so each press has one release
        void Release(KeyPosition position, KeyModifiers modifiers);
        void Release(MouseButton button, KeyModifiers modifiers);
        void ReleaseAll();
    private:
        struct Destroy
        {
            void operator()(SDL_Window* window) const { SDL_DestroyWindow(window); }
            void operator()(SDL_GLContext context) const { SDL_GL_DestroyContext(context); }
            void operator()(SDL_Cursor* cursor) const { SDL_DestroyCursor(cursor); }
        };

        static constexpr std::size_t kCursorShapeCount = static_cast<std::size_t>(CursorShape::NotAllowed) + 1;

        // In the order they are made, as SDL has to outlive the window, and the window its context
        std::shared_ptr<SDLRuntime> m_runtime;
        std::unique_ptr<SDL_Window, Destroy> m_window;
        std::unique_ptr<SDL_GLContextState, Destroy> m_context; // null with Vulkan

        // A shape the platform has no cursor for stays null
        std::array<std::unique_ptr<SDL_Cursor, Destroy>, kCursorShapeCount> m_cursors;

        EventCallback m_callback;

        // The keys that are held, with what each was when it was pressed. SDL looks it up again for the release, so a layout
        // switched in between would leave the old key down for whoever listens.
        std::map<KeyPosition, std::optional<Key>> m_heldKeys;
        std::set<MouseButton> m_heldButtons;
    };
}
