#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include <crimson/core/input_names.hpp>
#include <crimson/core/window.hpp>

namespace crimson::tests
{
    // A Window without a screen or a GPU, for what only needs to talk to one: it keeps the clipboard text, the cursor
    // shape, the size and where text is typed as it is given them, and it can't make a graphics backend
    class FakeWindow : public Window
    {
    public:
        void SetEventCallback(EventCallback) override {}
        void Show() override {}
        uint32_t Width() const override { return m_width; }
        uint32_t Height() const override { return m_height; }

        void SetTitle(const std::string& title) override { Title = title; }
        void SetSize(uint32_t width, uint32_t height) override { m_width = width; m_height = height; }

        void FitToScreen(uint32_t width, uint32_t height) override { SetSize(width, height); }
        void SetMinimumSize(uint32_t width, uint32_t height) override { MinimumSize = { width, height }; }
        void SetIcon(std::span<const WindowIcon> sizes) override {}

        void Maximize() override {}
        void Restore() override {}

        [[nodiscard]] bool IsFocused() const override { return true; }
        [[nodiscard]] bool IsVisible() const override { return true; }
        [[nodiscard]] glm::uvec2 PixelSize() const override { return { m_width, m_height }; }
        [[nodiscard]] uint32_t ScreenHeight() const override { return 1080; }

        void SetCursorLocked(bool locked) override { m_cursorLocked = locked; }
        [[nodiscard]] bool IsCursorLocked() const override { return m_cursorLocked; }

        void SetCursorShape(CursorShape shape) override { Shape = shape; }

        void SetTextInput(std::optional<TextInputArea> area) override { TextInput = area; }

        [[nodiscard]] std::string GetKeyLabel(KeyPosition position) const override
        {
            const auto found = KeyLabels.find(position);
            return found != KeyLabels.end() ? found->second : std::string(EnumNames<KeyPosition>::Values[static_cast<size_t>(position)].Label);
        }

        [[nodiscard]] std::string GetClipboardText() const override { return Clipboard; }
        void SetClipboardText(const std::string& text) override { Clipboard = text; }

        [[nodiscard]] OSWindowHandle GetOSHandle() const override { return { WindowSystem::Win32, 0 }; }

        std::string Title;
        glm::uvec2 MinimumSize{ 0 };
        std::string Clipboard;
        CursorShape Shape = CursorShape::Arrow;
        std::optional<TextInputArea> TextInput;       // none while no text is wanted
        std::map<KeyPosition, std::string> KeyLabels; // of a layout, where it isn't the US one
    private:
        uint32_t m_width = 800;
        uint32_t m_height = 600;
        bool m_cursorLocked = false;
    };
}
