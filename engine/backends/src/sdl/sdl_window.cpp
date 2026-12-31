#include "sdl_window.hpp"

#include <algorithm>
#include <cmath>

#include <memory>
#include <vector>

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_surface.h>
#include <SDL3/SDL_video.h>

#include "crimson/core/input_names.hpp"
#include "crimson/core/log.hpp"
#include "sdl_input.hpp"

namespace crimson::sdl
{
    // The property of an SDL_Window that has our window
    constexpr const char* kWindowProperty = "crimson.window";

    static SDL_SystemCursor ToSystemCursor(CursorShape shape)
    {
        switch (shape)
        {
            case CursorShape::Arrow:              return SDL_SYSTEM_CURSOR_DEFAULT;
            case CursorShape::TextInput:          return SDL_SYSTEM_CURSOR_TEXT;
            case CursorShape::ResizeAll:          return SDL_SYSTEM_CURSOR_MOVE;
            case CursorShape::ResizeVertical:     return SDL_SYSTEM_CURSOR_NS_RESIZE;
            case CursorShape::ResizeHorizontal:   return SDL_SYSTEM_CURSOR_EW_RESIZE;
            case CursorShape::ResizeDiagonalUp:   return SDL_SYSTEM_CURSOR_NESW_RESIZE;
            case CursorShape::ResizeDiagonalDown: return SDL_SYSTEM_CURSOR_NWSE_RESIZE;
            case CursorShape::Hand:               return SDL_SYSTEM_CURSOR_POINTER;
            case CursorShape::NotAllowed:         return SDL_SYSTEM_CURSOR_NOT_ALLOWED;
        }

        return SDL_SYSTEM_CURSOR_DEFAULT;
    }

    // Whether the key types something that can be seen. The others are numbers with a bit of SDL's in them, or control
    // characters, and U+FFFD is a key that types several characters.
    static bool IsPrintable(SDL_Keycode keycode)
    {
        return keycode > SDLK_SPACE && keycode != SDLK_DELETE && keycode != 0xFFFD && !(keycode & (SDLK_SCANCODE_MASK | SDLK_EXTENDED_MASK));
    }

    glm::uvec2 PixelSizeOf(SDL_Window* window)
    {
        int width = 0, height = 0;
        SDL_GetWindowSizeInPixels(window, &width, &height);
        return { static_cast<uint32_t>(width), static_cast<uint32_t>(height) };
    }

    SDLWindow::SDLWindow(const WindowData& data, SDL_WindowFlags flags)
        : m_window(SDL_CreateWindow(data.Title.c_str(), static_cast<int>(data.Width), static_cast<int>(data.Height), SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | flags))
    {
        if (!m_window)
            Fail("Can't open a window");

        if (!SDL_SetPointerProperty(SDL_GetWindowProperties(m_window.get()), kWindowProperty, this))
            Fail("Can't find the window again");

        for (std::size_t shape = 0; shape < kCursorShapeCount; ++shape)
            m_cursors[shape].reset(SDL_CreateSystemCursor(ToSystemCursor(static_cast<CursorShape>(shape))));
    }

    SDLWindow::~SDLWindow()
    {
        if (m_close)
            m_close();
    }

    SDLWindow* SDLWindow::From(SDL_Window* window)
    {
        return static_cast<SDLWindow*>(SDL_GetPointerProperty(SDL_GetWindowProperties(window), kWindowProperty, nullptr));
    }

    void SDLWindow::Send(WindowEvent& event) const
    {
        if (m_callback)
            m_callback(event);
    }

    void SDLWindow::Handle(const SDL_Event& event)
    {
        switch (event.type)
        {
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            {
                WindowCloseEvent close;
                Send(close);
                break;
            }
            case SDL_EVENT_WINDOW_RESIZED:
            {
                WindowResizeEvent resize(static_cast<uint32_t>(event.window.data1), static_cast<uint32_t>(event.window.data2));
                Send(resize);
                break;
            }
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
            case SDL_EVENT_WINDOW_FOCUS_LOST:
            {
                // SDL lets go of the keys itself, but not of the mouse buttons
                if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST)
                    ReleaseAll();

                WindowFocusEvent focus(event.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
                Send(focus);
                break;
            }
            // Entering needs no event, as the first move shows where the cursor is
            case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            {
                MouseLeaveEvent leave;
                Send(leave);
                break;
            }
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                OnKey(event.key);
                break;
            case SDL_EVENT_TEXT_INPUT:
            {
                TextInputEvent text(event.text.text);
                Send(text);
                break;
            }
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                OnMouseButton(event.button);
                break;
            case SDL_EVENT_MOUSE_MOTION:
            {
                MouseMoveEvent move({ event.motion.x, event.motion.y }, { event.motion.xrel, event.motion.yrel });
                Send(move);
                break;
            }
            case SDL_EVENT_MOUSE_WHEEL:
            {
                MouseScrollEvent scroll({ event.wheel.x, event.wheel.y });
                Send(scroll);
                break;
            }
            default:
                break;
        }
    }

    void SDLWindow::OnKey(const SDL_KeyboardEvent& key)
    {
        const std::optional<KeyPosition> position = ToKeyPosition(key.scancode);
        if (!position)
            return;

        const KeyModifiers modifiers = ToModifiers(key.mod);

        if (key.down)
        {
            // A repeat finds what the key was at first
            const auto held = m_heldKeys.try_emplace(*position, ToKey(key.key)).first;
            KeyPressEvent press(*position, held->second, modifiers, key.repeat);
            Send(press);
        }
        else
        {
            Release(*position, modifiers);
        }
    }

    void SDLWindow::OnMouseButton(const SDL_MouseButtonEvent& button)
    {
        const std::optional<MouseButton> which = ToMouseButton(button.button);
        if (!which)
            return;

        const KeyModifiers modifiers = ToModifiers(SDL_GetModState());

        if (button.down)
        {
            m_heldButtons.insert(*which);
            MouseButtonPressEvent press(*which, modifiers);
            Send(press);
        }
        else
        {
            Release(*which, modifiers);
        }
    }

    void SDLWindow::Release(KeyPosition position, KeyModifiers modifiers)
    {
        const auto held = m_heldKeys.extract(position);
        if (!held)
            return;

        KeyReleaseEvent release(position, held.mapped(), modifiers);
        Send(release);
    }

    void SDLWindow::Release(MouseButton button, KeyModifiers modifiers)
    {
        if (!m_heldButtons.erase(button))
            return;

        MouseButtonReleaseEvent release(button, modifiers);
        Send(release);
    }

    void SDLWindow::ReleaseAll()
    {
        const KeyModifiers modifiers = ToModifiers(SDL_GetModState());

        while (!m_heldKeys.empty())
            Release(m_heldKeys.begin()->first, modifiers);
        while (!m_heldButtons.empty())
            Release(*m_heldButtons.begin(), modifiers);
    }

    void SDLWindow::Show()
    {
        Expect(SDL_ShowWindow(m_window.get()), "Can't show the window");
    }

    uint32_t SDLWindow::Width() const
    {
        int width = 0;
        SDL_GetWindowSize(m_window.get(), &width, nullptr);
        return static_cast<uint32_t>(width);
    }

    uint32_t SDLWindow::Height() const
    {
        int height = 0;
        SDL_GetWindowSize(m_window.get(), nullptr, &height);
        return static_cast<uint32_t>(height);
    }

    void SDLWindow::SetTitle(const std::string& title)
    {
        Expect(SDL_SetWindowTitle(m_window.get(), title.c_str()), "Can't change the title");
    }

    void SDLWindow::SetSize(uint32_t width, uint32_t height)
    {
        Expect(SDL_SetWindowSize(m_window.get(), static_cast<int>(width), static_cast<int>(height)), "Can't change the size");
    }

    void SDLWindow::SetIcon(std::span<const WindowIcon> sizes)
    {
        using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
        std::vector<Surface> surfaces;

        for (const WindowIcon& size : sizes)
        {
            // SDL only reads from it, though it takes it as if it might write
            Surface surface(SDL_CreateSurfaceFrom(static_cast<int>(size.Width), static_cast<int>(size.Height), SDL_PIXELFORMAT_RGBA32,
                                                  const_cast<std::byte*>(size.Pixels.data()), static_cast<int>(size.Width * 4)), SDL_DestroySurface);
            Expect(surface != nullptr, "Can't make the icon");

            if (surface && (surfaces.empty() || SDL_AddSurfaceAlternateImage(surfaces.front().get(), surface.get())))
                surfaces.push_back(std::move(surface));
        }

        // Not on every platform, where the window then keeps what it has
        if (!surfaces.empty() && !SDL_SetWindowIcon(m_window.get(), surfaces.front().get()))
            LOG_WARN("[Window] Can't set the icon: {}", SDL_GetError());
    }

    // The largest the inside of the window can be on its monitor, where the platform can say
    static std::optional<glm::uvec2> LargestSize(SDL_Window* window)
    {
        SDL_Rect screen{};
        if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &screen))
            return std::nullopt;

        // The title bar and the edges, where the platform can say how big they are
        int top = 0, left = 0, bottom = 0, right = 0;
        SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);

        return glm::uvec2(std::max(screen.w - left - right, 0), std::max(screen.h - top - bottom, 0));
    }

    void SDLWindow::FitToScreen(uint32_t width, uint32_t height)
    {
        if (const std::optional<glm::uvec2> largest = LargestSize(m_window.get()))
        {
            const float shrink = std::min({ 1.0f, static_cast<float>(largest->x) / static_cast<float>(width),
                                            static_cast<float>(largest->y) / static_cast<float>(height) });

            width = static_cast<uint32_t>(static_cast<float>(width) * shrink);
            height = static_cast<uint32_t>(static_cast<float>(height) * shrink);
        }

        SetSize(width, height);

        const int centered = static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(SDL_GetDisplayForWindow(m_window.get())));
        // Not where the window system places windows itself, as on Wayland
        SDL_SetWindowPosition(m_window.get(), centered, centered);
    }

    void SDLWindow::SetMinimumSize(uint32_t width, uint32_t height)
    {
        if (const std::optional<glm::uvec2> largest = LargestSize(m_window.get()))
        {
            width = std::min(width, largest->x);
            height = std::min(height, largest->y);
        }

        Expect(SDL_SetWindowMinimumSize(m_window.get(), static_cast<int>(width), static_cast<int>(height)), "Can't limit the size");
    }

    void SDLWindow::Maximize()
    {
        Expect(SDL_MaximizeWindow(m_window.get()), "Can't maximize");
    }

    void SDLWindow::Restore()
    {
        Expect(SDL_RestoreWindow(m_window.get()), "Can't restore");
    }

    bool SDLWindow::IsFocused() const
    {
        return SDL_GetWindowFlags(m_window.get()) & SDL_WINDOW_INPUT_FOCUS;
    }

    bool SDLWindow::IsVisible() const
    {
        return !(SDL_GetWindowFlags(m_window.get()) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED));
    }

    glm::uvec2 SDLWindow::PixelSize() const
    {
        return PixelSizeOf(m_window.get());
    }

    uint32_t SDLWindow::ScreenHeight() const
    {
        // The mode is in the desktop's points, which the density turns into pixels
        const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(m_window.get()));
        return mode ? static_cast<uint32_t>(std::lround(static_cast<float>(mode->h) * mode->pixel_density)) : 0;
    }

    void SDLWindow::SetCursorLocked(bool locked)
    {
        if (locked == IsCursorLocked())
            return;

        if (locked)
        {
            float x = 0.0f, y = 0.0f;
            SDL_GetMouseState(&x, &y);

            // Relative mode alone would let the position in the events move on, though the cursor is hidden
            const SDL_Rect here{ static_cast<int>(x), static_cast<int>(y), 1, 1 };
            Expect(SDL_SetWindowMouseRect(m_window.get(), &here), "Can't keep the cursor in its place");
            Expect(SDL_SetWindowRelativeMouseMode(m_window.get(), true), "Can't lock the cursor");
        }
        else
        {
            // In this order, as SDL puts the cursor back to where the events had it
            Expect(SDL_SetWindowRelativeMouseMode(m_window.get(), false), "Can't unlock the cursor");
            Expect(SDL_SetWindowMouseRect(m_window.get(), nullptr), "Can't let the cursor go");
        }
    }

    bool SDLWindow::IsCursorLocked() const
    {
        return SDL_GetWindowRelativeMouseMode(m_window.get());
    }

    void SDLWindow::SetCursorShape(CursorShape shape)
    {
        // Null would change nothing
        SDL_Cursor* cursor = m_cursors[static_cast<std::size_t>(shape)].get();
        Expect(SDL_SetCursor(cursor ? cursor : SDL_GetDefaultCursor()), "Can't change the cursor");
    }

    void SDLWindow::SetTextInput(std::optional<TextInputArea> area)
    {
        if (!area)
        {
            Expect(SDL_StopTextInput(m_window.get()), "Can't stop text input");
            return;
        }

        const SDL_Rect rect{ static_cast<int>(area->Position.x), static_cast<int>(area->Position.y), 1, static_cast<int>(area->LineHeight) };
        Expect(SDL_SetTextInputArea(m_window.get(), &rect, 0), "Can't place text input");
        Expect(SDL_StartTextInput(m_window.get()), "Can't start text input");
    }

    std::string SDLWindow::GetKeyLabel(KeyPosition position) const
    {
        const SDL_Keycode keycode = SDL_GetKeyFromScancode(ToScancode(position), SDL_KMOD_NONE, false);

        return IsPrintable(keycode) ? SDL_GetKeyName(keycode)
                                  : std::string(EnumNames<KeyPosition>::Values[static_cast<std::size_t>(position)].Label);
    }

    std::string SDLWindow::GetClipboardText() const
    {
        const std::unique_ptr<char, decltype(&SDL_free)> text(SDL_GetClipboardText(), SDL_free);
        return text ? text.get() : std::string();
    }

    void SDLWindow::SetClipboardText(const std::string& text)
    {
        Expect(SDL_SetClipboardText(text.c_str()), "Can't copy to the clipboard");
    }

    OSWindowHandle SDLWindow::GetOSHandle() const
    {
        const SDL_PropertiesID properties = SDL_GetWindowProperties(m_window.get());

        // Only the one of the platform is there
        if (void* window = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr))
            return { WindowSystem::Win32, reinterpret_cast<std::uintptr_t>(window) };
        if (void* window = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr))
            return { WindowSystem::Cocoa, reinterpret_cast<std::uintptr_t>(window) };

        return { WindowSystem::X11, static_cast<std::uintptr_t>(SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0)) };
    }
}
