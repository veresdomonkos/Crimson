#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/game/behaviour.hpp>
#include <crimson/game/game.hpp>
#include <crimson/game/scope.hpp>
#include <crimson/game/spawner.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/derived_components.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/reflection/class_builder.hpp>

#include "support/log_counter.hpp"
#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace
{
    struct Team
    {
        std::string Name;
    };

    void Describe(TypeBuilder<Team>& team) { team.Named("Team"); }

    class Robot : public Behaviour
    {
    public:
        int Power = 1;
        Team* Of = nullptr;
        std::string CreatedIn;
        std::function<void()> OnStop;

        void OnCreated() override { CreatedIn = Of->Name; }

        void OnDisconnected() override
        {
            if (const auto call = OnStop) // a copy, as it can replace itself
                call();
        }
    };

    void Describe(BehaviourBuilder<Robot>& robot) { robot.Named("robot", "Robot").Export("power", &Robot::Power).Inject(&Robot::Of); }

    // Of the robot's scene itself, with what is only for that robot
    struct Battery {};

    void Describe(TypeBuilder<Battery>& battery) { battery.Named("Battery"); }

    class Lamp : public Behaviour
    {
    public:
        Battery* From = nullptr;
    };

    void Describe(BehaviourBuilder<Lamp>& lamp) { lamp.Named("lamp", "Lamp").Inject(&Lamp::From); }

    class RobotScope : public Scope
    {
    public:
        void Configure(ScopeContents& contents) override { contents.Add<Battery>(); }
    };

    void Describe(ScopeBuilder<RobotScope>& scope) { scope.Named("robotScope", "Robot Scope"); }

    class Factory : public EntryPoint
    {
    public:
        Spawner* Spawns = nullptr;
    };

    void Describe(ClassBuilder<Factory>& factory) { factory.Named("Factory").Inject(&Factory::Spawns); }

    class TeamScope : public Scope
    {
    public:
        std::string Name;
        Factory* Made = nullptr;

        void Configure(ScopeContents& contents) override
        {
            contents.Add<Team>().Name = Name;
            Made = &contents.Add<Factory>();
        }
    };

    void Describe(ScopeBuilder<TeamScope>& scope) { scope.Named("teamScope", "Team Scope").Export("name", &TeamScope::Name); }

    // Has a robot that isn't in its own scene, and which only the running game knows
    class Mechanic : public EntryPoint
    {
    public:
        Robot* Repairs = nullptr;
    };

    void Describe(ClassBuilder<Mechanic>& mechanic) { mechanic.Named("Mechanic").Inject(&Mechanic::Repairs); }

    class WorkshopScope : public Scope
    {
    public:
        inline static ComponentID<Robot> Broken;
        Mechanic* Made = nullptr;

        void Configure(ScopeContents& contents) override
        {
            contents.Add(Broken);
            Made = &contents.Add<Mechanic>();
        }
    };

    void Describe(ScopeBuilder<WorkshopScope>& scope) { scope.Named("workshopScope", "Workshop Scope"); }

    struct RobotFolder : TempFolder
    {
        RobotFolder()
        {
            Write("robot.scene", crimson::tests::SceneOf(R"({ "id": "00000000-0000-4000-8000-00000000f00d", "robot": { "power": 5 }, "robotScope": {},
                "children": [ { "name": "Eye", "lamp": {} } ] })"));
            Write("workshop.scene", crimson::tests::SceneOf(R"({ "id": "00000000-0000-4000-8000-00000000cafe", "workshopScope": {} })"));
        }
    };

    struct Fixture
    {
        RobotFolder Folder;
        ProjectRuntime Project{ GetEngineResources(), [](TypeRegistry& types)
        {
            RegisterEngineTypes(types);
            types.Register<Robot>();
            types.Register<Lamp>();
            types.Register<RobotScope>();
            types.Register<TeamScope>();
            types.Register<WorkshopScope>();
        }, Folder.Path() };
        SceneID RobotScene = Project.Assets().Database().Find<SceneAsset>("robot.scene");
        Scene World;
        Entity Red = Base("Red", { 10.0f, 0.0f, 0.0f });
        Entity Blue = Base("Blue", { -10.0f, 0.0f, 0.0f });
        Game Running{ World };

        Entity Base(std::string name, const glm::vec3& position)
        {
            const Entity base = World.CreateEntity(name);
            base.Patch<TransformComponent>([&](TransformComponent& transform) { transform.Position = position; });
            base.Emplace<TeamScope>().Name = std::move(name);
            return base;
        }

        void Start()
        {
            Running.TopScope().Add(Project.Assets());
            Running.Start();
            Running.RunFrame(0.0);
        }
    };
}

TEST_CASE_METHOD(Fixture, "What is spawned is under the scope that spawns it, with its own scope, and runs from the end of the round on", "[runtime]")
{
    Start();
    const Entity robot = Red.Get<TeamScope>().Made->Spawns->Spawn(RobotScene, { 1.0f, 2.0f, 3.0f });
    REQUIRE(robot);

    CHECK(robot.Get<RelationshipComponent>().Parent == Red.GetRaw());
    CHECK(glm::vec3(robot.Get<WorldTransformComponent>().Matrix[3]) == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK(robot.Get<Robot>().Power == 5);
    CHECK(robot.Get<Robot>().CreatedIn == "Red");
    CHECK_FALSE(robot.Get<Robot>().IsConnected());

    const Entity eye = World.GetEntity(robot.Get<RelationshipComponent>().Children.at(0));
    CHECK(eye.Get<Lamp>().From);

    Running.RunFrame(0.0);
    CHECK(robot.Get<Robot>().IsConnected());
    CHECK(eye.Get<Lamp>().IsConnected());
}

TEST_CASE_METHOD(Fixture, "What is spawned under another entity gets everything from the scopes there", "[runtime]")
{
    Start();
    const Entity robot = Red.Get<TeamScope>().Made->Spawns->Spawn(RobotScene, {}, Blue);
    CHECK(robot.Get<Robot>().CreatedIn == "Blue");

    // Each has a battery of its own
    const Entity other = Blue.Get<TeamScope>().Made->Spawns->Spawn(RobotScene, {});
    const auto batteryOf = [&](Entity of) { return World.GetEntity(of.Get<RelationshipComponent>().Children.at(0)).Get<Lamp>().From; };
    CHECK(batteryOf(robot) != batteryOf(other));
}

TEST_CASE_METHOD(Fixture, "Spawning what isn't there, or under what is gone, is an error and spawns nothing", "[runtime]")
{
    Start();
    Spawner& spawner = *Red.Get<TeamScope>().Made->Spawns;

    {
        const LogCounter errors(LogLevel::Error, "What is to be spawned is no scene, or can't be loaded");
        CHECK_FALSE(spawner.Spawn({}, {}));
        CHECK(errors.Count() == 1);
    }

    const LogCounter errors(LogLevel::Error, "Nothing is spawned under an entity that is gone");
    Blue.Destroy();
    CHECK_FALSE(spawner.Spawn(RobotScene, {}, Blue));
    CHECK(errors.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "Nothing is spawned under what is being destroyed, nor under what was just made there", "[runtime]")
{
    Start();
    const Entity robot = Red.Get<TeamScope>().Made->Spawns->Spawn(RobotScene, {});
    Running.RunFrame(0.0);

    const LogCounter errors(LogLevel::Error, "Nothing is spawned under an entity that is gone or about to go");
    robot.Get<Robot>().OnStop = [&]
    {
        CHECK_FALSE(Running.Spawn(RobotScene, {}, robot));
        CHECK_FALSE(Running.Spawn(RobotScene, {}, World.CreateEntity("Made", robot)));
    };
    robot.Destroy();
    CHECK(errors.Count() == 2);
    Running.RunFrame(0.0);
}

TEST_CASE_METHOD(Fixture, "What is spawned while a scope is taken away gets nothing of it", "[runtime]")
{
    World.GetRoot().Emplace<TeamScope>().Name = "all";
    Start();
    const Entity first = Running.Spawn(RobotScene, {}, Red);
    Running.RunFrame(0.0);

    Entity second;
    first.Get<Robot>().OnStop = [&]
    {
        first.Get<Robot>().OnStop = {};
        second = Running.Spawn(RobotScene, {}, Red);
    };
    Red.Remove<TeamScope>();
    REQUIRE(second);
    CHECK(second.Get<Robot>().CreatedIn == "all");

    Running.RunFrame(0.0);
    CHECK(second.Get<Robot>().IsConnected());
    CHECK(first.Get<Robot>().IsConnected());
    CHECK(second.Get<Robot>().Of == first.Get<Robot>().Of);
}

TEST_CASE_METHOD(Fixture, "What is spawned by something that goes runs from the end of that round on", "[runtime]")
{
    Start();
    const Entity robot = Running.Spawn(RobotScene, {}, Red);
    Running.RunFrame(0.0);

    Entity heir;
    robot.Get<Robot>().OnStop = [&] { heir = Running.Spawn(RobotScene, {}, Blue); };
    robot.Destroy();
    REQUIRE(heir);
    CHECK(heir.Get<Robot>().CreatedIn == "Blue");
    CHECK_FALSE(heir.Get<Robot>().IsConnected());

    Running.RunFrame(0.0);
    CHECK(heir.Get<Robot>().IsConnected());
}

TEST_CASE_METHOD(Fixture, "A spawned scope can name a behaviour that was only just added, and knows when that goes", "[runtime]")
{
    Start();
    const Entity robot = World.CreateEntity("New", Blue);
    robot.Emplace<Robot>();
    WorkshopScope::Broken = ComponentID<Robot>(robot.Get<IdComponent>().Id);

    const Entity workshop = Running.Spawn(Project.Assets().Database().Find<SceneAsset>("workshop.scene"), {}, Red);
    const Mechanic& mechanic = *workshop.Get<WorkshopScope>().Made;
    CHECK(mechanic.Repairs == &robot.Get<Robot>());

    const LogCounter errors(LogLevel::Error, "Mechanic stops, as the Robot it was given is destroyed");
    robot.Destroy();
    CHECK(errors.Count() == 1);
    CHECK(mechanic.Repairs == nullptr);
    Running.RunFrame(0.0);
    CHECK_FALSE(mechanic.IsConnected());
}

TEST_CASE_METHOD(Fixture, "A behaviour that is being removed isn't given to what is spawned meanwhile", "[runtime]")
{
    Start();
    const Entity robot = Running.Spawn(RobotScene, {}, Red);
    Running.RunFrame(0.0);
    WorkshopScope::Broken = ComponentID<Robot>(robot.Get<IdComponent>().Id);

    Entity workshop;
    robot.Get<Robot>().OnStop = [&] { workshop = Running.Spawn(Project.Assets().Database().Find<SceneAsset>("workshop.scene"), {}, Blue); };
    const LogCounter refused(LogLevel::Error, "A scope can't add the Robot it names");
    const LogCounter missed(LogLevel::Error, "isn't started: it needs Robot");
    robot.Remove<Robot>();

    REQUIRE(workshop);
    CHECK(refused.Count() == 1);
    CHECK(missed.Count() == 1);
    CHECK(workshop.Get<WorkshopScope>().Made->Repairs == nullptr);
    Running.RunFrame(0.0);
}
