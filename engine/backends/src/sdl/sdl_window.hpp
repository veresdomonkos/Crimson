#pragma once

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_video.h>

#include "crimson/core/window.hpp"
#include "sdl_utils.hpp"

namespace crimson::sdl
{
    // The size of what is drawn to
    [[nodiscard]] glm::uvec2 PixelSizeOf(SDL_Window* window);

    class SDLWindow : public Window
    {
    public:
        // The flags are those of the graphics that draw to it. It throws when it can't.
        SDLWindow(const WindowData& data, SDL_WindowFlags flags);
        ~SDLWindow() override;

        [[nodiscard]] SDL_Window* Get() const { return m_window.get(); }

        // Called before the window closes, while there still is one
        void SetCloseCallback(std::function<void()> callback) { m_close = std::move(callback); }

        // The window that SDL's belongs to, or null for one that isn't ours
        [[nodiscard]] static SDLWindow* From(SDL_Window* window);

        // Sends what one of the window's own SDL events means
        void Handle(const SDL_Event& event);
        void Send(WindowEvent& event) const;

        void SetEventCallback(EventCallback callback) override { m_callback = std::move(callback); }

        void Show() override;

        [[nodiscard]] uint32_t Width() const override;
        [[nodiscard]] uint32_t Height() const override;

        void SetTitle(const std::string& title) override;
        void SetSize(uint32_t width, uint32_t height) override;
        void FitToScreen(uint32_t width, uint32_t height) override;
        void SetMinimumSize(uint32_t width, uint32_t height) override;
        void SetIcon(std::span<const WindowIcon> sizes) override;
        void Maximize() override;
        void Restore() override;
        [[nodiscard]] bool IsFocused() const override;
        [[nodiscard]] bool IsVisible() const override;
        [[nodiscard]] glm::uvec2 PixelSize() const override;
        [[nodiscard]] uint32_t ScreenHeight() const override;

        void SetCursorLocked(bool locked) override;
        [[nodiscard]] bool IsCursorLocked() const override;
        void SetCursorShape(CursorShape shape) override;

        void SetTextInput(std::optional<TextInputArea> area) override;
        [[nodiscard]] std::string GetKeyLabel(KeyPosition position) const override;

        [[nodiscard]] std::string GetClipboardText() const override;
        void SetClipboardText(const std::string& text) override;

        [[nodiscard]] OSWindowHandle GetOSHandle() const override;
    private:
        void OnKey(const SDL_KeyboardEvent& key);
        void OnMouseButton(const SDL_MouseButtonEvent& button);

        // These send the release of what is held, and nothing for what isn't, so each press has one release
        void Release(KeyPosition position, KeyModifiers modifiers);
        void Release(MouseButton button, KeyModifiers modifiers);
        void ReleaseAll();
    private:
        static constexpr std::size_t kCursorShapeCount = static_cast<std::size_t>(CursorShape::NotAllowed) + 1;

        std::unique_ptr<SDL_Window, Destroy> m_window;
        std::function<void()> m_close;

        // A shape the platform has no cursor for stays null
        std::array<std::unique_ptr<SDL_Cursor, Destroy>, kCursorShapeCount> m_cursors;

        EventCallback m_callback;

        // The keys that are held, with what each was when it was pressed. SDL looks it up again for the release, so a layout
        // switched in between would leave the old key down for whoever listens.
        std::map<KeyPosition, std::optional<Key>> m_heldKeys;
        std::set<MouseButton> m_heldButtons;
    };

    // What differs for a window that is never shown
    class SDLHiddenWindow final : public SDLWindow
    {
    public:
        explicit SDLHiddenWindow(const WindowData& data) : SDLWindow(data, 0) {}

        void Show() override {}

        // Not the monitor's, so that what is drawn doesn't depend on the machine
        [[nodiscard]] uint32_t ScreenHeight() const override { return 1080; }

        // Its own, so that the user's stays as it is
        [[nodiscard]] std::string GetClipboardText() const override { return m_clipboard; }
        void SetClipboardText(const std::string& text) override { m_clipboard = text; }
    private:
        std::string m_clipboard;
    };
}
