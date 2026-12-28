#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>
#include <vector>

#include <crimson/core/log.hpp>
#include <crimson/runtime/events.hpp>
#include <crimson/runtime/game.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>

#include "support/log_counter.hpp"

using namespace crimson;
using crimson::tests::LogCounter;

namespace
{
    struct Ping
    {
        ConstEntity About;
        int Number = 0;
    };

    std::array<ConstEntity, 1> EntitiesIn(const Ping& ping) { return { ping.About }; }

    // What the systems heard, and what one sends while it runs
    struct Heard
    {
        std::vector<int> Numbers;
        std::vector<bool> Alive;
        EventSource<Ping>* SendWhileReading = nullptr;
    };

    void Describe(TypeBuilder<Heard>& heard) { heard.Named("Heard"); }

    void Listen(const Events<Ping>& pings, Heard& heard)
    {
        for (const Ping& ping : pings)
        {
            heard.Numbers.push_back(ping.Number);
            heard.Alive.push_back(static_cast<bool>(ping.About));

            if (heard.SendWhileReading && ping.Number < 10)
                heard.SendWhileReading->Send({ ping.About, ping.Number + 10 });
        }
    }

    const System kListen{ "Listen", Stage::Update, Listen };
    const System kListenFixed{ "ListenFixed", Stage::Fixed, Listen };

    // A game whose engine scope has the source, and a system that listens
    struct Fixture
    {
        static constexpr double kStep = 1.0 / 64.0;

        Scene World;
        Game Running{ World, { .Step = kStep } };

        EventSource<Ping>& Source() { return Running.Engine().AddService<EventSource<Ping>>(); }
        void Frame(double seconds = kStep) { Running.RunFrame(seconds); }

        static Heard& Listening(Scope& scope, const System& system = kListen)
        {
            Heard& heard = scope.AddService<Heard>();
            REQUIRE(scope.AddSystem(system));
            return heard;
        }
    };
}

TEST_CASE_METHOD(Fixture, "A system reads what was sent since it last ran, once and in order", "[runtime]")
{
    const Entity entity = World.CreateEntity("Entity");
    EventSource<Ping>& source = Source();

    source.Send({ entity, 1 }); // before the system is on
    const Heard& heard = Listening(Running.Engine());

    source.Send({ entity, 2 });
    source.Send({ entity, 3 });
    CHECK(heard.Numbers.empty());

    Frame();
    CHECK(heard.Numbers == std::vector{ 2, 3 });

    Frame();
    CHECK(heard.Numbers == std::vector{ 2, 3 });
}

TEST_CASE_METHOD(Fixture, "A fixed system keeps what was sent over frames without a step", "[runtime]")
{
    const Entity entity = World.CreateEntity("Entity");
    EventSource<Ping>& source = Source();
    const Heard& heard = Listening(Running.Engine(), kListenFixed);

    source.Send({ entity, 1 });
    Frame(kStep / 4.0);
    source.Send({ entity, 2 });
    Frame(kStep / 4.0);
    CHECK(heard.Numbers.empty());

    Frame(kStep);
    CHECK(heard.Numbers == std::vector{ 1, 2 });
}

TEST_CASE_METHOD(Fixture, "What is sent while a system reads is in its next run", "[runtime]")
{
    const Entity entity = World.CreateEntity("Entity");
    EventSource<Ping>& source = Source();
    Heard& heard = Listening(Running.Engine());
    heard.SendWhileReading = &source;

    source.Send({ entity, 1 });
    Frame();
    CHECK(heard.Numbers == std::vector{ 1 });

    Frame();
    CHECK(heard.Numbers == std::vector{ 1, 11 });
}

TEST_CASE_METHOD(Fixture, "A system hears what is about its part, also of what is gone by then", "[runtime]")
{
    const Entity level = World.CreateEntity("Level");
    const Entity inside = World.CreateEntity("Inside", level);
    const Entity outside = World.CreateEntity("Outside");

    EventSource<Ping>& source = Source();
    const Heard& all = Listening(Running.Engine());
    const Heard& ofLevel = Listening(Running.AddScope(level), kListenFixed); // another one, which the engine's doesn't cover

    source.Send({ inside, 1 });
    source.Send({ outside, 2 });
    Frame();
    CHECK(all.Numbers == std::vector{ 1, 2 });
    CHECK(ofLevel.Numbers == std::vector{ 1 });

    source.Send({ outside, 3 });
    World.DestroyEntity(outside);
    Frame();
    CHECK(all.Numbers == std::vector{ 1, 2, 3 });
    CHECK_FALSE(all.Alive.back());
}

TEST_CASE_METHOD(Fixture, "A scoped system still hears of what it heard about and is destroyed", "[runtime]")
{
    const Entity level = World.CreateEntity("Level");
    const Entity inside = World.CreateEntity("Inside", level);
    const Entity unheard = World.CreateEntity("Unheard", level);

    EventSource<Ping>& source = Source();
    const Heard& ofLevel = Listening(Running.AddScope(level));

    source.Send({ inside, 1 });
    Frame();

    World.DestroyEntity(inside);
    World.DestroyEntity(unheard);
    source.Send({ inside, 2 });
    source.Send({ unheard, 3 });
    source.Send({ inside, 4 });
    Frame();
    CHECK(ofLevel.Numbers == std::vector{ 1, 2, 4 });

    // Until the sender says it has sent all about what is destroyed
    source.ForgetDestroyed();
    source.Send({ inside, 5 });
    Frame();
    CHECK(ofLevel.Numbers == std::vector{ 1, 2, 4 });
}

TEST_CASE_METHOD(Fixture, "A run that a scope above covers is sent nothing", "[runtime]")
{
    const Entity level = World.CreateEntity("Level");
    EventSource<Ping>& source = Source();

    Scope& below = Running.AddScope(level);
    const Heard& covered = Listening(below);
    const Heard& above = Listening(Running.Engine());

    source.Send({ level, 1 });
    Frame();
    CHECK(above.Numbers == std::vector{ 1 });
    CHECK(covered.Numbers.empty());
}

TEST_CASE_METHOD(Fixture, "A system that asks for events without their source waits for it", "[runtime]")
{
    const LogCounter errors(LogLevel::Error, "can't run");
    Running.Engine().AddService<Heard>();

    CHECK_FALSE(Running.Engine().AddSystem(kListen));
    CHECK(errors.Count() == 1);
}
