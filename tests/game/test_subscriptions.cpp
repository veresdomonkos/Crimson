#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <memory>
#include <type_traits>
#include <vector>

#include <crimson/game/behaviour.hpp>
#include <crimson/game/event.hpp>
#include <crimson/game/game.hpp>
#include <crimson/game/message.hpp>
#include <crimson/game/reactive.hpp>
#include <crimson/game/scope.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>

#include "support/log_counter.hpp"

using namespace crimson;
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
            if (const auto call = OnStart) // a copy, as it can replace itself
                call(*this);
        }

        void Hear(int number)
        {
            Heard.push_back(number);
            if (const auto call = OnHeard) // a copy, as it can replace itself
                call(number);
        }

        void Ring() { ++Rings; }
    };

    void Describe(BehaviourBuilder<Ear>& ear) { ear.Named("ear", "Ear"); }

    struct Paid
    {
        int Coins = 0;
    };

    // Pays, and counts what others paid
    class Shop : public Behaviour
    {
    public:
        Publisher<Paid>* Pays = nullptr;
        Subscriber<Paid>* Hears = nullptr;
        int Coins = 0;

        void OnConnected() override { Hears->Subscribe(this, &Shop::Count); }
        void Count(const Paid& paid) { Coins += paid.Coins; }
    };

    void Describe(BehaviourBuilder<Shop>& shop) { shop.Named("shop", "Shop").Inject(&Shop::Pays).Inject(&Shop::Hears); }

    class MarketScope : public Scope
    {
    public:
        void Configure(ScopeContents& contents) override { contents.AddMessage<Paid>(); }
    };

    void Describe(ScopeBuilder<MarketScope>& scope) { scope.Named("marketScope", "Market Scope"); }

    class Purse
    {
    public:
        Reactive<int, Purse> Coins{ 5 };
        void Put(int coins) { Coins = Coins + coins; }
    };

    // Only the owner writes
    static_assert(!std::is_assignable_v<Reactive<int, Purse>&, int>);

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
            second.Destroy(); // by a handler, so gone at the next frame
        }
    };

    Said.Send(1);
    CHECK(first.Heard == std::vector{ 1 });

    Said.Send(2);
    CHECK(first.Heard == std::vector{ 1, 2, 2 });
    CHECK(heardBySecond == std::vector{ 1 });
    CHECK(entity);
    Frame();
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

TEST_CASE_METHOD(Fixture, "A message is heard under the scope that declares it, and not next to it", "[runtime]")
{
    const Entity market = World.CreateEntity("Market");
    const Entity other = World.CreateEntity("Other market");
    market.Emplace<MarketScope>();
    other.Emplace<MarketScope>();
    const Shop& bakery = World.CreateEntity("Bakery", market).Emplace<Shop>();
    const Shop& smith = World.CreateEntity("Smith", market).Emplace<Shop>();
    const Shop& far = World.CreateEntity("Far", other).Emplace<Shop>();
    const Shop& lost = World.CreateEntity("Lost").Emplace<Shop>();

    const LogCounter missing(LogLevel::Error, "Shop on 'Lost' isn't started: it needs");
    Running.Start();
    Frame();
    CHECK(missing.Count() == 2);

    bakery.Pays->Publish({ .Coins = 3 });
    CHECK(bakery.Coins == 3);
    CHECK(smith.Coins == 3);
    CHECK(far.Coins == 0);
    CHECK(lost.Coins == 0);
}

TEST_CASE_METHOD(Fixture, "A reactive value tells what it is at once, and then each change", "[runtime]")
{
    Purse purse;
    Ear& ear = World.CreateEntity("Ear").Emplace<Ear>();
    ear.OnStart = [&](Ear& self) { purse.Coins.Subscribe(&self, &Ear::Hear); };

    purse.Put(1);
    Running.Start();
    Frame();
    CHECK(ear.Heard == std::vector{ 6 });

    purse.Put(4);
    purse.Put(0);
    CHECK(ear.Heard == std::vector{ 6, 10 });
    CHECK(purse.Coins == 10);
}

TEST_CASE_METHOD(Fixture, "What a handler destroys in a round doesn't hear the rest, and what it moves does", "[runtime]")
{
    Ear& first = Listening("First");
    const Ear& moved = Listening("Moved");
    const Entity gone = Listening("Gone").GetEntity();
    Ear& speaker = World.CreateEntity("Speaker").Emplace<Ear>();
    speaker.OnStart = [this](Ear&) { Said.Send(1); }; // in a round, after the others subscribed

    std::vector<int> heardByGone;
    first.OnHeard = [&](int number)
    {
        if (number != 1)
            return;

        World.SetParent(moved.GetEntity(), first.GetEntity());
        gone.Destroy();
        Said.Send(2);
        CHECK(gone);
        heardByGone = gone.Get<Ear>().Heard;
    };

    Running.Start();
    Frame();
    CHECK_FALSE(gone);
    CHECK(heardByGone.empty());
    CHECK(moved.Heard == std::vector{ 2, 1 });
}

namespace
{
    // Has an event of its own, which goes with it
    class Horn : public Behaviour
    {
    public:
        Event<int> Blown;
        bool IsBlowing = false;

        void Update() override
        {
            if (IsBlowing)
                Blown.Send(1);
        }
    };

    void Describe(BehaviourBuilder<Horn>& horn) { horn.Named("horn", "Horn"); }
}

TEST_CASE_METHOD(Fixture, "A handler can destroy who sends the event in a round, and the others still hear it once", "[runtime]")
{
    Horn& horn = World.CreateEntity("Horn").Emplace<Horn>();
    const Entity sender = horn.GetEntity();
    Ear& first = World.CreateEntity("First").Emplace<Ear>();
    Ear& second = World.CreateEntity("Second").Emplace<Ear>();
    first.OnStart = [&](Ear& self) { horn.Blown.Subscribe(&self, &Ear::Hear); };
    second.OnStart = first.OnStart;
    first.OnHeard = [&](int) { sender.Destroy(); };

    Running.Start();
    Frame();
    horn.IsBlowing = true;
    Frame();
    Frame();
    CHECK_FALSE(sender);
    CHECK(first.Heard == std::vector{ 1 });
    CHECK(second.Heard == std::vector{ 1 });
}

TEST_CASE_METHOD(Fixture, "What a handler destroys or removes between frames is there until the next one", "[runtime]")
{
    Horn& horn = World.CreateEntity("Horn").Emplace<Horn>();
    const Entity sender = horn.GetEntity();
    Ear& first = World.CreateEntity("First").Emplace<Ear>();
    Ear& second = World.CreateEntity("Second").Emplace<Ear>();
    const Entity own = first.GetEntity();
    first.OnStart = [&](Ear& self) { horn.Blown.Subscribe(&self, &Ear::Hear); };
    second.OnStart = first.OnStart;
    Running.Start();
    Frame();

    SECTION("Its own entity and the sender of the event")
    {
        first.OnHeard = [&](int)
        {
            own.Destroy();
            sender.Destroy();
        };

        horn.Blown.Send(1);
        CHECK(own);
        CHECK(sender);
        CHECK(second.Heard == std::vector{ 1 });
        Frame();
        CHECK_FALSE(own);
        CHECK_FALSE(sender);
    }

    SECTION("Its own behaviour and the sender's")
    {
        first.OnHeard = [&](int)
        {
            own.Remove<Ear>();
            sender.Remove<Horn>();
        };

        horn.Blown.Send(1);
        CHECK(own.Has<Ear>());
        CHECK(sender.Has<Horn>());
        CHECK(second.Heard == std::vector{ 1 });
        Frame();
        CHECK_FALSE(own.Has<Ear>());
        CHECK_FALSE(sender.Has<Horn>());
    }

    SECTION("From the first value that a reactive one tells")
    {
        Purse purse;
        first.OnHeard = [&](int) { own.Destroy(); };

        purse.Coins.Subscribe(&first, &Ear::Hear);
        CHECK(own);
        Frame();
        CHECK_FALSE(own);
    }
}
