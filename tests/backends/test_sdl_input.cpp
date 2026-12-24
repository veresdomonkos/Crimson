#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "sdl/sdl_input.hpp"

using namespace crimson;
using Catch::Approx;

TEST_CASE("Every key position goes to one of SDL's and back", "[sdl]")
{
    for (std::size_t index = 0; index < kKeyPositionCount; ++index)
    {
        const auto position = static_cast<KeyPosition>(index);
        CAPTURE(index);
        CHECK(sdl::ToKeyPosition(sdl::ToScancode(position)) == position);
    }

    CHECK(sdl::ToScancode(KeyPosition::IntlBackslash) == SDL_SCANCODE_NONUSBACKSLASH);
    CHECK_FALSE(sdl::ToKeyPosition(SDL_SCANCODE_UNKNOWN));
    CHECK_FALSE(sdl::ToKeyPosition(SDL_SCANCODE_MUTE));
}

TEST_CASE("A keycode is the key it types, or none", "[sdl]")
{
    CHECK(sdl::ToKey(SDLK_A) == Key::A);
    CHECK(sdl::ToKey(SDLK_Z) == Key::Z);
    CHECK(sdl::ToKey(SDLK_0) == Key::D0);
    CHECK(sdl::ToKey(SDLK_9) == Key::D9);
    CHECK(sdl::ToKey(SDLK_F12) == Key::F12);
    CHECK(sdl::ToKey(SDLK_F13) == Key::F13);
    CHECK(sdl::ToKey(SDLK_RETURN) == Key::Enter);
    CHECK(sdl::ToKey(SDLK_MODE) == Key::RightAlt);
    CHECK_FALSE(sdl::ToKey(0x151)); // an o with a double acute
    CHECK_FALSE(sdl::ToKey(SDLK_UNKNOWN));
}

TEST_CASE("The modifiers are the same on both sides, and AltGr is an Alt", "[sdl]")
{
    CHECK(sdl::ToModifiers(SDL_KMOD_NONE) == KeyModifiers::None);
    CHECK(sdl::ToModifiers(SDL_KMOD_NUM | SDL_KMOD_CAPS) == KeyModifiers::None);
    CHECK(sdl::ToModifiers(SDL_KMOD_LCTRL | SDL_KMOD_RSHIFT) == (KeyModifiers::Control | KeyModifiers::Shift));
    CHECK(sdl::ToModifiers(SDL_KMOD_MODE) == KeyModifiers::Alt);
}

TEST_CASE("Sticks and triggers go all the way, and up is positive", "[sdl]")
{
    GamepadState state;
    sdl::SetAxis(state, SDL_GAMEPAD_AXIS_LEFTX, SDL_JOYSTICK_AXIS_MIN);
    sdl::SetAxis(state, SDL_GAMEPAD_AXIS_LEFTY, SDL_JOYSTICK_AXIS_MIN);
    sdl::SetAxis(state, SDL_GAMEPAD_AXIS_RIGHTX, SDL_JOYSTICK_AXIS_MAX);
    sdl::SetAxis(state, SDL_GAMEPAD_AXIS_RIGHTY, SDL_JOYSTICK_AXIS_MAX);
    sdl::SetAxis(state, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_JOYSTICK_AXIS_MAX);
    sdl::SetAxis(state, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_JOYSTICK_AXIS_MAX / 2);

    CHECK(state.Sticks[0] == glm::vec2(-1.0f, 1.0f));
    CHECK(state.Sticks[1] == glm::vec2(1.0f, -1.0f));
    CHECK(state.LeftTrigger == 1.0f);
    CHECK(state.RightTrigger == Approx(0.5f).margin(0.001));

    sdl::SetAxis(state, SDL_GAMEPAD_AXIS_LEFTY, 0);
    CHECK(state.Sticks[0].y == 0.0f);
}

TEST_CASE("Only Sony's gamepads are PlayStation ones", "[sdl]")
{
    for (int type = SDL_GAMEPAD_TYPE_UNKNOWN; type < SDL_GAMEPAD_TYPE_COUNT; ++type)
    {
        const bool sony = type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5;
        CAPTURE(type);
        CHECK(sdl::ToInputDevice(static_cast<SDL_GamepadType>(type)) == (sony ? InputDevice::PlayStation : InputDevice::Xbox));
    }
}
