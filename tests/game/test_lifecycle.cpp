#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <crimson/physics/physics_components.hpp>
#include <crimson/game/behaviour.hpp>
#include <crimson/game/frame_part.hpp>
#include <crimson/game/game.hpp>
#include <crimson/game/scope.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/reflection/class_builder.hpp>

#include "support/log_counter.hpp"

using namespace crimson;
using crimson::tests::LogCounter;

// When the objects of a running scene are called
namespace
{
    using Lines = std::vector<std::string>;

    // What was called, in order
    struct Journal
    {
        Lines Written;

        Lines Take() { return std::exchange(Written, {}); }
    };

    void Describe(TypeBuilder<Journal>& journal) { journal.Named("Journal"); }

    // Notes when it comes and goes, by its entity's name, and does what the test says while it is updated
    class Noted : public Behaviour
    {
    public:
        Journal* Notes = nullptr;
        std::function<void()> OnUpdate;
        std::function<void(std::string_view)> OnNoted; // with what was called
        int Updates = 0;

        void OnCreated() override { Note("created"); }
        void OnConnected() override { Note("connected"); }
        void OnDisconnected() override { Note("disconnected"); }
        void OnDestroyed() override { Note("destroyed"); }

        void Update() override
        {
            ++Updates;
            if (const auto call = OnUpdate) // a copy, as it can replace itself
                call();
        }
    private:
        void Note(const std::string& what) const
        {
            Notes->Written.push_back(GetEntity().Get<NameComponent>().Name + " " + what);
            if (const auto call = OnNoted) // a copy, as it can replace itself
                call(what);
        }
    };

    void Describe(BehaviourBuilder<Noted>& noted) { noted.Named("noted", "Noted").Inject(&Noted::Notes); }

    // Requires the other one on its entity
    class Companion : public Behaviour
    {
    public:
        Noted* Of = nullptr;
    };

    void Describe(BehaviourBuilder<Companion>& companion) { companion.Named("companion", "Companion").Require(&Companion::Of); }

    // Two in a scope, of which one needs the other
    class First : public EntryPoint
    {
    public:
        Journal* Notes = nullptr;
        void OnCreated() override { Notes->Written.push_back("First created"); }
        void OnConnected() override { Notes->Written.push_back("First connected"); }
        void Update() override { Notes->Written.push_back("First update"); }
        void OnDisconnected() override { Notes->Written.push_back("First disconnected"); }
        void OnDestroyed() override { Notes->Written.push_back("First destroyed"); }
    };

    class Second : public EntryPoint
    {
    public:
        Journal* Notes = nullptr;
        First* Before = nullptr;
        void OnCreated() override { Notes->Written.push_back("Second created"); }
        void OnConnected() override { Notes->Written.push_back("Second connected"); }
        void Update() override { Notes->Written.push_back("Second update"); }
        void OnDisconnected() override { Notes->Written.push_back("Second disconnected"); }
        void OnDestroyed() override { Notes->Written.push_back("Second destroyed"); }
    };

    void Describe(ClassBuilder<First>& first) { first.Named("First").Inject(&First::Notes); }
    void Describe(ClassBuilder<Second>& second) { second.Named("Second").Inject(&Second::Notes).Inject(&Second::Before); }

    class OrderedScope : public Scope
    {
    public:
        void Configure(ScopeContents& contents) override
        {
            contents.Add<Second>();
            contents.Add<First>();
        }
    };

    void Describe(ScopeBuilder<OrderedScope>& scope) { scope.Named("orderedScope", "Ordered Scope"); }

    // Notes the parts of a frame
    class Framed : public EntryPoint, public FramePart
    {
    public:
        Journal* Notes = nullptr;
        Time* Now = nullptr;
        std::vector<Time> Times;

        void BeforePhysics() override { Note("before"); }
        void AfterPhysics() override { Note("after"); }
        void Update() override { Note("update"); }
        void LateUpdate() override { Note("late"); }

        void BeginFrame(float) override { Notes->Written.push_back("begin frame"); }
        void SendEvents() override { Notes->Written.push_back(IsConnected() ? "send" : "send too early"); }
        void BeginStep() override { Notes->Written.push_back("begin step"); }
        void Step(float) override { Notes->Written.push_back("step"); }
        void EndSteps() override { Notes->Written.push_back("end steps"); }
        void Show(float) override { Notes->Written.push_back("show"); }
    private:
        void Note(const char* what)
        {
            Notes->Written.push_back(what);
            Times.push_back(*Now);
        }
    };

    void Describe(ClassBuilder<Framed>& framed) { framed.Named("Framed").Inject(&Framed::Notes).Inject(&Framed::Now); }

    struct Fixture
    {
        Scene World;
        Game Running{ World, { .Step = 0.25, .LongestFrame = 1.0 } };
        Journal& Notes = Running.TopScope().Add<Journal>();

        Noted& Add(std::string name, Entity parent = {})
        {
            return (parent ? World.CreateEntity(std::move(name), parent) : World.CreateEntity(std::move(name))).Emplace<Noted>();
        }

        void Frame() { Running.RunFrame(0.0); }
    };
}

TEST_CASE_METHOD(Fixture, "What is injected starts before who gets it, is updated before it, and stops after it", "[runtime]")
{
    const Entity level = World.CreateEntity("Level");
    level.Emplace<OrderedScope>();

    Running.Start();
    CHECK(Notes.Take() == Lines{ "First created", "Second created" });

    Frame();
    CHECK(Notes.Take() == Lines{ "First connected", "Second connected", "First update", "Second update" });

    // Also when both are switched off and on
    level.Emplace<InactiveComponent>();
    Frame();
    CHECK(Notes.Take() == Lines{ "Second disconnected", "First disconnected" });
    level.Remove<InactiveComponent>();
    Frame();
    CHECK(Notes.Take() == Lines{ "First connected", "Second connected", "First update", "Second update" });

    level.Destroy();
    CHECK(Notes.Take() == Lines{ "Second disconnected", "Second destroyed", "First disconnected", "First destroyed" });
}

TEST_CASE("Stopping the game stops everything, and the scene can run again", "[runtime]")
{
    Journal notes;
    Scene world;
    const Noted& noted = world.CreateEntity("Rock").Emplace<Noted>();

    for (int run = 0; run < 2; ++run)
    {
        {
            Game game(world);
            game.TopScope().Add(notes);
            game.Start();
            game.RunFrame(0.0);
            CHECK(noted.IsConnected());
        }

        CHECK(notes.Take() == Lines{ "Rock created", "Rock connected", "Rock disconnected", "Rock destroyed" });
        CHECK_FALSE(noted.IsConnected());
    }
}

TEST_CASE_METHOD(Fixture, "The parts of a frame run in order, those around physics once for each step that is due", "[runtime]")
{
    Framed& framed = Running.TopScope().Add<Framed>();
    Running.Drive(framed);
    Running.Start();

    Running.RunFrame(0.5);
    CHECK(Notes.Take() == Lines{ "begin frame", "send", "begin step", "before", "step", "after", "begin step", "before", "step", "after",
                                  "end steps", "show", "update", "late", "show" });
    framed.Times.clear();

    SECTION("What isn't a whole step is kept for the next frame")
    {
        Running.RunFrame(0.125);
        REQUIRE(framed.Times.size() == 2);
        CHECK(framed.Times[0].Delta == 0.125f);
        CHECK(framed.Times[0].Elapsed == 0.5);
        CHECK(framed.Times[0].StepFraction == 0.5f);

        framed.Times.clear();
        Running.RunFrame(0.1875);
        REQUIRE(framed.Times.size() == 4);
        CHECK(framed.Times[0].Delta == 0.25f);
        CHECK(framed.Times[0].Elapsed == 0.5);
        CHECK(framed.Times[2].Delta == 0.1875f);
        CHECK(framed.Times[2].StepFraction == 0.25f);
    }

    SECTION("One that is too long counts as the longest")
    {
        Running.RunFrame(60.0);
        CHECK(framed.Times.size() == 4 * 2 + 2);
        CHECK(framed.Times.back().Delta == 1.0f);
    }
}

TEST_CASE_METHOD(Fixture, "What the game drives is called in the order it was added", "[runtime]")
{
    struct Part final : FramePart
    {
        Journal& Notes;
        std::string Name;

        Part(Journal& notes, std::string name) : Notes(notes), Name(std::move(name)) {}
        void BeginStep() override { Notes.Written.push_back(Name + " begin"); }
        void Step(float) override { Notes.Written.push_back(Name + " step"); }
    };

    Part first(Notes, "first");
    Part second(Notes, "second");
    Running.Drive(first);
    Running.Drive(second);
    Running.Start();

    Running.RunFrame(0.25);
    CHECK(Notes.Take() == Lines{ "first begin", "second begin", "first step", "second step" });
}

TEST_CASE("A step that isn't an exact number comes once in each frame as long as it", "[runtime]")
{
    Journal notes;
    Scene world;
    Game game(world, { .Step = 0.01 });
    game.TopScope().Add(notes);
    const Framed& framed = game.TopScope().Add<Framed>();
    game.Start();

    for (int i = 0; i < 1000; ++i)
        game.RunFrame(0.01);

    CHECK(framed.Times.size() == 4000);
}

TEST_CASE_METHOD(Fixture, "What is off all along is never created, and what is destroyed while it is off is only told that", "[runtime]")
{
    const Noted& rock = Add("Rock");
    const Noted& never = Add("Never");
    never.GetEntity().Emplace<InactiveComponent>();

    Running.Start();
    Frame();
    CHECK(Notes.Take() == Lines{ "Rock created", "Rock connected" });

    never.GetEntity().Destroy();
    rock.GetEntity().Emplace<InactiveComponent>();
    Frame();
    CHECK(Notes.Take() == Lines{ "Rock disconnected" });

    rock.GetEntity().Destroy();
    CHECK(Notes.Take() == Lines{ "Rock destroyed" });
}

TEST_CASE_METHOD(Fixture, "What is destroyed in a round isn't called any more, and is gone at its end", "[runtime]")
{
    Noted& killer = Add("Killer");
    const Noted& victim = Add("Victim");
    const Noted& child = Add("Child", victim.GetEntity());
    const Noted& saved = Add("Saved", victim.GetEntity());
    const Entity entity = victim.GetEntity();
    const Entity home = World.CreateEntity("Home");

    Running.Start();
    Frame();
    Notes.Take();

    // The turn of the others comes after it
    killer.OnUpdate = [&]
    {
        CHECK(World.SetParent(saved.GetEntity(), home));
        victim.Destroy();
        victim.Destroy();
        CHECK(entity);
        CHECK(child.IsDestroyed());
        CHECK(child.Updates == 1); // of the frame before
        CHECK_FALSE(World.SetParent(child.GetEntity(), home));
        CHECK(Notes.Written.empty());
        killer.OnUpdate = {};
    };

    Frame();
    CHECK_FALSE(entity);
    CHECK(Notes.Take() == Lines{ "Child disconnected", "Child destroyed", "Victim disconnected", "Victim destroyed" });
    CHECK(saved.IsConnected());
    CHECK(saved.Updates == 2);
}

TEST_CASE_METHOD(Fixture, "What is destroyed between frames, as by the editor, is gone at once", "[runtime]")
{
    const Entity rock = Add("Rock").GetEntity();
    Running.Start();
    Frame();
    Notes.Take();

    rock.Destroy();
    CHECK_FALSE(rock);
    CHECK(Notes.Take() == Lines{ "Rock disconnected", "Rock destroyed" });
}

TEST_CASE_METHOD(Fixture, "A component that is removed in a round is there until its end, and stays if it is added again", "[runtime]")
{
    Noted& rock = Add("Rock");
    const Noted& other = Add("Other");
    const Entity entity = rock.GetEntity();
    entity.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Mass = 5.0f });
    entity.Emplace<ColliderComponent>();

    rock.OnUpdate = [&]
    {
        entity.Remove<RigidBodyComponent>();
        entity.Remove<ColliderComponent>();
        other.GetEntity().Remove<Noted>();
        CHECK(entity.Has<RigidBodyComponent>());
        CHECK(other.GetEntity().Has<Noted>());

        entity.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Mass = 7.0f });
        rock.OnUpdate = {};
    };

    Running.Start();
    Frame();
    REQUIRE(entity.Has<RigidBodyComponent>());
    CHECK(entity.Get<RigidBodyComponent>().Mass == 7.0f);
    CHECK_FALSE(entity.Has<ColliderComponent>());
    CHECK(Notes.Take() == Lines{ "Rock created", "Other created", "Rock connected", "Other connected", "Other disconnected", "Other destroyed" });
}

TEST_CASE_METHOD(Fixture, "What is added while the game runs starts at the end of the round", "[runtime]")
{
    Noted& maker = Add("Maker");
    maker.OnUpdate = [&]
    {
        Add("Made");
        CHECK(Notes.Written == Lines{ "Maker created", "Maker connected" });
        maker.OnUpdate = {};
    };

    Running.Start();
    Frame();
    CHECK(Notes.Take() == Lines{ "Maker created", "Maker connected", "Made created", "Made connected" });

    // Between frames, when the next one begins
    Add("Later");
    CHECK(Notes.Take().empty());
    Frame();
    CHECK(Notes.Take() == Lines{ "Later created", "Later connected" });
}

TEST_CASE_METHOD(Fixture, "What is thrown in a callback is logged with the object, and the others go on", "[runtime]")
{
    Add("Bad").OnUpdate = [] { throw std::runtime_error("no ammunition"); };
    const Noted& good = Add("Good");

    const LogCounter errors(LogLevel::Error, "Noted on 'Bad' failed in Update: no ammunition");
    Running.Start();
    Frame();
    Frame();
    CHECK(errors.Count() == 2);
    CHECK(good.Updates == 2);
}

TEST_CASE_METHOD(Fixture, "What is destroyed by what starts before it isn't created any more", "[runtime]")
{
    Noted& first = Add("First");
    const Entity second = Add("Second").GetEntity();
    first.GetEntity().Emplace<InactiveComponent>();
    second.Emplace<InactiveComponent>();
    first.OnNoted = [&](std::string_view what)
    {
        if (what == "created")
            second.Destroy();
    };

    Running.Start();
    Frame();
    first.GetEntity().Remove<InactiveComponent>();
    second.Remove<InactiveComponent>();
    Frame();
    CHECK_FALSE(second);
    CHECK(Notes.Take() == Lines{ "First created", "First connected" });
}

TEST_CASE_METHOD(Fixture, "All that goes with an entity is destroyed before any of it is told, also between frames", "[runtime]")
{
    Noted& killer = Add("Killer");
    const Noted& parent = Add("Parent");
    Noted& child = Add("Child", parent.GetEntity());
    const Entity goes = parent.GetEntity();
    const Entity home = World.CreateEntity("Home");
    Entity made;
    child.OnNoted = [&](std::string_view what)
    {
        if (what != "disconnected")
            return;

        CHECK(parent.IsDestroyed());
        CHECK_FALSE(World.SetParent(child.GetEntity(), home));

        // What comes under it goes with it, and never starts
        made = Add("Made", goes).GetEntity();
        CHECK_FALSE(World.SetParent(made, home));
    };

    Running.Start();
    Frame();
    Notes.Take();

    SECTION("Between frames") { goes.Destroy(); }
    SECTION("In a round")
    {
        killer.OnUpdate = [&]
        {
            killer.OnUpdate = {};
            goes.Destroy();
        };
    }

    Frame();
    CHECK_FALSE(goes);
    CHECK_FALSE(made);
    CHECK(Notes.Take() == Lines{ "Child disconnected", "Child destroyed", "Parent disconnected", "Parent destroyed" });
}

TEST_CASE_METHOD(Fixture, "A removed behaviour is on its entity while it is told, and can't be added again from there", "[runtime]")
{
    Noted& rock = Add("Rock");
    Noted& remover = Add("Remover");
    const Entity entity = rock.GetEntity();
    entity.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Mass = 5.0f });
    rock.OnNoted = [&](std::string_view what)
    {
        if (what != "disconnected")
            return;

        CHECK(entity.TryGet<Noted>() == &rock);
        CHECK(&entity.Emplace<Noted>() == &rock);
        entity.Remove<Noted>(); // does nothing
        entity.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Mass = 7.0f }); // which a plain component allows
    };

    const std::vector<const TypeInfo*> both{ &TypeOf<Noted>(), &TypeOf<RigidBodyComponent>() };
    const LogCounter refused(LogLevel::Error, "Can't add the Noted again while it is being removed");
    Running.Start();
    Frame();
    Notes.Take();

    SECTION("Between frames") { World.Entities().Remove(entity.GetRaw(), both); }
    SECTION("In a round")
    {
        remover.OnUpdate = [&]
        {
            remover.OnUpdate = {};
            World.Entities().Remove(entity.GetRaw(), both);
        };
    }

    Frame();
    CHECK(refused.Count() == 1);
    CHECK_FALSE(entity.Has<Noted>());
    CHECK(entity.Get<RigidBodyComponent>().Mass == 7.0f);
    CHECK(Notes.Take() == Lines{ "Rock disconnected", "Rock destroyed" });
}

TEST_CASE_METHOD(Fixture, "What is added while the behaviour that it requires is removed gets a new one", "[runtime]")
{
    Noted& rock = Add("Rock");
    const Entity entity = rock.GetEntity();
    rock.OnNoted = [&](std::string_view what)
    {
        if (what == "disconnected")
            entity.Emplace<Companion>();
    };

    Running.Start();
    Frame();
    Notes.Take();
    entity.Remove<Noted>();
    Frame();

    REQUIRE(entity.Has<Noted>());
    CHECK(entity.Get<Companion>().Of == &entity.Get<Noted>());
    CHECK(entity.Get<Companion>().IsConnected());
    CHECK(Notes.Take() == Lines{ "Rock disconnected", "Rock destroyed", "Rock created", "Rock connected" });
}

TEST_CASE_METHOD(Fixture, "Changes that never settle are left for later, with an error", "[runtime]")
{
    Noted& blinking = Add("Blinking");
    const Entity entity = blinking.GetEntity();
    blinking.OnNoted = [&](std::string_view what)
    {
        if (what == "connected")
            entity.Emplace<InactiveComponent>();
        else if (what == "disconnected")
            entity.Remove<InactiveComponent>();
    };

    const LogCounter errors(LogLevel::Error, "Changes never settle");
    Running.Start();
    Frame();
    CHECK(errors.Count() > 0);

    blinking.OnNoted = {};
    if (entity.Has<InactiveComponent>()) // where it was left
        entity.Remove<InactiveComponent>();
    Frame();
    CHECK(blinking.IsConnected());
}

TEST_CASE_METHOD(Fixture, "What was removed twice in a round, and is added again after the first, stays", "[runtime]")
{
    Noted& remover = Add("Remover");
    Noted& other = Add("Other");
    const Entity entity = Add("Rock").GetEntity();
    other.OnNoted = [&](std::string_view what)
    {
        if (what == "destroyed")
            entity.Emplace<Noted>();
    };
    remover.OnUpdate = [&]
    {
        remover.OnUpdate = {};
        entity.Remove<Noted>();
        other.GetEntity().Remove<Noted>();
        entity.Remove<Noted>();
    };

    Running.Start();
    Frame();
    REQUIRE(entity.Has<Noted>());
    CHECK(entity.Get<Noted>().IsConnected());
}

TEST_CASE_METHOD(Fixture, "What is about to be removed stays if something that requires it is added", "[runtime]")
{
    Noted& rock = Add("Rock");
    const Entity entity = rock.GetEntity();
    bool isAgain = false;

    SECTION("For the first time") {}
    SECTION("Again")
    {
        entity.Emplace<Companion>();
        isAgain = true;
    }

    rock.OnUpdate = [&]
    {
        rock.OnUpdate = {};
        if (isAgain)
            entity.Remove<Companion>();
        entity.Remove<Noted>();
        entity.Emplace<Companion>();
    };

    Running.Start();
    Frame();
    REQUIRE(entity.Has<Noted>());
    REQUIRE(entity.Has<Companion>());
    CHECK(entity.Get<Companion>().Of == &rock);
    CHECK(entity.Get<Companion>().IsConnected());
    CHECK(Notes.Take() == Lines{ "Rock created", "Rock connected" });
}

TEST_CASE("What is destroyed and removed while the game stops is gone after it", "[runtime]")
{
    Journal notes;
    Scene world;
    const Entity crate = world.CreateEntity("Crate");
    const Entity rock = world.CreateEntity("Rock");
    rock.Emplace<RigidBodyComponent>();
    rock.Emplace<Noted>().OnNoted = [&](std::string_view what)
    {
        if (what != "destroyed")
            return;

        crate.Destroy();
        rock.Remove<RigidBodyComponent>();
    };

    {
        Game game(world);
        game.TopScope().Add(notes);
        game.Start();
        game.RunFrame(0.0);
    }

    CHECK_FALSE(crate);
    CHECK_FALSE(rock.Has<RigidBodyComponent>());
    CHECK(rock.Has<Noted>());
}

TEST_CASE("Stopping while things wait to start, stop and move only ends what ran", "[runtime]")
{
    Journal notes;
    Scene world;
    const Entity runs = world.CreateEntity("Runs");
    const Entity off = world.CreateEntity("Off");
    runs.Emplace<Noted>();
    off.Emplace<Noted>();
    off.Emplace<InactiveComponent>();

    {
        Game game(world);
        game.TopScope().Add(notes);
        game.Start();
        game.RunFrame(0.0);
        notes.Take();

        world.CreateEntity("Added").Emplace<Noted>();
        off.Remove<InactiveComponent>();
        runs.Emplace<InactiveComponent>();
        world.SetParent(runs, off);
    }

    CHECK(notes.Take() == Lines{ "Runs disconnected", "Runs destroyed" });
}
