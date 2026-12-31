#pragma once
#include <cassert>
#include <optional>
#include <string>
#include <utility>

#include <crimson/core/window_input.hpp>
#include <crimson/runtime/device_input.hpp>
#include <crimson/runtime/game.hpp>
#include <crimson/runtime/scope.hpp>
#include <crimson/scene/project/input_actions.hpp>
#include <crimson/scene/scene.hpp>

#include "support/fake_physics.hpp"
#include "support/fake_window.hpp"

namespace crimson::tests
{
    // A game for testing the code of one, frame by frame, with only what the test turns on. It starts with the first step, and what is
    // turned on has to be by then.
    //
    //   TestGame game;
    //   const Entity crate = game.World.CreateEntity("Crate");
    //   crate.Emplace<Crate>();
    //   game.UseFakePhysics();
    //   game.Step();
    //   game.Physics().Collide(crate, 8.0f);
    //   game.Step();
    //   CHECK_FALSE(crate);
    class TestGame
    {
    public:
        static constexpr double kStep = 1.0 / 64.0; // a number without rounding, so a frame of one step is one

        Scene World;

        // What the whole scene can inject, such as an Asset Manager for the Spawner
        ScopeContents TopScope() { return m_game.TopScope(); }

        FakePhysics& UseFakePhysics()
        {
            m_physics = &TopScope().AddAs<crimson::Physics, FakePhysics>();
            m_game.Drive(*m_physics);
            return *m_physics;
        }

        // The real Input, with devices that only the test touches
        void UseInput(InputActions actions = input_actions::Starter())
        {
            m_game.Drive(TopScope().AddAs<Input, DeviceInput>(std::move(actions), m_window, m_devices));
        }

        [[nodiscard]] FakePhysics& Physics()
        {
            assert(m_physics && "UseFakePhysics comes first");
            return *m_physics;
        }

        [[nodiscard]] Game& Running() { return m_game; }

        void Press(KeyPosition key)
        {
            KeyPressEvent event(key, std::nullopt, KeyModifiers::None, false);
            m_devices.OnEvent(event);
        }

        void Release(KeyPosition key)
        {
            KeyReleaseEvent event(key, std::nullopt, KeyModifiers::None);
            m_devices.OnEvent(event);
        }

        // Frames of exactly one step
        void Step(int count = 1)
        {
            if (!std::exchange(m_isStarted, true))
                m_game.Start();

            for (int step = 0; step < count; ++step)
            {
                m_devices.Update();
                m_game.RunFrame(kStep);
            }
        }
    private:
        FakeWindow m_window;
        WindowInput m_devices;
        Game m_game{ World, { .Step = kStep } };
        FakePhysics* m_physics = nullptr;
        bool m_isStarted = false;
    };
}
