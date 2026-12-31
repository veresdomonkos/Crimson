#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <crimson/core/events.hpp>
#include <crimson/core/window_input.hpp>

using namespace crimson;

static void Send(WindowInput& input, WindowEvent&& event)
{
    input.OnEvent(event);
}

TEST_CASE("Input follows the window's events", "[input]")
{
    WindowInput input;

    SECTION("A key is down from its press until its release, repeats included")
    {
        CHECK_FALSE(input.IsKeyDown(KeyPosition::W));

        Send(input, KeyPressEvent(KeyPosition::W, Key::W, KeyModifiers::None, false));
        CHECK(input.IsKeyDown(KeyPosition::W));
        CHECK_FALSE(input.IsKeyDown(KeyPosition::S));

        Send(input, KeyPressEvent(KeyPosition::W, Key::W, KeyModifiers::None, true));
        CHECK(input.IsKeyDown(KeyPosition::W));

        Send(input, KeyReleaseEvent(KeyPosition::W, Key::W, KeyModifiers::None));
        CHECK_FALSE(input.IsKeyDown(KeyPosition::W));
    }

    SECTION("A mouse button is down from its press until its release")
    {
        Send(input, MouseButtonPressEvent(MouseButton::Right, KeyModifiers::None));
        CHECK(input.IsMouseButtonDown(MouseButton::Right));
        CHECK_FALSE(input.IsMouseButtonDown(MouseButton::Left));

        Send(input, MouseButtonReleaseEvent(MouseButton::Right, KeyModifiers::None));
        CHECK_FALSE(input.IsMouseButtonDown(MouseButton::Right));
    }

    SECTION("The moves of a frame add up at Update, and the next frame starts from nothing")
    {
        Send(input, MouseMoveEvent({ 10.0f, 20.0f }, { 10.0f, 20.0f }));
        Send(input, MouseMoveEvent({ 15.0f, 18.0f }, { 5.0f, -2.0f }));

        CHECK(input.GetMouseDelta() == glm::vec2(0.0f));
        CHECK(input.GetMousePosition() == glm::vec2(15.0f, 18.0f));

        input.Update();
        CHECK(input.GetMouseDelta() == glm::vec2(15.0f, 18.0f));

        input.Update();
        CHECK(input.GetMouseDelta() == glm::vec2(0.0f));
        CHECK(input.GetMousePosition() == glm::vec2(15.0f, 18.0f));
    }

    SECTION("Events of other kinds change nothing, and stay unhandled")
    {
        MouseLeaveEvent leave;
        input.OnEvent(leave);

        KeyPressEvent press(KeyPosition::A, Key::A, KeyModifiers::Control, false);
        press.Handled = false;
        input.OnEvent(press);

        CHECK_FALSE(press.Handled);
        CHECK_FALSE(input.IsKeyDown(KeyPosition::B));
        CHECK(input.GetMouseDelta() == glm::vec2(0.0f));
    }
}

TEST_CASE("A press is told once after the Update, also of a key that is up again by then", "[input]")
{
    WindowInput input;
    Send(input, KeyPressEvent(KeyPosition::Space, Key::Space, KeyModifiers::None, false));
    Send(input, KeyReleaseEvent(KeyPosition::Space, Key::Space, KeyModifiers::None));
    CHECK_FALSE(input.WasPressed(KeyPosition::Space));

    input.Update();
    CHECK(input.WasPressed(KeyPosition::Space));
    CHECK_FALSE(input.IsKeyDown(KeyPosition::Space));

    // A key that repeats while it is held isn't pressed again
    Send(input, KeyPressEvent(KeyPosition::Space, Key::Space, KeyModifiers::None, true));
    input.Update();
    CHECK_FALSE(input.WasPressed(KeyPosition::Space));
    CHECK(input.IsKeyDown(KeyPosition::Space));
}

TEST_CASE("A key is known by its position, whatever it types", "[input]")
{
    WindowInput input;

    // Y on a Hungarian keyboard, which is where Z is on a US one, and a key that types an accented letter
    Send(input, KeyPressEvent(KeyPosition::Z, Key::Y, KeyModifiers::None, false));
    Send(input, KeyPressEvent(KeyPosition::LeftBracket, std::nullopt, KeyModifiers::None, false));
    input.Update();

    CHECK(input.WasPressed(KeyPosition::Z));
    CHECK_FALSE(input.WasPressed(KeyPosition::Y));
    CHECK(input.WasPressed(KeyPosition::LeftBracket));

    Send(input, KeyReleaseEvent(KeyPosition::LeftBracket, std::nullopt, KeyModifiers::None));
    CHECK(input.IsKeyDown(KeyPosition::Z));
    CHECK_FALSE(input.IsKeyDown(KeyPosition::LeftBracket));
}

TEST_CASE("Gamepads count as one, and a stick near its middle as let go", "[input]")
{
    WindowInput input;
    GamepadState first;
    first.Sticks[0] = glm::vec2(0.1f, 0.0f);
    first.LeftTrigger = 0.1f;
    first.RightTrigger = 0.4f;
    GamepadState second;
    second.Buttons.set(static_cast<std::size_t>(GamepadButton::South));

    Send(input, GamepadEvent(0, first));
    Send(input, GamepadEvent(3, second));
    input.Update();

    CHECK(input.GetStick(GamepadStick::Left) == glm::vec2(0.0f));
    CHECK(input.GetPressure(GamepadButton::LeftTrigger) == 0.0f);
    CHECK(input.GetPressure(GamepadButton::RightTrigger) == Catch::Approx(0.25f / 0.85f));
    CHECK(input.GetPressure(GamepadButton::South) == 1.0f);
    CHECK_FALSE(input.IsGamepadButtonDown(GamepadButton::RightTrigger));
    CHECK(input.IsGamepadButtonDown(GamepadButton::South));
    CHECK(input.WasPressed(GamepadButton::South));

    first.Sticks[0] = glm::vec2(0.0f, 1.0f);
    first.RightTrigger = 0.6f;
    Send(input, GamepadEvent(0, first));
    input.Update();

    CHECK(input.GetStick(GamepadStick::Left) == glm::vec2(0.0f, 1.0f));
    CHECK(input.WasPressed(GamepadButton::RightTrigger));
    CHECK_FALSE(input.WasPressed(GamepadButton::South));
    CHECK(input.IsGamepadButtonDown(GamepadButton::South));
}

TEST_CASE("The used device is the one of the last event that is somebody using it", "[input]")
{
    WindowInput input;
    input.Update();
    CHECK_FALSE(input.GetUsedDevice());

    Send(input, KeyPressEvent(KeyPosition::A, Key::A, KeyModifiers::None, false));
    input.Update();
    CHECK(input.GetUsedDevice() == InputDevice::KeyboardMouse);

    GamepadState pad;
    pad.Device = InputDevice::PlayStation;
    pad.Sticks[1] = glm::vec2(0.05f, -0.1f);
    Send(input, GamepadEvent(0, pad));
    input.Update();
    CHECK_FALSE(input.GetUsedDevice());

    pad.Sticks[1] = glm::vec2(0.0f, -0.8f);
    Send(input, GamepadEvent(0, pad));
    input.Update();
    CHECK(input.GetUsedDevice() == InputDevice::PlayStation);

    Send(input, MouseMoveEvent({ 5.0f, 5.0f }, { 0.0f, 0.0f }));
    input.Update();
    CHECK_FALSE(input.GetUsedDevice());

    Send(input, MouseMoveEvent({ 6.0f, 5.0f }, { 1.0f, 0.0f }));
    input.Update();
    CHECK(input.GetUsedDevice() == InputDevice::KeyboardMouse);
}

TEST_CASE("Input seen from a corner has the mouse measured from there, and the rest as it is", "[input]")
{
    WindowInput input;
    KeyPressEvent press(KeyPosition::W, Key::W, KeyModifiers::None, false);
    input.OnEvent(press);
    MouseMoveEvent move({ 110.0f, 50.0f }, { 4.0f, 2.0f });
    input.OnEvent(move);
    input.Update();

    const WindowInput seen = input.SeenFrom({ 100.0f, 20.0f });

    CHECK(seen.GetMousePosition() == glm::vec2(10.0f, 30.0f));
    CHECK(seen.GetMouseDelta() == glm::vec2(4.0f, 2.0f));
    CHECK(seen.IsKeyDown(KeyPosition::W));
    CHECK(input.GetMousePosition() == glm::vec2(110.0f, 50.0f));
}
