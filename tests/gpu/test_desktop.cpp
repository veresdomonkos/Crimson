#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>

#include <crimson/backends/desktop.hpp>
#include <crimson/core/input.hpp>

#include "gpu/gpu_test.hpp"

using namespace crimson;
using namespace crimson::tests;

namespace
{
    struct HeardKey
    {
        KeyPosition Position;
        std::optional<Key> What;
        bool Down;

        bool operator==(const HeardKey&) const = default;
    };

    // What a window was told
    struct Heard
    {
        std::vector<HeardKey> Keys;
        std::vector<std::pair<MouseButton, bool>> Buttons; // and whether it went down
        Input State;
        bool HeldWithoutFocus = false; // whether the right button was still down when the focus went
        std::vector<std::pair<std::size_t, GamepadState>> Gamepads;

        explicit Heard(Window& window)
        {
            window.SetEventCallback([this](Event& event)
            {
                State.OnEvent(event);

                EventDispatcher dispatcher(event);
                dispatcher.Dispatch<KeyPressEvent>([this](KeyPressEvent& key) { Keys.push_back({ key.GetPosition(), key.GetKey(), true }); return false; });
                dispatcher.Dispatch<KeyReleaseEvent>([this](KeyReleaseEvent& key) { Keys.push_back({ key.GetPosition(), key.GetKey(), false }); return false; });
                dispatcher.Dispatch<MouseButtonPressEvent>([this](MouseButtonPressEvent& press) { Buttons.emplace_back(press.GetButton(), true); return false; });
                dispatcher.Dispatch<MouseButtonReleaseEvent>([this](MouseButtonReleaseEvent& release) { Buttons.emplace_back(release.GetButton(), false); return false; });
                dispatcher.Dispatch<WindowFocusEvent>([this](WindowFocusEvent& focus)
                {
                    HeldWithoutFocus |= !focus.IsFocused() && State.IsMouseButtonDown(MouseButton::Right);
                    return false;
                });
                dispatcher.Dispatch<GamepadEvent>([this](GamepadEvent& pad) { Gamepads.emplace_back(pad.GetIndex(), pad.GetState()); return false; });
            });
        }
    };

    // SDL's window of one of ours. The title is the only thing both sides know.
    SDL_WindowID IdOf(Window& window, const char* title)
    {
        window.SetTitle(title);

        int count = 0;
        const std::unique_ptr<SDL_Window*, decltype(&SDL_free)> windows(SDL_GetWindows(&count), SDL_free);
        for (int index = 0; index < count; ++index)
        {
            if (std::string_view(SDL_GetWindowTitle(windows.get()[index])) == title)
                return SDL_GetWindowID(windows.get()[index]);
        }

        FAIL("SDL has no window '" << title << "'");
        return 0;
    }

    void PushKey(SDL_WindowID window, SDL_Scancode scancode, SDL_Keycode keycode, bool down)
    {
        SDL_Event event{};
        event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.windowID = window;
        event.key.scancode = scancode;
        event.key.key = keycode;
        event.key.down = down;
        REQUIRE(SDL_PushEvent(&event));
    }

    void PushRightButton(SDL_WindowID window, bool down)
    {
        SDL_Event event{};
        event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        event.button.windowID = window;
        event.button.button = SDL_BUTTON_RIGHT;
        event.button.down = down;
        REQUIRE(SDL_PushEvent(&event));
    }

    void PushFocusLoss(SDL_WindowID window)
    {
        SDL_Event event{};
        event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
        event.window.windowID = window;
        REQUIRE(SDL_PushEvent(&event));
    }

    // A PS5 controller that only exists in SDL
    class VirtualGamepad
    {
    public:
        VirtualGamepad()
        {
            SDL_VirtualJoystickDesc desc;
            SDL_INIT_INTERFACE(&desc);
            desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
            desc.vendor_id = 0x054c;
            desc.product_id = 0x0ce6;
            desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
            desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
            desc.name = "Crimson test gamepad";

            m_id = SDL_AttachVirtualJoystick(&desc);
            REQUIRE(m_id != 0);
            m_joystick = SDL_OpenJoystick(m_id);
            REQUIRE(m_joystick);
        }

        ~VirtualGamepad() { TakeOut(); }

        VirtualGamepad(const VirtualGamepad&) = delete;
        VirtualGamepad& operator=(const VirtualGamepad&) = delete;

        // SDL only looks at what was set when it updates
        void Set(SDL_GamepadButton button, bool down)
        {
            REQUIRE(SDL_SetJoystickVirtualButton(m_joystick, button, down));
            SDL_UpdateJoysticks();
        }

        void TakeOut()
        {
            if (!m_joystick)
                return;

            SDL_CloseJoystick(std::exchange(m_joystick, nullptr));
            SDL_DetachVirtualJoystick(m_id);
        }
    private:
        SDL_JoystickID m_id = 0;
        SDL_Joystick* m_joystick = nullptr;
    };
}

TEST_CASE("A key that is released is the one that was pressed, though the layout was switched in between", "[desktop]")
{
    ShutdownGpu();
    const backends::Display display = TestDesktop().OpenDisplay(SelectedBackend(), WindowData{ "Test", 320, 240 });
    TestDesktop().PollEvents();

    const Heard heard(*display.Window);
    const SDL_WindowID id = IdOf(*display.Window, "Layout");

    PushKey(id, SDL_SCANCODE_Y, SDLK_Z, true);
    PushKey(id, SDL_SCANCODE_Y, SDLK_Y, false);
    PushKey(id, SDL_SCANCODE_MUTE, SDLK_MUTE, true); // no key of ours
    TestDesktop().PollEvents();

    CHECK(heard.Keys == std::vector<HeardKey>{ { KeyPosition::Y, Key::Z, true }, { KeyPosition::Y, Key::Z, false } });
}

TEST_CASE("What is held is let go once when the window loses focus", "[desktop]")
{
    ShutdownGpu();
    const backends::Display display = TestDesktop().OpenDisplay(SelectedBackend(), WindowData{ "Test", 320, 240 });
    TestDesktop().PollEvents();

    Heard heard(*display.Window);
    const SDL_WindowID id = IdOf(*display.Window, "Focus");

    PushRightButton(id, true);
    PushKey(id, SDL_SCANCODE_W, SDLK_W, true);
    PushKey(id, SDL_SCANCODE_LEFTBRACKET, 0x0151, true); // an accented letter, which has no Key
    PushFocusLoss(id);
    TestDesktop().PollEvents();

    const std::vector<std::pair<MouseButton, bool>> buttons{ { MouseButton::Right, true }, { MouseButton::Right, false } };
    CHECK(heard.Buttons == buttons);
    CHECK_FALSE(heard.HeldWithoutFocus);
    CHECK_FALSE(heard.State.IsMouseButtonDown(MouseButton::Right));
    CHECK_FALSE(heard.State.IsKeyDown(KeyPosition::W));
    CHECK_FALSE(heard.State.IsKeyDown(KeyPosition::LeftBracket));
    CHECK(heard.Keys.size() == 4);

    // SDL's own releases come late
    PushRightButton(id, false);
    PushKey(id, SDL_SCANCODE_W, SDLK_W, false);
    TestDesktop().PollEvents();
    CHECK(heard.Buttons == buttons);
    CHECK(heard.Keys.size() == 4);

    PushRightButton(id, true);
    PushRightButton(id, false);
    TestDesktop().PollEvents();
    CHECK(heard.Buttons.size() == 4);
}

TEST_CASE("Each window gets only its own keys, and one without a callback drops them", "[desktop]")
{
    ShutdownGpu();
    const backends::Display first = TestDesktop().OpenDisplay(SelectedBackend(), WindowData{ "Test", 320, 240 });
    const backends::Display second = TestDesktop().OpenDisplay(SelectedBackend(), WindowData{ "Test", 320, 240 });
    TestDesktop().PollEvents();

    // A focus that really changes meanwhile would let go of the keys
    SDL_SetEventEnabled(SDL_EVENT_WINDOW_FOCUS_LOST, false);

    const Heard inFirst(*first.Window);
    const Heard inSecond(*second.Window);
    const SDL_WindowID firstId = IdOf(*first.Window, "First");
    const SDL_WindowID secondId = IdOf(*second.Window, "Second");

    PushKey(firstId, SDL_SCANCODE_A, SDLK_A, true);
    PushKey(secondId, SDL_SCANCODE_B, SDLK_B, true);
    TestDesktop().PollEvents();

    CHECK(inFirst.Keys == std::vector<HeardKey>{ { KeyPosition::A, Key::A, true } });
    CHECK(inSecond.Keys == std::vector<HeardKey>{ { KeyPosition::B, Key::B, true } });

    second.Window->SetEventCallback({});
    PushKey(secondId, SDL_SCANCODE_B, SDLK_B, false);
    TestDesktop().PollEvents();
    CHECK(inFirst.Keys.size() == 1);
    CHECK(inSecond.Keys.size() == 1);

    SDL_SetEventEnabled(SDL_EVENT_WINDOW_FOCUS_LOST, true);
}

TEST_CASE("A gamepad is noticed, heard and let go", "[desktop]")
{
    // The window may not be the focused one while the tests run
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");

    TestDesktop().PollEvents();
    const Heard heard(GpuWindow());

    VirtualGamepad gamepad;
    TestDesktop().PollEvents();
    REQUIRE(heard.Gamepads.size() == 1);
    const auto [index, connected] = heard.Gamepads.back();
    CHECK(connected == GamepadState{ .Device = InputDevice::PlayStation });

    // Up again before anyone asks
    gamepad.Set(SDL_GAMEPAD_BUTTON_SOUTH, true);
    gamepad.Set(SDL_GAMEPAD_BUTTON_SOUTH, false);
    TestDesktop().PollEvents();
    REQUIRE(heard.Gamepads.size() == 3);
    CHECK(heard.Gamepads[1].second.IsDown(GamepadButton::South));
    CHECK_FALSE(heard.Gamepads[2].second.IsDown(GamepadButton::South));

    gamepad.Set(SDL_GAMEPAD_BUTTON_EAST, true);
    TestDesktop().PollEvents();
    CHECK(heard.Gamepads.back().second.IsDown(GamepadButton::East));

    gamepad.TakeOut();
    TestDesktop().PollEvents();
    CHECK(heard.Gamepads.back() == std::pair(index, GamepadState{}));

    GpuWindow().SetEventCallback({});
    SDL_ResetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS);
}

TEST_CASE("Nothing is drawn to a minimized window, and one that was maximized gets the size it is given", "[desktop]")
{
    Window& window = GpuWindow();
    const Renderer& renderer = *Gpu().Renderer;
    SDL_Window* sdlWindow = SDL_GetWindowFromID(IdOf(window, "Sizes"));
    REQUIRE(renderer.CanRender());

    SDL_MinimizeWindow(sdlWindow);
    SDL_SyncWindow(sdlWindow);
    if (!(SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_MINIMIZED))
        SKIP("No window manager to minimize the window");

    CHECK_FALSE(renderer.CanRender());
    window.Restore();
    SDL_SyncWindow(sdlWindow);
    CHECK(renderer.CanRender());

    window.Maximize();
    SDL_SyncWindow(sdlWindow);
    CHECK(window.Width() > 400);

    // As the editor does when a project is closed
    window.Restore();
    window.SetSize(400, 300);
    SDL_SyncWindow(sdlWindow);
    CHECK(window.Width() == 400);
    CHECK(window.Height() == 300);

    window.SetSize(320, 240);
}

TEST_CASE("A window still works after the desktop that opened it is gone", "[desktop]")
{
    ShutdownGpu();

    {
        const backends::Display display = TestDesktop().OpenDisplay(SelectedBackend(), WindowData{ "Test", 320, 240 });
        EndDesktop();

        display.Window->SetClipboardText("still here");
        CHECK(display.Window->GetClipboardText() == "still here");
        CHECK(display.Graphics->Renderer->CanRender());
    }

    StartDesktop();
}
