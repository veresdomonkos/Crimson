#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <memory>
#include <vector>

#include <crimson/runtime/next/behaviour.hpp>
#include <crimson/runtime/next/event.hpp>
#include <crimson/runtime/next/game.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>

#include "support/log_counter.hpp"

using namespace crimson;
using namespace crimson::next;
using crimson::tests::LogCounter;

namespace
{
    // Hears numbers, of an event of the test
    class Ear : public Behaviour
    {
    public:
        std::function<void(Ear&)> OnStart;
        std::function<void(int)> OnHeard;
        std::vector<int> Heard;
        int Rings = 0;

        void OnConnected() override
        {
            if (OnStart)
                OnStart(*this);
        }

        void Hear(int number)
        {
            Heard.push_back(number);
            if (OnHeard)
                OnHeard(number);
        }

        void Ring() { ++Rings; }
    };

    void Describe(BehaviourBuilder<Ear>& ear) { ear.Named("ear", "Ear"); }

    struct Fixture
    {
        Event<int> Said; // before the scene, whose objects listen to it
        Event<> Rang;
        Scene World;
        Game Running{ World };

        Ear& Listening(const char* name)
        {
            Ear& ear = World.CreateEntity(name).Emplace<Ear>();
            ear.OnStart = [this](Ear& self) { Said.Subscribe(&self, &Ear::Hear); };
            return ear;
        }

        void Frame() { Running.RunFrame(0.0); }
    };
}

TEST_CASE_METHOD(Fixture, "A subscription lasts while its listener is connected", "[runtime]")
{
    const Ear& ear = Listening("Ear");
    Running.Start();

    Said.Send(1); // nobody hears it, and nobody is told later
    Frame();
    Said.Send(2);
    CHECK(ear.Heard == std::vector{ 2 });

    ear.GetEntity().Emplace<InactiveComponent>();
    Frame();
    Said.Send(3);
    CHECK(ear.Heard == std::vector{ 2 });

    ear.GetEntity().Remove<InactiveComponent>();
    Frame();
    Said.Send(4);
    CHECK(ear.Heard == std::vector{ 2, 4 });

    ear.GetEntity().Destroy();
    Said.Send(5); // to nobody, which the sanitizer checks
}

TEST_CASE_METHOD(Fixture, "A subscription can be cancelled, also while it is told", "[runtime]")
{
    Ear& ear = World.CreateEntity("Ear").Emplace<Ear>();
    Subscription hearing;
    ear.OnStart = [&](Ear& self)
    {
        hearing = Said.Subscribe(&self, &Ear::Hear);
        Rang.Subscribe(&self, &Ear::Ring);
    };
    ear.OnHeard = [&](int number)
    {
        if (number == 2)
            hearing.Cancel();
    };

    Running.Start();
    Frame();
    Said.Send(1);
    Said.Send(2);
    Said.Send(3);
    CHECK(ear.Heard == std::vector{ 1, 2 });
    CHECK_FALSE(hearing.IsActive());

    Rang.Send();
    CHECK(ear.Rings == 1);
}

TEST_CASE_METHOD(Fixture, "Who subscribes while something is told hears the next one, and who is destroyed doesn't hear this one", "[runtime]")
{
    Ear& first = Listening("First");
    const Ear& second = Listening("Second");
    const Entity entity = second.GetEntity();
    std::vector<int> heardBySecond;

    Running.Start();
    Frame();

    first.OnHeard = [&](int number)
    {
        if (number == 1 && first.Heard.size() == 1)
            Said.Subscribe(&first, &Ear::Hear);
        if (number == 2 && entity)
        {
            heardBySecond = second.Heard;
            second.Destroy(); // between frames, so at once
        }
    };

    Said.Send(1);
    CHECK(first.Heard == std::vector{ 1 });

    Said.Send(2);
    CHECK(first.Heard == std::vector{ 1, 2, 2 });
    CHECK(heardBySecond == std::vector{ 1 });
    CHECK_FALSE(entity);
}

TEST_CASE_METHOD(Fixture, "Subscribing before OnConnected is an error, and subscribes nothing", "[runtime]")
{
    Ear& ear = World.CreateEntity("Ear").Emplace<Ear>();
    Running.Start();

    const LogCounter errors(LogLevel::Error, "Ear on 'Ear' can't subscribe while it isn't connected");
    CHECK_FALSE(Said.Subscribe(&ear, &Ear::Hear).IsActive());
    CHECK(errors.Count() == 1);
    Said.Send(1);
    CHECK(ear.Heard.empty());
}

TEST_CASE_METHOD(Fixture, "An event can go before who listens to it", "[runtime]")
{
    auto event = std::make_unique<Event<int>>();
    Subscription hearing;
    World.CreateEntity("Ear").Emplace<Ear>().OnStart = [&](Ear& self) { hearing = event->Subscribe(&self, &Ear::Hear); };

    Running.Start();
    Frame();
    CHECK(hearing.IsActive());
    event.reset();
    CHECK_FALSE(hearing.IsActive());
}
