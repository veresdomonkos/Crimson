#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <entt/core/hashed_string.hpp>

#include <crimson/physics/physics_components.hpp>
#include <crimson/game/behaviour.hpp>
#include <crimson/game/game.hpp>
#include <crimson/game/scope.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/reflection/class_builder.hpp>
#include <crimson/reflection/erased_access.hpp>
#include <crimson/reflection/type_registry.hpp>

#include "support/log_counter.hpp"

using namespace crimson;
using crimson::tests::LogCounter;

// What the objects of a running scene are given, by the scopes on its entities
namespace
{
    struct Score
    {
        std::string Of;
    };

    void Describe(TypeBuilder<Score>& score) { score.Named("Score"); }

    // Shows the score that it was given
    class Sign : public Behaviour
    {
    public:
        Score* Shown = nullptr;
        ComponentID<TransformComponent> Place;
        std::vector<std::string> Seen; // each time it started, and with a minus when it stopped
        std::function<void()> OnMade;

        void OnCreated() override
        {
            if (const auto call = OnMade) // a copy, as it can replace itself
                call();
        }

        void OnConnected() override { Seen.push_back(Shown->Of); }
        void OnDisconnected() override { Seen.push_back("-" + Shown->Of); }

        [[nodiscard]] float Height() const { return Get(Place).Position.y; }
    };

    void Describe(BehaviourBuilder<Sign>& sign) { sign.Named("sign", "Sign").Inject(&Sign::Shown).Require(&Sign::Place); }

    // Needs another behaviour of its own entity
    class Frame : public Behaviour
    {
    public:
        Sign* Around = nullptr;
        std::string LastShown; // when it stopped

        void OnDisconnected() override { LastShown = Around->IsConnected() && Around->Shown ? Around->Shown->Of : "nothing"; }
    };

    void Describe(BehaviourBuilder<Frame>& frame) { frame.Named("frame", "Frame").Require(&Frame::Around); }

    // Is given the sign of an entity, which the scope names
    class Painter : public EntryPoint
    {
    public:
        Sign* Painted = nullptr;
        bool IsCreated = false;
        inline static Painter* Last = nullptr;

        Painter() { Last = this; }
        void OnCreated() override { IsCreated = true; }
    };

    void Describe(ClassBuilder<Painter>& painter) { painter.Named("Painter").Inject(&Painter::Painted); }

    class ScoreScope : public Scope
    {
    public:
        std::string Name;
        ComponentID<Sign> Borrowed;

        void Configure(ScopeContents& contents) override
        {
            if (!Name.empty())
                contents.Add<Score>().Of = Name;

            if (Borrowed)
            {
                contents.Add(Borrowed);
                contents.Add<Painter>();
            }
        }
    };

    void Describe(ScopeBuilder<ScoreScope>& scope)
    {
        scope.Named("scoreScope", "Score Scope").Export("name", &ScoreScope::Name).Export("borrowed", &ScoreScope::Borrowed);
    }

    class Egg;

    class Chicken : public EntryPoint
    {
    public:
        Egg* From = nullptr;
        inline static int Created = 0; // of all three kinds
        void OnCreated() override { ++Created; }
    };

    class Egg : public EntryPoint
    {
    public:
        Chicken* From = nullptr;
        void OnCreated() override { ++Chicken::Created; }
    };

    class Farmer : public EntryPoint
    {
    public:
        Chicken* Feeds = nullptr;
        void OnCreated() override { ++Chicken::Created; }
    };

    void Describe(ClassBuilder<Chicken>& chicken);
    void Describe(ClassBuilder<Egg>& egg);
    void Describe(ClassBuilder<Farmer>& farmer);

    void Describe(ClassBuilder<Chicken>& chicken) { chicken.Named("Chicken").Inject(&Chicken::From); }
    void Describe(ClassBuilder<Egg>& egg) { egg.Named("Egg").Inject(&Egg::From); }
    void Describe(ClassBuilder<Farmer>& farmer) { farmer.Named("Farmer").Inject(&Farmer::Feeds); }

    class Reading
    {
    public:
        virtual ~Reading() = default;

        [[nodiscard]] virtual int Read() const = 0;
    };

    void Describe(TypeBuilder<Reading>& reading) { reading.Named("Reading"); }

    // Its Reading is its second base, so that isn't at the address of the object
    class Clock : public EntryPoint, public Reading
    {
    public:
        [[nodiscard]] int Read() const override { return 7; }
    };

    void Describe(ClassBuilder<Clock>& clock) { clock.Named("Clock"); }

    class ClockScope : public Scope
    {
    public:
        void Configure(ScopeContents& contents) override { contents.AddAs<Reading, Clock>(); }
    };

    void Describe(ScopeBuilder<ClockScope>& scope) { scope.Named("clockScope", "Clock Scope"); }

    class Dial : public Behaviour
    {
    public:
        Reading* From = nullptr;
    };

    void Describe(BehaviourBuilder<Dial>& dial) { dial.Named("dial", "Dial").Inject(&Dial::From); }

    // The object that a script engine makes for each of a script class
    class ScriptBehaviour : public Behaviour
    {
    public:
        void* Given = nullptr;
        int Updates = 0;

        void Update() override { ++Updates; }
    };

    // Two scenes next to each other, each with a room in it
    struct Fixture
    {
        Scene World;
        Entity Left = World.CreateEntity("Left");
        Entity Right = World.CreateEntity("Right");
        Entity LeftRoom = World.CreateEntity("Left room", Left);
        Entity RightRoom = World.CreateEntity("Right room", Right);

        static void AddScope(Entity entity, std::string name) { entity.Emplace<ScoreScope>().Name = std::move(name); }
    };
}

TEST_CASE_METHOD(Fixture, "An object gets what the nearest scope above it has, and not what one next to it has", "[runtime]")
{
    AddScope(World.GetRoot(), "all");
    AddScope(Left, "left");
    AddScope(LeftRoom, "left room");
    const Sign& inRoom = LeftRoom.Emplace<Sign>(); // of the scope on its own entity
    const Sign& inLeft = Left.Emplace<Sign>();
    const Sign& inRight = RightRoom.Emplace<Sign>();

    Game game(World);
    game.Start();
    REQUIRE(inRoom.Shown);
    CHECK(inRoom.Shown->Of == "left room");
    CHECK(inLeft.Shown->Of == "left");
    CHECK(inRight.Shown->Of == "all");
}

TEST_CASE_METHOD(Fixture, "What an entity needs of itself is filled in, a component as its id", "[runtime]")
{
    AddScope(World.GetRoot(), "all");
    const Frame& frame = Left.Emplace<Frame>();
    const Sign& sign = Left.Emplace<Sign>();
    Left.Patch<TransformComponent>([](TransformComponent& transform) { transform.Position.y = 3.0f; });

    Game game(World);
    game.Start();
    CHECK(frame.Around == &sign);
    CHECK(sign.Height() == 3.0f);
}

TEST_CASE_METHOD(Fixture, "What misses something isn't started, and neither is what needs it, until a move gives it that", "[runtime]")
{
    const LogCounter missing(LogLevel::Error, "Sign on 'Right room' isn't started: it needs Score,");
    const LogCounter following(LogLevel::Error, "Frame on 'Right room' isn't started, as something that it needs isn't");

    AddScope(Left, "left");
    const Sign& sign = RightRoom.Emplace<Sign>();
    const Frame& frame = RightRoom.Emplace<Frame>();

    Game game(World);
    game.Start();
    game.RunFrame(0.0);
    CHECK(missing.Count() == 1);
    CHECK(following.Count() == 1);
    CHECK_FALSE(sign.IsConnected());
    CHECK_FALSE(frame.IsConnected());

    World.SetParent(RightRoom, Left);
    game.RunFrame(0.0);
    CHECK(sign.IsConnected());
    CHECK(frame.IsConnected());
    CHECK(sign.Shown->Of == "left");
}

TEST_CASE_METHOD(Fixture, "A move starts an object again only if it gets something else, with the old at hand while it stops", "[runtime]")
{
    AddScope(Left, "left");
    AddScope(Right, "right");
    AddScope(LeftRoom, {}); // has nothing itself
    const Entity shelf = World.CreateEntity("Shelf", LeftRoom);
    const Sign& sign = shelf.Emplace<Sign>();

    Game game(World);
    game.Start();
    game.RunFrame(0.0);

    World.SetParent(shelf, Left);
    game.RunFrame(0.0);
    CHECK(sign.Seen == std::vector<std::string>{ "left" });

    // With a scope between that moves too
    World.SetParent(shelf, LeftRoom);
    World.SetParent(LeftRoom, Right);
    game.RunFrame(0.0);
    CHECK(sign.Seen == std::vector<std::string>{ "left", "-left", "right" });

    // Out of every scope that has one
    const LogCounter missing(LogLevel::Error, "Sign on 'Shelf' isn't started");
    World.SetParent(LeftRoom, World.GetRoot());
    game.RunFrame(0.0);
    CHECK(missing.Count() == 1);
    CHECK_FALSE(sign.IsConnected());
    CHECK(sign.Shown == nullptr);
}

TEST_CASE("Objects that need each other are an error and don't start, and neither does who needs one", "[runtime]")
{
    const LogCounter circle(LogLevel::Error, "need each other, so none of them is started");
    const LogCounter following(LogLevel::Error, "Farmer isn't started");
    Chicken::Created = 0;

    Scene world;
    Game game(world);
    game.TopScope().Add<Farmer>();
    game.TopScope().Add<Chicken>();
    game.TopScope().Add<Egg>();
    game.Start();
    game.RunFrame(0.0);

    CHECK(circle.Count() == 1);
    CHECK(following.Count() == 1);
    CHECK(Chicken::Created == 0);
}

TEST_CASE("A second object of a type in one scope is an error, and the first is given", "[runtime]")
{
    const LogCounter errors(LogLevel::Error, "has a Score already");

    Scene world;
    Game game(world);
    const Score& first = game.TopScope().Add<Score>();
    game.TopScope().Add<Score>();
    CHECK(errors.Count() == 1);
    CHECK(game.Find<Score>() == &first);
}

TEST_CASE_METHOD(Fixture, "A scope has the behaviour that it names, and who was given it stops when that is destroyed", "[runtime]")
{
    AddScope(World.GetRoot(), "all");
    const Sign& sign = RightRoom.Emplace<Sign>();
    Left.Emplace<ScoreScope>().Borrowed = ComponentID<Sign>(RightRoom.Get<IdComponent>().Id);

    Game game(World);
    game.Start();
    game.RunFrame(0.0);
    const Painter& painter = *Painter::Last;
    REQUIRE(painter.IsConnected());
    CHECK(painter.Painted == &sign);

    // It is still there, and can be called, while it is switched off
    RightRoom.Emplace<InactiveComponent>();
    game.RunFrame(0.0);
    CHECK(painter.IsConnected());

    const LogCounter errors(LogLevel::Error, "Painter stops, as the Sign it was given is destroyed");

    SECTION("With its entity") { Right.Destroy(); }
    SECTION("Alone") { RightRoom.Remove<Sign>(); }

    game.RunFrame(0.0);
    CHECK(errors.Count() == 1);
    CHECK_FALSE(painter.IsConnected());
    CHECK(painter.Painted == nullptr);
}

TEST_CASE_METHOD(Fixture, "Who was given an object as its interface stops when that object goes", "[runtime]")
{
    Left.Emplace<ClockScope>();
    const Dial& dial = LeftRoom.Emplace<Dial>();

    Game game(World);
    game.Start();
    game.RunFrame(0.0);
    REQUIRE(dial.From);
    CHECK(dial.From->Read() == 7);

    const LogCounter errors(LogLevel::Error, "Dial on 'Left room' stops, as the Reading it was given is destroyed");
    Left.Remove<ClockScope>();
    CHECK(errors.Count() == 1);
    CHECK_FALSE(dial.IsConnected());
    CHECK(dial.From == nullptr);
}

TEST_CASE_METHOD(Fixture, "A scope can be added and removed while the game runs", "[runtime]")
{
    AddScope(World.GetRoot(), "all");
    const Sign& sign = LeftRoom.Emplace<Sign>();

    Game game(World);
    game.Start();
    game.RunFrame(0.0);

    AddScope(Left, "left");
    game.RunFrame(0.0);
    CHECK(sign.Shown->Of == "left");

    {
        const LogCounter errors(LogLevel::Error, "stops, as the Score it was given is destroyed");
        Left.Remove<ScoreScope>();
        CHECK(errors.Count() == 1);
    }

    game.RunFrame(0.0);
    REQUIRE(sign.IsConnected());
    CHECK(sign.Seen == std::vector<std::string>{ "all", "-all", "left", "-left", "all" });
}

TEST_CASE_METHOD(Fixture, "A behaviour whose class is only known at runtime is given what it needs and called like any other", "[runtime]")
{
    TypeRegistry types;
    TypeInfo& script = *types.RegisterRuntimeType("shopkeeper", "Shopkeeper");
    script.Needs.push_back({ &TypeOf<Score>(), NeedFrom::Scope, [](void* object, void* value) { static_cast<ScriptBehaviour*>(object)->Given = value; } });
    script.MakeRole<CodeComponentInfo>().Setup(entt::hashed_string::value(script.Id.c_str()), [&script]
    {
        auto made = std::make_unique<ScriptBehaviour>();
        void* object = made.get();
        return StoredCodeComponent{ std::move(made), ErasedAccess::Make(script, object) };
    });

    AddScope(Left, "left");
    LeftRoom.Emplace(script);
    const Sign& sign = LeftRoom.Emplace<Sign>();
    const LogCounter missing(LogLevel::Error, "Shopkeeper on 'Right room' isn't started: it needs Score,");
    RightRoom.Emplace(script);

    Game game(World);
    game.Start();
    game.RunFrame(0.0);
    CHECK(missing.Count() == 1);

    const auto& made = static_cast<const ScriptBehaviour&>(*World.Entities().FindObjectBase(LeftRoom.GetRaw(), script));
    CHECK(made.Given == sign.Shown);
    CHECK(made.Updates == 1);
    CHECK(made.Label() == "Shopkeeper on 'Left room'");

    LeftRoom.Remove(script);
    CHECK_FALSE(LeftRoom.Has(script));
}

namespace
{
    // Reaches for the body of an entity that it names, which may be gone
    class Reacher : public Behaviour
    {
    public:
        ComponentID<RigidBodyComponent> Target;

        [[nodiscard]] const RigidBodyComponent* Look() const { return TryGet(Target); }
        [[nodiscard]] bool Weigh(float mass) const { return TryPatch(Target, [&](RigidBodyComponent& body) { body.Mass = mass; }); }
    };

    void Describe(BehaviourBuilder<Reacher>& reacher) { reacher.Named("reacher", "Reacher"); }
}

TEST_CASE("A behaviour gets nothing from a target that is gone, and writes nothing to it", "[injection]")
{
    TypeRegistry types;
    REQUIRE(types.Register<Reacher>());

    Scene world;
    const Entity crate = world.CreateEntity("Crate");
    crate.Emplace<RigidBodyComponent>();

    Reacher& reacher = world.CreateEntity("Hand").Emplace<Reacher>();
    reacher.Target = ComponentID<RigidBodyComponent>(crate.Get<IdComponent>().Id);

    REQUIRE(reacher.Weigh(3.0f));
    REQUIRE(reacher.Look());
    CHECK(reacher.Look()->Mass == 3.0f);

    SECTION("Its entity is destroyed")
    {
        crate.Destroy();
    }

    SECTION("Its component is removed")
    {
        crate.Remove<RigidBodyComponent>();
    }

    SECTION("None was picked")
    {
        reacher.Target = {};
    }

    CHECK_FALSE(reacher.Look());
    CHECK_FALSE(reacher.Weigh(5.0f));
}

TEST_CASE_METHOD(Fixture, "What is given something that is destroyed before it was created isn't created either", "[injection]")
{
    AddScope(World.GetRoot(), "all");
    Left.Emplace<Sign>().OnMade = [&] { Right.Destroy(); };
    RightRoom.Emplace<Sign>();
    LeftRoom.Emplace<ScoreScope>().Borrowed = ComponentID<Sign>(RightRoom.Get<IdComponent>().Id);

    Game game(World);
    game.Start();
    const LogCounter errors(LogLevel::Error, "Painter stops, as the Sign it was given is destroyed");
    game.RunFrame(0.0);
    CHECK(errors.Count() == 1);
    CHECK_FALSE(Painter::Last->IsCreated);
    CHECK(Painter::Last->Painted == nullptr);
}

TEST_CASE_METHOD(Fixture, "When a move takes away what an object needs, what was given that object stops before it", "[injection]")
{
    AddScope(Left, "left");
    const Sign& sign = LeftRoom.Emplace<Sign>();
    const Frame& frame = LeftRoom.Emplace<Frame>();

    Game game(World);
    game.Start();
    game.RunFrame(0.0);

    World.SetParent(LeftRoom, Right);
    game.RunFrame(0.0);
    CHECK_FALSE(sign.IsConnected());
    CHECK_FALSE(frame.IsConnected());
    CHECK(frame.LastShown == "left");
}

TEST_CASE_METHOD(Fixture, "Removing a second scope, which did nothing, leaves the first one be", "[injection]")
{
    const LogCounter second(LogLevel::Error, "An entity has one scope, so its Clock Scope does nothing");
    AddScope(Left, "left");
    const Sign& sign = LeftRoom.Emplace<Sign>();

    Game game(World);
    game.Start();
    game.RunFrame(0.0);
    Left.Emplace<ClockScope>();
    game.RunFrame(0.0);
    CHECK(second.Count() == 1);

    Left.Remove<ClockScope>();
    game.RunFrame(0.0);
    CHECK(sign.IsConnected());
    CHECK(sign.Seen == std::vector<std::string>{ "left" });
}

TEST_CASE_METHOD(Fixture, "A scope that is added, removed and added again between two frames is one", "[injection]")
{
    const LogCounter second(LogLevel::Error, "An entity has one scope");
    const Sign& sign = LeftRoom.Emplace<Sign>();
    AddScope(World.GetRoot(), "all");

    Game game(World);
    game.Start();
    game.RunFrame(0.0);

    AddScope(Left, "left");
    Left.Remove<ScoreScope>();
    AddScope(Left, "left again");
    game.RunFrame(0.0);
    CHECK(second.Count() == 0);
    CHECK(sign.Shown->Of == "left again");
}

TEST_CASE_METHOD(Fixture, "What is left on an entity after the game has nothing of it any more", "[injection]")
{
    AddScope(Left, "left");
    const Sign& sign = LeftRoom.Emplace<Sign>();
    {
        Game game(World);
        game.Start();
        game.RunFrame(0.0);
        CHECK(sign.Shown);
    }
    CHECK(sign.Shown == nullptr);
}

TEST_CASE_METHOD(Fixture, "What moves out of something that moved in the same round gets what is there now", "[injection]")
{
    AddScope(World.GetRoot(), "all");
    AddScope(Left, "left");
    const Entity shelf = World.CreateEntity("Shelf", LeftRoom);
    const Sign& sign = shelf.Emplace<Sign>();

    Game game(World);
    game.Start();
    game.RunFrame(0.0);

    World.SetParent(LeftRoom, World.GetRoot());
    World.SetParent(shelf, World.GetRoot());
    game.RunFrame(0.0);
    CHECK(sign.Seen == std::vector<std::string>{ "left", "-left", "all" });
}

TEST_CASE_METHOD(Fixture, "Who outside was given something of a subtree that moves with its scope keeps it, and both go on", "[injection]")
{
    AddScope(World.GetRoot(), "all");
    AddScope(LeftRoom, "left room");
    const Entity shelf = World.CreateEntity("Shelf", LeftRoom);
    const Sign& sign = shelf.Emplace<Sign>();
    RightRoom.Emplace<ScoreScope>().Borrowed = ComponentID<Sign>(shelf.Get<IdComponent>().Id);

    Game game(World);
    game.Start();
    game.RunFrame(0.0);

    World.SetParent(LeftRoom, Right);
    game.RunFrame(0.0);
    CHECK(sign.Seen == std::vector<std::string>{ "left room" });
    CHECK(sign.IsConnected());
    CHECK(Painter::Last->IsConnected());
    CHECK(Painter::Last->Painted == &sign);
}
