#include <catch2/catch_test_macros.hpp>

#include <string>
#include <utility>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/physics/physics_components.hpp>
#include <crimson/scene/behaviour_builder.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/entity_copy.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/reflection/any_value.hpp>

#include "support/log_counter.hpp"
#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;
using crimson::tests::WrittenScene;

namespace
{
    class Engine : public CodeComponent
    {
    public:
        float Power = 2.0f;
        int Turns = 0; // of the running scene, so not exported
    };

    void Describe(BehaviourBuilder<Engine>& engine) { engine.Named("engine", "Engine").Export("power", &Engine::Power); }

    class Wheel : public CodeComponent
    {
    public:
        ComponentID<Engine> TurnedBy;
        Engine* Own = nullptr;
        ComponentID<RigidBodyComponent> Body;
    };

    void Describe(BehaviourBuilder<Wheel>& wheel)
    {
        wheel.Named("wheel", "Wheel").Export("turnedBy", &Wheel::TurnedBy).Require(&Wheel::Own).Require(&Wheel::Body);
    }

    // Requires a wheel, which requires more
    class Axle : public CodeComponent
    {
    public:
        Wheel* Turns = nullptr;
    };

    void Describe(BehaviourBuilder<Axle>& axle) { axle.Named("axle", "Axle").Require(&Axle::Turns); }

    // Each of the two requires the other
    class Right;

    class Left : public CodeComponent
    {
    public:
        Right* Other = nullptr;
    };

    class Right : public CodeComponent
    {
    public:
        Left* Other = nullptr;
    };

    void Describe(BehaviourBuilder<Left>& left) { left.Named("left", "Left").Require(&Left::Other); }
    void Describe(BehaviourBuilder<Right>& right) { right.Named("right", "Right").Require(&Right::Other); }

    struct Fixture
    {
        TempFolder Temp;
        ProjectRuntime Runtime{ GetEngineResources(), [](TypeRegistry& types)
        {
            RegisterEngineTypes(types);
            types.Register<Engine>();
            types.Register<Wheel>();
            types.Register<Axle>();
            types.Register<Left>();
            types.Register<Right>();
        }, Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        Scene World;
    };
}

TEST_CASE_METHOD(Fixture, "An object on an entity stays where it is in memory, and knows its entity", "[code components]")
{
    const Entity first = World.CreateEntity("First");
    Engine& engine = first.Emplace<Engine>();
    CHECK(engine.GetEntity() == first);

    std::vector<Entity> others;
    for (int i = 0; i < 2000; ++i)
        others.push_back(World.CreateEntity("Other"));
    for (const Entity other : others)
        other.Emplace<Engine>();
    others.front().Destroy();

    CHECK(&first.Get<Engine>() == &engine);
    CHECK(first.Has<Engine>());
    CHECK_FALSE(others[1].Has<Wheel>());
    CHECK(others[1].TryGet<Wheel>() == nullptr);

    first.Remove<Engine>();
    CHECK_FALSE(first.Has<Engine>());
}

TEST_CASE_METHOD(Fixture, "A copy of an object is a new one with the exported fields only", "[code components]")
{
    const Entity car = World.CreateEntity("Car");
    Engine& engine = car.Emplace<Engine>();
    engine.Power = 7.0f;
    engine.Turns = 100;

    SECTION("With its entity")
    {
        const Entity copy = CopyEntity(car, World.Entities(), World.GetRoot(), Runtime.Types());
        REQUIRE(copy.Has<Engine>());
        CHECK(&copy.Get<Engine>() != &engine);
        CHECK(copy.Get<Engine>().GetEntity() == copy);
        CHECK(copy.Get<Engine>().Power == 7.0f);
        CHECK(copy.Get<Engine>().Turns == 0);
    }

    SECTION("As a value of the editor, and back")
    {
        const AnyValue value = AnyValue::CopyOf(car.Find(TypeOf<Engine>()));
        const AnyValue copy = value;
        engine.Power = 1.0f;

        car.Patch(TypeOf<Engine>(), [&](MutAnyPtr target) { TypeOf<Engine>().Object.Assign(target, copy.View()); });
        CHECK(&car.Get<Engine>() == &engine);
        CHECK(engine.Power == 7.0f);
        CHECK(engine.Turns == 100);
    }
}

TEST_CASE_METHOD(Fixture, "Objects are saved in a scene file and read back, with what they name", "[code components]")
{
    const Entity car = World.CreateEntity("Car");
    car.Emplace<Engine>().Power = 7.0f;
    const Entity wheel = World.CreateEntity("Wheel", car);
    wheel.Emplace<Wheel>().TurnedBy = ComponentID<Engine>(car.Get<IdComponent>().Id);

    const std::string text = WrittenScene(Assets, World);
    Temp.Write("car.scene", text);
    Assets.Refresh();
    const SceneID id = Assets.Load<SceneAsset>("car.scene");

    Scene read;
    read.Open(Assets.Get(id), Assets, id);
    CHECK(WrittenScene(Assets, read) == text);

    const Entity readWheel = read.FindEntity(wheel.Get<IdComponent>().Id);
    REQUIRE(readWheel);
    const Entity turnedBy = read.FindEntity(readWheel.Get<Wheel>().TurnedBy);
    REQUIRE(turnedBy);
    CHECK(turnedBy.Get<Engine>().Power == 7.0f);
}

TEST_CASE_METHOD(Fixture, "What an object on the same entity requires can't be removed before it", "[code components]")
{
    const Entity car = World.CreateEntity("Car");
    car.Emplace<Engine>();
    car.Emplace<RigidBodyComponent>();
    car.Emplace<Wheel>();

    const LogCounter errors(LogLevel::Error, "as the Wheel on the same entity requires it");
    car.Remove<Engine>();
    car.Remove<RigidBodyComponent>();
    CHECK(errors.Count() == 2);
    CHECK(car.Has<Engine>());
    CHECK(car.Has<RigidBodyComponent>());

    SECTION("After it")
    {
        car.Remove<Wheel>();
        car.Remove<Engine>();
        CHECK_FALSE(car.Has<Engine>());
    }

    SECTION("With it, in any order")
    {
        const std::vector<const TypeInfo*> all{ &TypeOf<Engine>(), &TypeOf<RigidBodyComponent>(), &TypeOf<Wheel>() };
        World.Entities().Remove(car.GetRaw(), all);
        CHECK_FALSE(car.Has<Engine>());
        CHECK_FALSE(car.Has<Wheel>());
    }

    SECTION("With the entity")
    {
        car.Destroy();
        CHECK_FALSE(car);
    }

    CHECK(errors.Count() == 2);
}

TEST_CASE_METHOD(Fixture, "Adding a component adds what it requires, and what that requires", "[code components]")
{
    const Entity car = World.CreateEntity("Car");

    SECTION("Nested")
    {
        car.Emplace<Axle>();
        CHECK(car.Has<Wheel>());
        CHECK(car.Has<Engine>());
        CHECK(car.Has<RigidBodyComponent>());
    }

    SECTION("Each other")
    {
        car.Emplace<Left>();
        CHECK(car.Has<Left>());
        CHECK(car.Has<Right>());
    }
}

TEST_CASE_METHOD(Fixture, "Adding what is there because it is required is refused, and changes nothing", "[code components]")
{
    const Entity car = World.CreateEntity("Car");
    car.Emplace<Axle>();
    car.Get<Engine>().Power = 7.0f;

    const LogCounter errors(LogLevel::Error, "already, as");
    car.Emplace<RigidBodyComponent>(RigidBodyComponent{ .Mass = 5.0f });
    CHECK(car.Get<RigidBodyComponent>() == RigidBodyComponent{});

    car.Emplace(TypeOf<Engine>());
    CHECK(car.Get<Engine>().Power == 7.0f);
    CHECK(errors.Count() == 2);
}
