#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>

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
    const OpenedWindow window = OpenTestWindow();
    TestDesktop().PollEvents();

    const Heard heard(*window.Window);
    const SDL_WindowID id = SDL_GetWindowID(SDLWindowOf(*window.Window));

    PushKey(id, SDL_SCANCODE_Y, SDLK_Z, true);
    PushKey(id, SDL_SCANCODE_Y, SDLK_Y, false);
    PushKey(id, SDL_SCANCODE_MUTE, SDLK_MUTE, true); // no key of ours
    TestDesktop().PollEvents();

    CHECK(heard.Keys == std::vector<HeardKey>{ { KeyPosition::Y, Key::Z, true }, { KeyPosition::Y, Key::Z, false } });
}

TEST_CASE("What is held is let go once when the window loses focus", "[desktop]")
{
    const OpenedWindow window = OpenTestWindow();
    TestDesktop().PollEvents();

    Heard heard(*window.Window);
    const SDL_WindowID id = SDL_GetWindowID(SDLWindowOf(*window.Window));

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
    const OpenedWindow first = OpenTestWindow();
    const OpenedWindow second = OpenTestWindow();
    TestDesktop().PollEvents();

    // A focus that really changes meanwhile would let go of the keys
    SDL_SetEventEnabled(SDL_EVENT_WINDOW_FOCUS_LOST, false);

    const Heard inFirst(*first.Window);
    const Heard inSecond(*second.Window);
    const SDL_WindowID firstId = SDL_GetWindowID(SDLWindowOf(*first.Window));
    const SDL_WindowID secondId = SDL_GetWindowID(SDLWindowOf(*second.Window));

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

    const OpenedWindow window = OpenTestWindow();
    TestDesktop().PollEvents();
    const Heard heard(*window.Window);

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

    window.Window->SetEventCallback({});
    SDL_ResetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS);
}

namespace
{
    constexpr glm::ivec3 kBlack(0, 0, 0);
    constexpr glm::ivec3 kRed(255, 0, 0);
    constexpr glm::ivec3 kGreen(0, 255, 0);
    constexpr glm::ivec3 kBlue(0, 0, 255);

    constexpr glm::uvec2 kWindowSize(320, 240);

    PassInfo ClearTo(TextureHandle target, const glm::ivec3& color)
    {
        return { .Colors = { target }, .Clear = { .Flags = ClearFlags::Color, .Color = glm::vec4(glm::vec3(color) / 255.0f, 1.0f) } };
    }
}

// What a shown window holds can't be read back, so these look at hidden ones
TEST_CASE("A frame draws to any number of windows, each with its own picture", "[surfaces]")
{
    if (AreWindowsShown())
        SKIP("Reads back what only a hidden window has");

    const OpenedWindow first = OpenTestWindow();
    const OpenedWindow second = TestDesktop().OpenWindow({ "Second", 64, 32 });
    TextureHandle firstBuffer, secondBuffer;

    // More frames than are in flight
    for (int i = 0; i < 3; ++i)
    {
        RenderOneFrame([&](FrameRecorder& frame)
        {
            firstBuffer = frame.Present(first.Surface, first.Window->PixelSize(), VSync::Off);
            secondBuffer = frame.Present(second.Surface, second.Window->PixelSize(), VSync::Off);

            frame.AddPass(ClearTo(firstBuffer, kRed));
            frame.AddPass(ClearTo(secondBuffer, kGreen));

            // Its lower half, which is the first rows of what is read back
            PassInfo half = ClearTo(secondBuffer, kBlue);
            half.Viewport = RenderRect{ 0, 0, 64, 16 };
            frame.AddPass(half);
        });
    }

    CHECK(firstBuffer != secondBuffer);
    CHECK(IsNear(ReadBackBuffer(firstBuffer, kWindowSize).At(160, 120), kRed));

    const Image picture = ReadBackBuffer(secondBuffer, { 64, 32 });
    CHECK(IsNear(picture.At(32, 0), kBlue));
    CHECK(IsNear(picture.At(32, 31), kGreen));
}

TEST_CASE("A frame needs no window", "[surfaces]")
{
    const OffscreenTarget target(8, 8);

    for (int i = 0; i < 3; ++i)
        RenderOneFrame([&](FrameRecorder& frame) { frame.AddPass(ClearTo(target.Color(), kGreen)); });

    CHECK(IsNear(target.Read().At(4, 4), kGreen));
}

TEST_CASE("A surface that is presented and not drawn to is black", "[surfaces]")
{
    if (AreWindowsShown())
        SKIP("Reads back what only a hidden window has");

    const OpenedWindow window = OpenTestWindow();
    TextureHandle backBuffer;

    RenderOneFrame([&](FrameRecorder& frame)
    {
        backBuffer = frame.Present(window.Surface, kWindowSize, VSync::Off);
        frame.AddPass(ClearTo(backBuffer, kRed));
    });
    CHECK(IsNear(ReadBackBuffer(backBuffer, kWindowSize).At(0, 0), kRed));

    RenderOneFrame([&](FrameRecorder& frame)
    {
        // Twice is the same surface
        CHECK(frame.Present(window.Surface, kWindowSize, VSync::Off) == backBuffer);
        CHECK(frame.Present(window.Surface, kWindowSize, VSync::Off) == backBuffer);
    });
    CHECK(IsNear(ReadBackBuffer(backBuffer, kWindowSize).At(0, 0), kBlack));
}

TEST_CASE("The back buffer follows the window's size and keeps its handle", "[surfaces]")
{
    if (AreWindowsShown())
        SKIP("Reads back what only a hidden window has");

    const OpenedWindow window = OpenTestWindow();
    TextureHandle backBuffer;

    RenderOneFrame([&](FrameRecorder& frame) { backBuffer = frame.Present(window.Surface, window.Window->PixelSize(), VSync::Off); });

    for (const glm::uvec2 size : { glm::uvec2(400, 300), kWindowSize })
    {
        window.Window->SetSize(size.x, size.y);
        // X11 applies a new size later, even to a hidden window
        SDL_SyncWindow(SDLWindowOf(*window.Window));
        TestDesktop().PollEvents();
        REQUIRE(window.Window->PixelSize() == size);

        RenderOneFrame([&](FrameRecorder& frame)
        {
            CHECK(frame.Present(window.Surface, window.Window->PixelSize(), VSync::Off) == backBuffer);
            frame.AddPass(ClearTo(backBuffer, kGreen));
        });

        const Image picture = ReadBackBuffer(backBuffer, size);
        REQUIRE(picture.Pixels.size() == static_cast<size_t>(size.x) * size.y * 4);
        CHECK(IsNear(picture.At(size.x - 1, size.y - 1), kGreen));
    }
}

TEST_CASE("A window that closes after a frame was recorded is left out of it", "[surfaces]")
{
    OpenedWindow closed = OpenTestWindow();
    const OffscreenTarget target(8, 8);

    RenderOneFrame([&](FrameRecorder& frame)
    {
        frame.AddPass({ .Name = "Closed", .Colors = { frame.Present(closed.Surface, kWindowSize, VSync::Off) }, .Clear = { .Flags = ClearFlags::Color } });
        frame.AddPass(ClearTo(target.Color(), kGreen));
        closed.Window.reset();
    });

    CHECK(IsNear(target.Read().At(4, 4), kGreen));

    // Debug builds say why the pass is skipped
#ifdef NDEBUG
    constexpr int kErrors = 0;
#else
    constexpr int kErrors = 1;
#endif
    CHECK(ExpectLoggedErrors("Pass 'Closed' is skipped, as it draws to a texture that was destroyed") == kErrors);
}

TEST_CASE("A hidden window keeps its clipboard to itself", "[window]")
{
    if (AreWindowsShown())
        SKIP("A shown window has the user's clipboard");

    const OpenedWindow first = OpenTestWindow();
    const OpenedWindow second = OpenTestWindow();

    first.Window->SetClipboardText("its own");
    CHECK(first.Window->GetClipboardText() == "its own");
    CHECK(second.Window->GetClipboardText().empty());
    CHECK(first.Window->ScreenHeight() == 1080);
}
