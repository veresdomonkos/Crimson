#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <crimson/runtime/device_input.hpp>
#include <crimson/runtime/game.hpp>
#include <crimson/runtime/scope.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/types/class_builder.hpp>

#include "support/fake_window.hpp"

using namespace crimson;
using Catch::Approx;

namespace
{
    // What one callback was told, over all frames
    struct Told
    {
        int Presses = 0;
        int Releases = 0;
        bool Held = false;
        glm::vec2 Moved{ 0.0f };
        glm::vec2 Looked{ 0.0f };

        void Add(const Input& input)
        {
            Presses += input.Pressed(default_actions::kJump);
            Releases += input.Released(default_actions::kJump);
            Held = input.Held(default_actions::kJump);
            Moved = input.Value(default_actions::kMove);
            Looked += input.Value(default_actions::kLook);
        }
    };

    class Player : public EntryPoint
    {
    public:
        Told Frame;
        Told Step;

        void BeforePhysics() override { Step.Add(*m_input); }
        void Update() override { Frame.Add(*m_input); }
    private:
        const Input* m_input = nullptr;

        friend void Describe(ClassBuilder<Player>& player) { player.Named("Player").Inject(&Player::m_input); }
    };

    const InputAxis kLean{ ActionID::Generate() };

    // Writes down what it is told, and each step
    class Listener : public EntryPoint
    {
    public:
        std::vector<std::string> Heard;
        std::vector<InputButton> Buttons{ default_actions::kJump };

        void OnConnected() override
        {
            for (std::size_t index = 0; index < Buttons.size(); ++index)
            {
                m_input->OnPressed(Buttons[index]).Subscribe(this, [this, index] { Heard.push_back(std::format("pressed {}", index)); });
                m_input->OnReleased(Buttons[index]).Subscribe(this, [this, index] { Heard.push_back(std::format("released {}", index)); });
            }

            m_input->OnChanged(kLean).Subscribe(this, &Listener::Leaned);
            m_input->OnChanged(default_actions::kMove).Subscribe(this, &Listener::Walked);
            m_input->OnMoved(default_actions::kLook).Subscribe(this, &Listener::Looked);
        }

        void BeforePhysics() override { Heard.push_back("step"); }

        std::vector<std::string> Take() { return std::exchange(Heard, {}); }
    private:
        void Leaned(float value) { Heard.push_back(std::format("lean {:.0f}", value)); }
        void Walked(const glm::vec2& value) { Heard.push_back(std::format("walk {:.0f} {:.0f}", value.x, value.y)); }
        void Looked(const glm::vec2& degrees) { Heard.push_back(std::format("look {:.0f} {:.0f}", degrees.x, degrees.y)); }

        Input* m_input = nullptr;

        friend void Describe(ClassBuilder<Listener>& listener) { listener.Named("Listener").Inject(&Listener::m_input); }
    };

    constexpr double kStep = 1.0 / 60.0;

    // A game whose player asks for the default actions, and the devices of whoever plays it
    struct Rig
    {
        Scene World;
        WindowInput Devices;
        tests::FakeWindow Screen;
        GamepadState Pad;
        std::optional<Game> Running;
        Player* Asked = nullptr;

        Rig() : Rig(input_actions::Starter()) {}

        // For a rig that sets up its own game
        struct Bare {};
        explicit Rig(Bare) {}

        explicit Rig(InputActions actions)
        {
            Running.emplace(World);
            AddInput(std::move(actions));
            Asked = &Running->TopScope().Add<Player>();
            Running->Start();
        }

        void AddInput(InputActions actions)
        {
            Running->Drive(Running->TopScope().AddAs<Input, DeviceInput>(std::move(actions), Screen, Devices));
        }

        void Send(WindowEvent&& event) { Devices.OnEvent(event); }
        void Press(KeyPosition key) { Send(KeyPressEvent(key, std::nullopt, KeyModifiers::None, false)); }
        void Release(KeyPosition key) { Send(KeyReleaseEvent(key, std::nullopt, KeyModifiers::None)); }
        void SendPad() { Send(GamepadEvent(0, Pad)); }

        void Press(GamepadButton button, bool down = true)
        {
            Pad.Buttons.set(static_cast<size_t>(button), down);
            SendPad();
        }

        void Run(double seconds = kStep)
        {
            Devices.Update();
            Running->RunFrame(seconds);
        }

        Input& Actions() { return *Running->Find<Input>(); }
    };

    // The default actions, and a menu that is off at first and has a button on Enter and on Space
    const InputButton kConfirm{ ActionID::Generate() };
    const InputMap kMenu{ AssetID::Generate() };

    InputActions WithMenu()
    {
        InputActions actions = input_actions::Starter();
        actions.Maps.push_back({ .Id = kMenu, .Name = "Menu", .OnAtStart = false,
                                 .Actions = { { .Id = kConfirm.Id, .Name = "Confirm", .KeyboardMouse = { { KeyPosition::Enter }, { KeyPosition::Space } } } } });
        return actions;
    }
}

TEST_CASE("The same actions come from a keyboard and from a gamepad", "[input]")
{
    Rig rig;

    SECTION("A keyboard")
    {
        rig.Press(KeyPosition::Space);
        rig.Press(KeyPosition::W);
    }

    SECTION("A gamepad")
    {
        rig.Pad.Sticks[0] = glm::vec2(0.0f, 1.0f);
        rig.Press(GamepadButton::South);
    }

    rig.Run();

    for (const Told& told : { rig.Asked->Frame, rig.Asked->Step })
    {
        CHECK(told.Presses == 1);
        CHECK(told.Held);
        CHECK(told.Moved == glm::vec2(0.0f, 1.0f));
    }
}

TEST_CASE("Moving is no faster diagonally, and opposite keys cancel out", "[input]")
{
    Rig rig;
    rig.Press(KeyPosition::W);
    rig.Press(KeyPosition::D);
    rig.Run();
    CHECK(rig.Asked->Frame.Moved.x == Approx(0.7071f).margin(0.001));
    CHECK(rig.Asked->Frame.Moved.y == Approx(0.7071f).margin(0.001));

    rig.Press(KeyPosition::A);
    rig.Run();
    CHECK(rig.Asked->Frame.Moved == glm::vec2(0.0f, 1.0f));
}

TEST_CASE("Looking turns as far in a second at any frame rate, in Update and in BeforePhysics", "[input]")
{
    for (const int frames : { 30, 144 })
    {
        CAPTURE(frames);

        Rig mouse;
        Rig stick;
        stick.Pad.Sticks[1] = glm::vec2(1.0f, 0.0f);
        stick.SendPad();

        for (int frame = 0; frame < frames; ++frame)
        {
            // 1440 pixels to the right and as many up, which a window has as negative
            const float pixels = 1440.0f / static_cast<float>(frames);
            mouse.Send(MouseMoveEvent(glm::vec2(0.0f), glm::vec2(pixels, -pixels)));
            mouse.Run(1.0 / frames);
            stick.Run(1.0 / frames);
        }

        // For the steps to have what came after the last one of that second
        mouse.Run(kStep);

        CHECK(mouse.Asked->Frame.Looked.x == Approx(144.0f).epsilon(0.001));
        CHECK(mouse.Asked->Frame.Looked.y == Approx(144.0f).epsilon(0.001));
        CHECK(mouse.Asked->Step.Looked.x == Approx(144.0f).epsilon(0.001));

        CHECK(stick.Asked->Frame.Looked.x == Approx(180.0f).epsilon(0.001));

        // What the stick did since the last step still waits for the next one, which is up to a step of it
        CHECK(stick.Asked->Step.Looked.x == Approx(180.0f).margin(180.0 * kStep + 0.1));
    }
}

TEST_CASE("A press is seen once, however many steps its frame has", "[input]")
{
    Rig rig;
    rig.Press(KeyPosition::Space);

    SECTION("None, so the next step has it")
    {
        rig.Run(kStep * 0.25);
        CHECK(rig.Asked->Frame.Presses == 1);
        CHECK(rig.Asked->Step.Presses == 0);

        rig.Release(KeyPosition::Space);
        rig.Run(kStep);
    }

    SECTION("One")
    {
        rig.Run(kStep * 1.25);
        rig.Release(KeyPosition::Space);
        rig.Run(kStep);
    }

    SECTION("Three")
    {
        rig.Run(kStep * 3.25);
        rig.Release(KeyPosition::Space);
        rig.Run(kStep * 3.0);
    }

    SECTION("A tap that is over within the frame")
    {
        rig.Release(KeyPosition::Space);
        rig.Run(kStep * 1.25);
    }

    rig.Run(kStep);

    for (const Told& told : { rig.Asked->Frame, rig.Asked->Step })
    {
        CHECK(told.Presses == 1);
        CHECK(told.Releases == 1);
        CHECK_FALSE(told.Held);
    }
}

TEST_CASE("The newest focus that is held says which maps are on", "[input]")
{
    Rig rig(WithMenu());

    // Taps Space, which is Jump in the one map and Confirm in the other
    const auto tap = [&]
    {
        rig.Press(KeyPosition::Space);
        rig.Release(KeyPosition::Space);
        rig.Run();
        return std::pair(rig.Actions().Pressed(default_actions::kJump), rig.Actions().Pressed(kConfirm));
    };

    const std::pair jumps(true, false);
    const std::pair confirms(false, true);
    const std::pair both(true, true);

    CHECK(tap() == jumps);

    std::optional<InputFocus> first = rig.Actions().Focus({ kMenu });
    std::optional<InputFocus> second = rig.Actions().Focus({ kMenu, default_actions::kGameplay });
    CHECK(tap() == both);

    SECTION("The newest is let go first")
    {
        second.reset();
        CHECK(tap() == confirms);
        first.reset();
    }

    SECTION("The older one is let go first")
    {
        first.reset();
        CHECK(tap() == both);
        second.reset();
    }

    SECTION("One of nothing turns all off")
    {
        const InputFocus nothing = rig.Actions().Focus({});
        CHECK(tap() == std::pair(false, false));
        first.reset();
        second.reset();
    }

    CHECK(tap() == jumps);
}

TEST_CASE("A focus can outlive the game", "[input]")
{
    std::optional<Rig> rig(std::in_place);
    const InputFocus focus = rig->Actions().Focus({});
    rig.reset();
}

TEST_CASE("A button that is held while its map turns on does nothing until it is pressed again", "[input]")
{
    Rig rig(WithMenu());
    rig.Press(KeyPosition::Space);
    rig.Press(KeyPosition::W);
    rig.Run();
    REQUIRE(rig.Actions().Held(default_actions::kJump));

    std::optional<InputFocus> menu = rig.Actions().Focus({ kMenu });
    rig.Run();
    CHECK(rig.Actions().Released(default_actions::kJump));
    CHECK_FALSE(rig.Actions().Held(default_actions::kJump));
    CHECK_FALSE(rig.Actions().Pressed(kConfirm));
    CHECK_FALSE(rig.Actions().Held(kConfirm));
    CHECK(rig.Actions().Value(default_actions::kMove) == glm::vec2(0.0f));

    // Walking goes on at once
    menu.reset();
    rig.Run();
    CHECK_FALSE(rig.Actions().Held(default_actions::kJump));
    CHECK_FALSE(rig.Actions().Released(default_actions::kJump));
    CHECK(rig.Actions().Value(default_actions::kMove) == glm::vec2(0.0f, 1.0f));

    rig.Release(KeyPosition::Space);
    rig.Press(KeyPosition::Space);
    rig.Run();
    CHECK(rig.Actions().Pressed(default_actions::kJump));
    CHECK(rig.Actions().Held(default_actions::kJump));
}

TEST_CASE("The name of an action's button follows the device that was used last", "[input]")
{
    Rig rig;
    const auto jump = [&] { return rig.Actions().ButtonName(default_actions::kJump.Id); };
    CHECK(jump() == "Space");
    CHECK(rig.Actions().ButtonName(default_actions::kMove.Id) == "W / S / A / D");
    CHECK(rig.Actions().ButtonName(ActionID::Generate()).empty());

    // A French layout, switched to while the game runs
    rig.Screen.KeyLabels = { { KeyPosition::W, "Z" }, { KeyPosition::A, "Q" } };
    CHECK(rig.Actions().ButtonName(default_actions::kMove.Id) == "Z / S / Q / D");

    rig.Press(GamepadButton::East);
    rig.Run();
    CHECK(rig.Actions().Device() == InputDevice::Xbox);
    CHECK(jump() == "A");

    // Nothing was used since
    rig.Run();
    CHECK(jump() == "A");

    rig.Pad.Device = InputDevice::PlayStation;
    rig.Press(GamepadButton::West);
    rig.Run();
    CHECK(jump() == "Cross");

    rig.Press(KeyPosition::X);
    rig.Run();
    CHECK(jump() == "Space");
}

TEST_CASE("A player's binding is used in place of the project's, for its device only", "[input]")
{
    PlayerBindings player;
    player.Actions[default_actions::kJump.Id].KeyboardMouse = { { KeyPosition::F } };
    Rig rig(input_actions::Apply(input_actions::Starter(), player));

    rig.Press(KeyPosition::Space);
    rig.Run();
    CHECK(rig.Asked->Frame.Presses == 0);

    rig.Press(KeyPosition::F);
    rig.Run();
    CHECK(rig.Asked->Frame.Presses == 1);

    rig.Release(KeyPosition::F);
    rig.Run();
    rig.Press(GamepadButton::South);
    rig.Run();
    CHECK(rig.Asked->Frame.Presses == 2);
}

TEST_CASE("An action that is empty or of another kind reads as nothing", "[input]")
{
    Rig rig;
    rig.Press(KeyPosition::W);
    rig.Press(KeyPosition::Space);
    rig.Run();

    CHECK_FALSE(rig.Actions().Held({}));
    CHECK_FALSE(rig.Actions().Held(InputButton{ default_actions::kMove.Id }));
    CHECK(rig.Actions().Value(InputDirection{ default_actions::kJump.Id }) == glm::vec2(0.0f));
}

namespace
{
    InputActions WithLean()
    {
        InputActions actions = input_actions::Starter();
        actions.Maps.front().Actions.push_back({ .Id = kLean.Id, .Name = "Lean", .Kind = ActionKind::Axis,
                                                 .KeyboardMouse = { { KeyPosition::Q, ActionPart::Negative }, { KeyPosition::E, ActionPart::Positive } } });
        return actions;
    }

    // A game with a listener, which isn't started yet
    struct ListeningRig : Rig
    {
        Listener* Told = nullptr;

        explicit ListeningRig(InputActions actions, std::vector<InputButton> buttons = { default_actions::kJump })
            : Rig(Bare{})
        {
            Running.emplace(World);
            AddInput(std::move(actions));
            Told = &Running->TopScope().Add<Listener>();
            Told->Buttons = std::move(buttons);
            Running->Start();
        }
    };
}

using Catch::Matchers::UnorderedEquals;
using Lines = std::vector<std::string>;

TEST_CASE("Who subscribes to an action is told what happens to it, before BeforePhysics", "[input]")
{
    ListeningRig rig(WithLean());
    rig.Press(KeyPosition::Space);
    rig.Press(KeyPosition::W);
    rig.Press(KeyPosition::E);
    rig.Send(MouseMoveEvent(glm::vec2(0.0f), glm::vec2(100.0f, 0.0f)));
    rig.Run();

    Lines heard = rig.Told->Take();
    REQUIRE_FALSE(heard.empty());
    CHECK(heard.back() == "step");
    CHECK_THAT(heard, UnorderedEquals(Lines{ "pressed 0", "walk 0 1", "lean 1", "look 10 0", "step" }));

    // What is only held is no news
    rig.Run();
    CHECK(rig.Told->Take() == Lines{ "step" });

    rig.Release(KeyPosition::Space);
    rig.Release(KeyPosition::W);
    rig.Release(KeyPosition::E);
    rig.Run();
    CHECK_THAT(rig.Told->Take(), UnorderedEquals(Lines{ "released 0", "walk 0 0", "lean 0", "step" }));

    // A tap that is over within the frame
    rig.Press(KeyPosition::Space);
    rig.Release(KeyPosition::Space);
    rig.Run();
    CHECK(rig.Told->Take() == Lines{ "pressed 0", "released 0", "step" });
}

TEST_CASE("An action's events are sent once, in a frame without a step too", "[input]")
{
    ListeningRig rig(input_actions::Starter());
    rig.Press(KeyPosition::Space);

    rig.Run(kStep * 0.25);
    CHECK(rig.Told->Take() == Lines{ "pressed 0" });

    rig.Run(kStep);
    CHECK(rig.Told->Take() == Lines{ "step" });
}

TEST_CASE("An action that is empty, unknown or in a map that is off sends nothing", "[input]")
{
    ListeningRig rig(WithMenu(), { {}, InputButton{ ActionID::Generate() }, kConfirm, default_actions::kJump });
    rig.Press(KeyPosition::Enter);
    rig.Run();
    CHECK(rig.Told->Take() == Lines{ "step" });

    rig.Press(KeyPosition::Space);
    rig.Press(KeyPosition::W);
    rig.Run();
    CHECK_THAT(rig.Told->Take(), UnorderedEquals(Lines{ "pressed 3", "walk 0 1", "step" }));

    // A map that turns off ends what was held, and is quiet after that
    const InputFocus menu = rig.Actions().Focus({ kMenu });
    rig.Run();
    CHECK_THAT(rig.Told->Take(), UnorderedEquals(Lines{ "released 3", "walk 0 0", "step" }));

    rig.Release(KeyPosition::W);
    rig.Release(KeyPosition::Space);
    rig.Press(KeyPosition::W);
    rig.Run();
    CHECK(rig.Told->Take() == Lines{ "step" });
}
