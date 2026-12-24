#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/editor/entity_commands.hpp>
#include <crimson/editor/project_session.hpp>
#include <crimson/editor/recent_projects.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <nlohmann/json.hpp>

#include "support/fake_window.hpp"
#include "support/health_components.hpp"
#include "support/log_counter.hpp"
#include "support/scene_files.hpp"
#include "support/script_types.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using crimson::editor::ProjectSession;
using crimson::editor::RecentProjects;
using crimson::editor::SceneEditor;
using crimson::tests::HealthComponent;
using crimson::tests::HealthBarComponent;
using crimson::tests::LogCounter;
using crimson::tests::RegisterScriptComponent;
using crimson::tests::SceneOf;
using crimson::tests::SceneWith;
using crimson::tests::ScriptValue;
using crimson::tests::WrittenScene;
using crimson::tests::TempFolder;
using crimson::tests::UnderRoot;
namespace entity_commands = crimson::editor::entity_commands;
using RowZone = crimson::editor::ui::drag_drop::RowZone;

namespace
{
    constexpr std::string_view kMainScene = R"({ "version": 1, "entities": [
            { "id": "00000000-0000-4000-8000-0000000000a1", "name": "Floor" },
            { "id": "00000000-0000-4000-8000-0000000000a2", "name": "Pyramid" },
            { "id": "00000000-0000-4000-8000-0000000000a3", "name": "Sun" }
        ] })";

    constexpr std::string_view kCrate = R"({ "version": 1, "entities": [
            { "id": "00000000-0000-4000-8000-0000000000b1", "name": "Lid" }
        ] })";

    // Apart from the fixture, so the files are there before the asset manager looks
    struct ProjectFiles
    {
        TempFolder Temp;
        Project Created = Make();

        ProjectFiles()
        {
            Temp.Write("Game/assets/scenes/main.scene", kMainScene);
            Temp.Write("Game/assets/scenes/crate.scene", kCrate);
        }

        Project Make() const
        {
            const auto project = Project::Create(Temp.Path(), "Game");
            REQUIRE(project);
            return *project;
        }
    };

    struct Fixture : ProjectFiles
    {
        RecentProjects Recents{ Temp.Path() / "recent.json" };
        crimson::tests::FakeWindow Screen;
        ProjectSession Session{ Created, GetEngineResources(), Recents, Screen, [] { return false; } };

        // The project opens the first scene there is, which is the crate
        Fixture()
        {
            Recents.Add(Created);

            Session.OpenScene(Session.GetAssets().Database().Find<SceneAsset>("scenes/main.scene"));
            Settle();
        }

        const Scene& World() { return Session.GetScene(); }
        SceneEditor& Editor() { return Session.GetSceneEditor(); }
        ConstEntity Root(size_t index) { return World().GetEntity(UnderRoot(World())[index]); }
        ConstEntity Child(ConstEntity parent, size_t index) { return World().GetEntity(parent.Get<RelationshipComponent>().Children.at(index)); }
        static size_t ChildCount(ConstEntity parent) { return parent.Get<RelationshipComponent>().Children.size(); }

        std::string NameAt(size_t index) { return Root(index).Get<NameComponent>().Name; }

        // Ends the step, as the editor does on the frame after something was done
        void Settle() { Session.Update(0.0f); }

        // A parent with two children, one of them with a child, as a step of its own
        ConstEntity AddFamily()
        {
            const ConstEntity parent = Editor().Create("Parent", World().GetRoot());
            Editor().Put(parent, AnyValue::Of(LightComponent{ .Intensity = 4.0f }));
            const ConstEntity first = Editor().Create("First", parent);
            Editor().Create("Second", parent);
            Editor().Create("Grandchild", first);
            Settle();
            return parent;
        }

        ConstEntity AddInstance()
        {
            const ConstEntity instance = Editor().CreateInstance(Session.GetAssets().Database().Find<SceneAsset>("scenes/crate.scene"), World().GetRoot());
            REQUIRE(instance);
            Settle();
            return instance;
        }
    };
}

TEST_CASE_METHOD(Fixture, "Duplicating a parent copies what is under it, and undo and redo take it all", "[entity commands]")
{
    const ConstEntity parent = AddFamily();
    const size_t entities = World().View<IdComponent>().size();
    const size_t index = World().GetSiblingIndex(parent);

    REQUIRE(entity_commands::CanCopy(parent));
    entity_commands::Duplicate(Session, parent);
    Settle();

    CHECK(World().View<IdComponent>().size() == entities + 4);

    const ConstEntity copy = Root(index + 1);
    const EntityID copyId = copy.Get<IdComponent>().Id;
    CHECK(copy.Get<NameComponent>().Name == "Parent");
    CHECK(copyId != parent.Get<IdComponent>().Id);
    CHECK(copy.Get<LightComponent>().Intensity == 4.0f);
    CHECK(Session.GetSelected() == copy);
    REQUIRE(ChildCount(copy) == 2);
    CHECK(ChildCount(Child(copy, 0)) == 1);

    REQUIRE(Session.GetHistory().CanUndo());
    Session.Undo();
    CHECK(World().View<IdComponent>().size() == entities);
    CHECK(UnderRoot(World()).size() == index + 1);

    Session.Redo();
    REQUIRE(UnderRoot(World()).size() == index + 2);

    const ConstEntity redone = Root(index + 1);
    CHECK(redone.Get<IdComponent>().Id == copyId);
    REQUIRE(ChildCount(redone) == 2);
    CHECK(Child(redone, 1).Get<NameComponent>().Name == "Second");
    CHECK(ChildCount(Child(redone, 0)) == 1);
}

TEST_CASE_METHOD(Fixture, "Pasting goes after the selection, under it, or at the end, and keeps where things were", "[entity commands]")
{
    Editor().Edit<TransformComponent>(Root(0), [&](TransformComponent& c) { c.Position = glm::vec3(4.0f, 5.0f, 6.0f); });

    const std::string text = entity_commands::Copy(Session, Root(0));
    REQUIRE_FALSE(text.empty());

    const EntityID original = Root(0).Get<IdComponent>().Id;

    SECTION("After the selection, under its parent")
    {
        Session.SelectEntity(Root(1));
        entity_commands::Paste(Session, text, Root(1), false);
        Settle();

        REQUIRE(UnderRoot(World()).size() == 4);
        CHECK(NameAt(2) == "Floor");
        CHECK(NameAt(3) == "Sun");
        CHECK(Root(2).Get<IdComponent>().Id != original);
        CHECK(Root(2).Get<TransformComponent>().Position == glm::vec3(4.0f, 5.0f, 6.0f));
        CHECK(Session.GetSelected() == Root(2));

        Session.Undo();
        CHECK(UnderRoot(World()).size() == 3);
        CHECK(NameAt(2) == "Sun");
    }

    SECTION("As the last child of the selection, where it stays in the world")
    {
        Editor().Edit<TransformComponent>(Root(1), [&](TransformComponent& c) { c.Position = glm::vec3(10.0f, 0.0f, 0.0f); });
        Editor().Edit<TransformComponent>(Root(1), [&](TransformComponent& c) { c.Scale = glm::vec3(2.0f); });
        Editor().Create("Existing", Root(1));

        entity_commands::Paste(Session, text, Root(1), true);
        Settle();

        REQUIRE(ChildCount(Root(1)) == 2);
        const ConstEntity pasted = Child(Root(1), 1);
        CHECK(pasted.Get<NameComponent>().Name == "Floor");
        CHECK(pasted.Get<WorldTransformComponent>().Matrix[3] == glm::vec4(4.0f, 5.0f, 6.0f, 1.0f));
        CHECK(UnderRoot(World()).size() == 3);
    }

    SECTION("With nothing selected, at the end of the top level")
    {
        REQUIRE(entity_commands::CanPaste(Session, {}, false));
        REQUIRE_FALSE(entity_commands::CanPaste(Session, {}, true));

        entity_commands::Paste(Session, text, {}, false);
        Settle();

        REQUIRE(UnderRoot(World()).size() == 4);
        CHECK(NameAt(3) == "Floor");
    }

    SECTION("Text that isn't entities changes nothing")
    {
        Settle();
        const uint64_t position = Session.GetHistory().Position();

        entity_commands::Paste(Session, "just some text", Root(1), false);
        Settle();

        CHECK(UnderRoot(World()).size() == 3);
        CHECK(Session.GetHistory().Position() == position);
    }
}

TEST_CASE_METHOD(Fixture, "Pasting with nothing selected while playing goes under the open scene's top", "[entity commands]")
{
    const std::string text = entity_commands::Copy(Session, Root(0));
    Session.SetPlaying(true);
    Settle();
    REQUIRE(Session.GetPlayMode().IsPlaying());

    const size_t children = ChildCount(Session.GetTop());
    entity_commands::Paste(Session, text, {}, false);
    Settle();

    REQUIRE(ChildCount(Session.GetTop()) == children + 1);
    CHECK(Child(Session.GetTop(), children).Get<NameComponent>().Name == "Floor");
}

TEST_CASE_METHOD(Fixture, "What is inside an instance can't be copied, pasted onto or duplicated", "[entity commands]")
{
    const ConstEntity instance = AddInstance();
    REQUIRE(ChildCount(instance) == 1);
    const ConstEntity inside = Child(instance, 0);
    REQUIRE(inside.Has<InstancedComponent>());

    SECTION("The instance root is an entity of the scene")
    {
        CHECK(entity_commands::CanCopy(instance));
        CHECK(entity_commands::CanPaste(Session, instance, false));
        CHECK_FALSE(entity_commands::CanPaste(Session, instance, true));

        // It is another instance, with what is in it
        entity_commands::Duplicate(Session, instance);
        Settle();

        REQUIRE(UnderRoot(World()).size() == 5);
        const ConstEntity copy = Session.GetSelected();
        CHECK(copy.Has<SceneInstanceComponent>());
        REQUIRE(ChildCount(copy) == 1);
        CHECK(Child(copy, 0).Has<InstancedComponent>());

        // And can't be pasted into
        const std::string text = entity_commands::Copy(Session, copy);
        entity_commands::Paste(Session, text, copy, true);
        CHECK(ChildCount(copy) == 1);
    }

    SECTION("What is in it")
    {
        CHECK_FALSE(entity_commands::CanCopy(inside));
        CHECK_FALSE(entity_commands::CanPaste(Session, inside, false));
        CHECK_FALSE(entity_commands::CanPaste(Session, inside, true));

        entity_commands::Duplicate(Session, inside);
        CHECK(Editor().Duplicate(std::vector{ inside }).empty());
        CHECK(ChildCount(instance) == 1);
        CHECK(entity_commands::Copy(Session, inside).empty());
        CHECK(UnderRoot(World()).size() == 4);

        const std::string text = entity_commands::Copy(Session, Root(0));
        entity_commands::Paste(Session, text, inside, false);
        entity_commands::Paste(Session, text, inside, true);
        CHECK(UnderRoot(World()).size() == 4);
        CHECK(ChildCount(instance) == 1);
    }
}

TEST_CASE_METHOD(Fixture, "A dropped entity goes before, after or into the target, as one step", "[entity commands]")
{
    const ConstEntity floor = Root(0);
    const ConstEntity pyramid = Root(1);
    const ConstEntity sun = Root(2);

    SECTION("Before a row of another parent, which makes it that parent's child")
    {
        Editor().Create("Inner", pyramid);
        Editor().Create("Other", pyramid);
        Settle();

        const ConstEntity other = Child(pyramid, 1);

        REQUIRE(entity_commands::Reorder(Session, sun, other, RowZone::Before, false));
        Settle();

        REQUIRE(ChildCount(pyramid) == 3);
        CHECK(Child(pyramid, 1) == sun);
        CHECK(Child(pyramid, 2) == other);
        CHECK(UnderRoot(World()).size() == 2);

        Session.Undo();
        CHECK(UnderRoot(World()).size() == 3);
        CHECK(Root(2) == sun);
        CHECK(ChildCount(pyramid) == 2);
    }

    SECTION("After a row among the roots")
    {
        REQUIRE(entity_commands::Reorder(Session, floor, sun, RowZone::After, false));
        Settle();

        CHECK(NameAt(0) == "Pyramid");
        CHECK(NameAt(1) == "Sun");
        CHECK(NameAt(2) == "Floor");

        Session.Undo();
        CHECK(NameAt(0) == "Floor");
        CHECK(NameAt(2) == "Sun");
    }

    SECTION("After an open row with children is first among them")
    {
        Editor().Create("Inner", pyramid);
        Editor().Create("Other", pyramid);

        REQUIRE(entity_commands::Reorder(Session, floor, pyramid, RowZone::After, true));
        Settle();

        REQUIRE(ChildCount(pyramid) == 3);
        CHECK(Child(pyramid, 0) == floor);
    }

    SECTION("After a row that is closed is a sibling")
    {
        Editor().Create("Inner", pyramid);

        REQUIRE(entity_commands::Reorder(Session, floor, pyramid, RowZone::After, false));
        Settle();

        CHECK(NameAt(0) == "Pyramid");
        CHECK(NameAt(1) == "Floor");
        CHECK(ChildCount(pyramid) == 1);
    }

    SECTION("Into makes it the last child, where it is in the world")
    {
        Editor().Edit<TransformComponent>(floor, [&](TransformComponent& c) { c.Position = glm::vec3(2.0f, 0.0f, 0.0f); });
        Editor().Edit<TransformComponent>(pyramid, [&](TransformComponent& c) { c.Position = glm::vec3(0.0f, 3.0f, 0.0f); });

        REQUIRE(entity_commands::Reorder(Session, floor, pyramid, RowZone::Into, true));
        Settle();

        CHECK(Child(pyramid, 0) == floor);
        CHECK(floor.Get<WorldTransformComponent>().Matrix[3] == glm::vec4(2.0f, 0.0f, 0.0f, 1.0f));
    }

    SECTION("Not onto itself or what is under it")
    {
        const ConstEntity inner = Editor().Create("Inner", floor);

        CHECK_FALSE(entity_commands::Reorder(Session, floor, floor, RowZone::Into, false));
        CHECK_FALSE(entity_commands::Reorder(Session, floor, inner, RowZone::Into, false));
        CHECK_FALSE(entity_commands::Reorder(Session, floor, inner, RowZone::Before, false));
        CHECK(NameAt(0) == "Floor");
        CHECK(inner.Get<RelationshipComponent>().Parent == floor.GetRaw());
    }

    SECTION("Not into an instance, nor from inside one, but beside an instance root")
    {
        const ConstEntity instance = AddInstance();
        const ConstEntity inside = Child(instance, 0);

        CHECK_FALSE(entity_commands::Reorder(Session, floor, instance, RowZone::Into, false));
        CHECK_FALSE(entity_commands::Reorder(Session, inside, floor, RowZone::Before, false));
        CHECK_FALSE(entity_commands::Reorder(Session, floor, inside, RowZone::After, false));

        REQUIRE(entity_commands::Reorder(Session, instance, floor, RowZone::Before, false));
        CHECK(Root(0) == instance);
    }
}

TEST_CASE_METHOD(Fixture, "An entity that is put under a parent is last there, and keeps its place if it is there already", "[entity commands]")
{
    const ConstEntity floor = Root(0);
    const ConstEntity pyramid = Root(1);

    SECTION("From another parent")
    {
        Editor().Create("Inner", pyramid);
        entity_commands::Reorder(Session, floor, pyramid, RowZone::Into, true);
        Settle();

        REQUIRE(ChildCount(pyramid) == 2);
        CHECK(Child(pyramid, 1) == floor);

        entity_commands::Reorder(Session, floor, World().GetRoot(), RowZone::Into, true);
        Settle();
        CHECK(Root(2) == floor);
        CHECK(Session.GetHistory().UndoLabel() == "Reparent");
    }

    SECTION("Where it is already, at the top and under a parent")
    {
        entity_commands::Reorder(Session, floor, World().GetRoot(), RowZone::Into, true);
        CHECK(Root(0) == floor);

        const ConstEntity inner = Editor().Create("Inner", pyramid);
        Editor().Create("Other", pyramid);
        Settle();

        const uint64_t position = Session.GetHistory().Position();
        REQUIRE(entity_commands::Reorder(Session, inner, pyramid, RowZone::Into, false));
        Settle();

        CHECK(Child(pyramid, 0) == inner);
        CHECK(Session.GetHistory().Position() == position);
    }

    SECTION("What is inside an instance stays there")
    {
        const ConstEntity instance = AddInstance();
        entity_commands::Reorder(Session, Child(instance, 0), World().GetRoot(), RowZone::Into, true);
        CHECK(ChildCount(instance) == 1);
    }
}

TEST_CASE_METHOD(Fixture, "The scene's root can be copied and pasted into, but stays the one at the top", "[entity commands]")
{
    const ConstEntity root = World().GetRoot();
    const std::vector<entt::entity> before = UnderRoot(World());
    Session.SelectEntity(root);

    CHECK(entity_commands::CanCopy(root));
    CHECK(entity_commands::CanPaste(Session, root, false));
    CHECK(entity_commands::CanPaste(Session, root, true));
    CHECK_FALSE(entity_commands::CanMove(Session, root));

    SECTION("Nothing takes it away or moves it")
    {
        entity_commands::Duplicate(Session, root);
        CHECK(Editor().Duplicate(std::vector{ root }).empty());
        Editor().Destroy(root);
        CHECK_FALSE(Editor().Place(root, Root(0), 0));
        CHECK_FALSE(entity_commands::Reorder(Session, root, Root(0), RowZone::Into, true));

        // Nor goes anything beside it
        CHECK_FALSE(entity_commands::Reorder(Session, Root(0), root, RowZone::Before, true));
        CHECK_FALSE(entity_commands::Reorder(Session, Root(0), root, RowZone::After, true));
        CHECK_FALSE(Editor().Place(Root(0), {}, 0));

        Settle();
        CHECK(World().GetRoot() == root);
        CHECK(UnderRoot(World()) == before);
        CHECK_FALSE(Session.GetHistory().CanUndo());
    }

    SECTION("A paste goes last under it, also of the root itself")
    {
        const std::string text = entity_commands::Copy(Session, root);
        entity_commands::Paste(Session, text, root, false);
        Settle();

        REQUIRE(UnderRoot(World()).size() == before.size() + 1);
        CHECK(Session.GetSelected() == Root(before.size()));
        CHECK(ChildCount(Root(before.size())) == before.size());

        Session.Undo();
        CHECK(UnderRoot(World()) == before);
    }

    SECTION("Dropped into it goes last")
    {
        const ConstEntity parent = AddFamily();
        const ConstEntity child = Child(parent, 0);
        CHECK(entity_commands::Reorder(Session, child, root, RowZone::Into, true));
        CHECK(UnderRoot(World()).back() == child.GetRaw());
    }
}

TEST_CASE_METHOD(Fixture, "Under a root that was moved, what is dropped goes where the mouse is, and undo puts back what was deleted", "[entity commands]")
{
    Editor().Edit<TransformComponent>(World().GetRoot(), [](TransformComponent& c)
    {
        c.Position = glm::vec3(10.0f, 0.0f, 0.0f);
        c.Rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        c.Scale = glm::vec3(2.0f);
    });

    const ConstEntity made = Editor().Create("Made", World().GetRoot());
    Editor().Edit<TransformComponent>(made, [](TransformComponent& c) { c.Scale = glm::vec3(3.0f); });
    entity_commands::PutAt(Session, made, glm::vec3(1.0f, 2.0f, 3.0f));
    Settle();

    const glm::vec3 position(made.Get<WorldTransformComponent>().Matrix[3]);
    CHECK(glm::distance(position, glm::vec3(1.0f, 2.0f, 3.0f)) < 0.0001f);

    // Only the position is asked for, so the rest is what it was made with
    CHECK(made.Get<TransformComponent>().Scale == glm::vec3(3.0f));
    CHECK(made.Get<TransformComponent>().Rotation == TransformComponent{}.Rotation);

    const EntityID id = made.Get<IdComponent>().Id;
    const TransformComponent transform = made.Get<TransformComponent>();
    const size_t index = World().GetSiblingIndex(made);

    REQUIRE(entity_commands::CanMove(Session, made));
    Editor().Destroy(made);
    Settle();
    Session.Undo();

    const ConstEntity restored = World().FindEntity(id);
    REQUIRE(restored);
    CHECK(restored.Get<TransformComponent>() == transform);
    CHECK(restored.Get<RelationshipComponent>().Parent == World().GetRoot().GetRaw());
    CHECK(World().GetSiblingIndex(restored) == index);
}

TEST_CASE_METHOD(Fixture, "Nothing can be put in a scene whose root is an instance", "[entity commands]")
{
    const std::string text = entity_commands::Copy(Session, Root(0));

    Temp.Write("Game/assets/scenes/boss.scene", SceneOf(R"({ "id": "00000000-0000-4000-8000-0000000000e1", "instance": "scenes/crate.scene" })"));
    Session.GetAssetEditor().Refresh();
    Session.OpenScene(Session.GetAssets().Database().Find<SceneAsset>("scenes/boss.scene"));
    Settle();

    const ConstEntity root = World().GetRoot();
    REQUIRE(root.Has<SceneInstanceComponent>());
    REQUIRE(ChildCount(root) == 1);

    CHECK_FALSE(entity_commands::CanPaste(Session, {}, false));
    CHECK_FALSE(entity_commands::CanPaste(Session, root, false));
    CHECK_FALSE(entity_commands::CanPaste(Session, root, true));
    Session.SelectEntity(root);

    entity_commands::Paste(Session, text, {}, false);
    CHECK_FALSE(Editor().Create("Made", root));
    CHECK_FALSE(Editor().CreateInstance(Session.GetAssets().Database().Find<SceneAsset>("scenes/main.scene"), root));
    CHECK_FALSE(Editor().Create("Made", Child(root, 0)));

    // What was selected stays so, as nothing took its place
    CHECK(Session.GetSelected() == root);
    CHECK(ChildCount(root) == 1);

    // Its place and name are its own
    CHECK(Editor().Edit<TransformComponent>(root, [](TransformComponent& c) { c.Position.x = 3.0f; }));
    Settle();
    CHECK(Session.GetHistory().CanUndo());
}

namespace
{
    // A door with a knob and a lamp, which is a placed scene, under it, and a bar next to it that names the knob. The knob
    // names the lamp's bulb, and the door names an entity that isn't there.
    struct DoorFixture : Fixture
    {
        static constexpr std::string_view kBulb = "0d5bd5b6-7c0e-4b55-9a3a-2a7b0f1c9e11";
        static constexpr std::string_view kLampRoot = "6a2f0c3e-94b1-4f7d-8c55-1e0d3b9a7f42";

        const TypeInfo* Follower = nullptr;
        ConstEntity Door;
        ConstEntity Knob;
        ConstEntity Lamp;
        ConstEntity Sun;
        ConstEntity Bar;
        EntityID Nothing = EntityID::Generate();

        DoorFixture()
        {
            Session.GetTypes().Register<HealthComponent>();
            Session.GetTypes().Register<HealthBarComponent>();
            Follower = RegisterScriptComponent(Session.GetTypes(), "follower", "Follower", { { "target", "Target", EntityID{} } });
            Temp.Write("Game/assets/scenes/lamp.scene", SceneOf(R"({ "id": ")" + std::string(kLampRoot) + R"(", "children": [ { "id": ")" + std::string(kBulb) + R"(", "name": "Bulb" } ] })"));
            Session.GetAssetEditor().Refresh();

            Door = Editor().Create("Door", World().GetRoot());
            Editor().Put(Door, AnyValue::Of(LightComponent{ .Intensity = 4.0f }));
            Editor().Edit<TransformComponent>(Door, [](TransformComponent& transform) { transform.Position = glm::vec3(3.0f, 0.0f, 0.0f); });
            Knob = Editor().Create("Knob", Door);
            Lamp = Editor().CreateInstance(Session.GetAssets().Database().Find<SceneAsset>("scenes/lamp.scene"), Door);
            REQUIRE(Lamp);
            Sun = Editor().Create("Sun", World().GetRoot());
            Bar = Editor().Create("Bar", World().GetRoot());

            Follow(Knob, IdOf(Bulb()));
            Follow(Door, Nothing);
            Follow(Bar, IdOf(Knob));
            Settle();
        }

        static EntityID IdOf(ConstEntity entity) { return entity.Get<IdComponent>().Id; }

        ConstEntity Bulb() { return Child(Lamp, 0); }

        void Follow(ConstEntity entity, EntityID target)
        {
            AnyValue follower = AnyValue::New(*Follower);
            follower.Patch([&](MutAnyPtr value)
            {
                Follower->Fields[0].In(value).As<EntityID>() = target;
            });
            Editor().Put(entity, std::move(follower));
        }

        // What the entity of the open scene with the id names
        EntityID Target(EntityID id) { return ScriptValue<EntityID>(World().FindEntity(id), *Follower, "target"); }

        SceneID Make(ConstEntity entity, std::string_view folder = "scenes")
        {
            const SceneID made = entity_commands::MakeScene(Session, entity, folder);
            Settle();
            return made;
        }

        void Unpack(ConstEntity entity)
        {
            Editor().Unpack(entity);
            Settle();
        }

        std::string Written() { return WrittenScene(Session.GetAssets(), World()); }

        std::string FileText(std::string_view name) const
        {
            std::ifstream stream(Temp.Path() / "Game/assets/scenes" / name, std::ios::binary);
            return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
        }

        nlohmann::json FileRoot(std::string_view name)
        {
            return nlohmann::json::parse(FileText(name)).at("root");
        }
    };
}

TEST_CASE_METHOD(DoorFixture, "An entity made into a scene is an instance in the same place, and unpacking gives back the same entities", "[entity commands]")
{
    const EntityID door = IdOf(Door);
    const EntityID knob = IdOf(Knob);
    const EntityID lamp = IdOf(Lamp);
    const EntityID bulb = IdOf(Bulb());
    const std::string before = Written();

    const SceneID made = Make(Door);
    REQUIRE(made);
    CHECK(Session.GetAssets().Database().GetInfo(made)->Path == "scenes/Door.scene");

    REQUIRE(Door.Get<SceneInstanceComponent>().Scene == made);
    CHECK(Door.Get<NameComponent>().Name == "Door");
    CHECK(Door.Get<TransformComponent>().Position == glm::vec3(3.0f, 0.0f, 0.0f));
    CHECK(Door.Get<LightComponent>().Intensity == 4.0f);
    CHECK(World().FindEntity(knob).Has<InstancedComponent>());
    CHECK(World().FindEntity(lamp).Has<InstancedComponent>());
    CHECK(World().FindEntity(bulb));
    CHECK(Target(knob) == bulb);
    CHECK(Target(door) == Nothing);
    CHECK(Target(IdOf(Bar)) == knob);

    const nlohmann::json file = FileRoot("Door.scene");
    CHECK(file.at("id") == door.ToString());
    CHECK_FALSE(file.contains("name"));
    CHECK(file.at("position") == nlohmann::json::array({ 0.0f, 0.0f, 0.0f }));
    CHECK(file.at("children").at(0).at("id") == knob.ToString());
    CHECK(file.at("children").at(0).at("follower").at("target") == bulb.ToString());
    CHECK(file.at("follower").at("target") == Nothing.ToString());

    CHECK(entity_commands::CanUnpack(Session, Door));
    Unpack(Door);
    CHECK_FALSE(Door.Has<SceneInstanceComponent>());
    CHECK(Written() == before);
}

TEST_CASE_METHOD(DoorFixture, "A reference to something outside is empty in the new scene, is named in a warning, and comes back with undo", "[entity commands]")
{
    const EntityID knob = IdOf(Knob);
    Editor().Put(Knob, AnyValue::Of(HealthComponent{ .ShownBy = ComponentID<HealthBarComponent>(IdOf(Sun)) }));
    Settle();
    const std::string before = Written();

    const LogCounter warnings(LogLevel::Warn, "Shown By of Knob's Health named Sun, which isn't in Door.scene, so it is empty there");
    const LogCounter all(LogLevel::Warn, "so it is empty there");
    REQUIRE(Make(Door));

    CHECK(warnings.Count() == 1);
    CHECK(all.Count() == 1);
    CHECK_FALSE(FileRoot("Door.scene").at("children").at(0).at("health").contains("shownBy"));
    CHECK_FALSE(World().FindEntity(knob).Get<HealthComponent>().ShownBy);

    Session.Undo();
    CHECK(Written() == before);
    CHECK(std::filesystem::exists(Temp.Path() / "Game/assets/scenes/Door.scene"));
}

TEST_CASE_METHOD(DoorFixture, "Undo and redo of making a scene and unpacking put back what was there, with the file as it was, changed and deleted", "[entity commands]")
{
    const EntityID knob = IdOf(Knob);
    Editor().Put(Knob, AnyValue::Of(HealthComponent{ .ShownBy = ComponentID<HealthBarComponent>(IdOf(Sun)) }));
    Settle();
    const std::string before = Written();

    const SceneID made = Make(Door);
    REQUIRE(made);
    const std::string instance = Written();

    Unpack(Door);
    const std::string unpacked = Written();

    SECTION("As it was")
    {
        for (int round = 0; round < 2; ++round)
        {
            Session.Undo();
            CHECK(Written() == instance);
            CHECK(World().FindEntity(knob).Has<InstancedComponent>());
            Session.Undo();
            CHECK(Written() == before);
            Session.Redo();
            CHECK(Written() == instance);
            Session.Redo();
            CHECK(Written() == unpacked);
        }
    }

    SECTION("Changed")
    {
        nlohmann::json file = nlohmann::json::parse(FileText("Door.scene"));
        file["root"]["children"][0]["name"] = "Handle";
        Temp.Write("Game/assets/scenes/Door.scene", file.dump());
        REQUIRE(Session.GetAssetEditor().Reimport(made));

        // What was unpacked is the open scene's, which changes to the file don't reach
        CHECK(Written() == unpacked);

        // An instance of the file as it is now
        Session.Undo();
        CHECK(World().FindEntity(knob).Get<NameComponent>().Name == "Handle");

        // The exact entities
        Session.Undo();
        CHECK(Written() == before);

        Session.Redo();
        CHECK(World().FindEntity(knob).Get<NameComponent>().Name == "Handle");
        Session.Redo();
        CHECK(Written() == unpacked);
    }

    SECTION("Deleted while it is an instance")
    {
        Session.Undo();
        REQUIRE(Session.GetAssetEditor().Delete(made));
        CHECK_FALSE(World().FindEntity(knob));
        CHECK_FALSE(entity_commands::CanUnpack(Session, Door));

        Session.Undo();
        CHECK(Written() == before);
    }

    SECTION("It contains the open scene")
    {
        const std::string level = Session.GetAssets().Database().GetInfo(Session.GetSceneAsset())->Path;
        nlohmann::json file = nlohmann::json::parse(FileText("Door.scene"));
        file["root"]["children"].push_back({ { "id", EntityID::Generate().ToString() }, { "instance", level } });
        Temp.Write("Game/assets/scenes/Door.scene", file.dump());
        REQUIRE(Session.GetAssetEditor().Reimport(made));

        const LogCounter errors(LogLevel::Error, "would contain itself");
        Session.Undo();
        CHECK(errors.Count() == 1);
        CHECK(Written() == unpacked);
    }
}

TEST_CASE_METHOD(DoorFixture, "A refused undo or redo is tried again, and the scene doesn't count as saved meanwhile", "[entity commands]")
{
    const SceneID level = Session.GetSceneAsset();
    const SceneID made = Make(Door);
    REQUIRE(made);
    REQUIRE(Session.SaveAll());
    const std::string saved = Written();

    Editor().Edit<TransformComponent>(Sun, [](TransformComponent& transform) { transform.Position.x = 5.0f; });
    Settle();
    const std::string moved = Written();

    std::string file;
    std::string meta;

    // The file and its meta, so it comes back with the same id
    const auto deleteScene = [&]
    {
        file = FileText("Door.scene");
        meta = FileText("Door.scene.meta");
        REQUIRE_FALSE(meta.empty());
        REQUIRE(Session.GetAssetEditor().Delete(made));
    };

    const auto bringBack = [&]
    {
        Temp.Write("Game/assets/scenes/Door.scene", file);
        Temp.Write("Game/assets/scenes/Door.scene.meta", meta);
        Session.GetAssetEditor().Refresh();
        Settle();
        REQUIRE(Session.GetAssets().Database().GetInfo(made));
    };

    const LogCounter errors(LogLevel::Error, "is gone or can't be read");

    SECTION("Undo")
    {
        Unpack(Door);
        const std::string unpacked = Written();
        deleteScene();

        for (size_t attempt = 1; attempt <= 2; ++attempt)
        {
            const uint64_t position = Session.GetHistory().Position();
            Session.Undo();
            CHECK(errors.Count() == attempt);
            CHECK(Session.GetHistory().Position() == position);
            CHECK(Written() == unpacked);
            CHECK(Session.IsUnsaved(level));
        }

        bringBack();
        Session.Undo();
        CHECK(Written() == moved);
        Session.Undo();
        CHECK(Written() == saved);
        CHECK_FALSE(Session.IsUnsaved(level));
    }

    SECTION("Saved while it is refused")
    {
        Unpack(Door);
        deleteScene();
        Session.Undo();
        REQUIRE(Session.SaveAll());
        bringBack();

        Session.Undo();
        CHECK(Written() == moved);
        CHECK(Session.IsUnsaved(level));
        Session.Undo();
        CHECK(Written() == saved);
        CHECK(Session.IsUnsaved(level));
    }

    SECTION("Redo")
    {
        REQUIRE(Session.SaveAll());
        deleteScene();

        // The scene is made before what is saved, so both are undone and redone
        Session.Undo();
        Session.Undo();
        const std::string plain = Written();

        for (size_t attempt = 1; attempt <= 2; ++attempt)
        {
            Session.Redo();
            CHECK(errors.Count() == attempt);
            CHECK(Written() == plain);
            CHECK(Session.IsUnsaved(level));
        }

        bringBack();
        Session.Redo();
        CHECK(Written() == saved);
        Session.Redo();
        CHECK(Written() == moved);
        CHECK_FALSE(Session.IsUnsaved(level));
    }
}

TEST_CASE_METHOD(DoorFixture, "An instance, what is in one, the root and a name no file can have are refused", "[entity commands]")
{
    const ConstEntity slashed = Editor().Create("Door/Left", World().GetRoot());
    Settle();
    const size_t scenes = Session.GetAssets().Database().List(TypeOf<SceneAsset>()).size();
    const std::string before = Written();
    const uint64_t position = Session.GetHistory().Position();

    const LogCounter errors(LogLevel::Error, "");
    CHECK_FALSE(Make(Lamp));
    CHECK_FALSE(Make(Bulb()));
    CHECK_FALSE(Make(World().GetRoot()));
    CHECK_FALSE(Make(slashed));

    CHECK(errors.Count() == 4);
    CHECK(Session.GetAssets().Database().List(TypeOf<SceneAsset>()).size() == scenes);
    CHECK(Written() == before);
    CHECK(Session.GetHistory().Position() == position);
}

TEST_CASE_METHOD(Fixture, "The root of a scene whose root is an instance is refused as the root", "[entity commands]")
{
    Temp.Write("Game/assets/scenes/boss.scene", SceneOf(R"({ "id": "00000000-0000-4000-8000-0000000000e1", "instance": "scenes/crate.scene" })"));
    Session.GetAssetEditor().Refresh();
    Session.OpenScene(Session.GetAssets().Database().Find<SceneAsset>("scenes/boss.scene"));
    Settle();
    REQUIRE(World().GetRoot().Has<SceneInstanceComponent>());

    const LogCounter errors(LogLevel::Error, "The root of the open scene");
    CHECK_FALSE(entity_commands::MakeScene(Session, World().GetRoot(), "scenes"));
    CHECK(errors.Count() == 1);
}

TEST_CASE_METHOD(DoorFixture, "A scene whose file can't be written leaves the open scene as it was", "[entity commands]")
{
    const std::string before = Written();
    const uint64_t position = Session.GetHistory().Position();

    const LogCounter errors(LogLevel::Error, "");
    CHECK_FALSE(Make(Door, "scenes/main.scene"));

    CHECK(errors.Count() > 0);
    CHECK(Written() == before);
    CHECK(Session.GetHistory().Position() == position);
}

TEST_CASE_METHOD(DoorFixture, "A scene whose name is taken gets a number", "[entity commands]")
{
    Temp.Write("Game/assets/scenes/Door.scene", SceneWith(""));
    Session.GetAssetEditor().Refresh();
    const std::string other = FileText("Door.scene");

    const SceneID made = Make(Door);

    REQUIRE(made);
    CHECK(Session.GetAssets().Database().GetInfo(made)->Path == "scenes/Door_2.scene");
    CHECK(FileText("Door.scene") == other);
}

TEST_CASE_METHOD(DoorFixture, "A level that names an entity in a placed scene still does once a scene is made of its parent there, and unpacked", "[entity commands]")
{
    const std::string knob = "7f3a9c21-5b0d-4e8a-b6c4-d92f1a07e583";
    Temp.Write("Game/assets/scenes/room.scene", SceneWith(R"({ "name": "Door", "children": [ { "id": ")" + knob + R"(", "name": "Knob" } ] })"));
    Session.GetAssetEditor().Refresh();
    const SceneID level = Session.GetSceneAsset();
    const SceneID room = Session.GetAssets().Database().Find<SceneAsset>("scenes/room.scene");

    const ConstEntity placed = Editor().CreateInstance(room, World().GetRoot());
    const EntityID here = IdOf(Child(Child(placed, 0), 0));
    Follow(Bar, here);
    Settle();
    const EntityID bar = IdOf(Bar);

    const auto open = [&](SceneID scene)
    {
        REQUIRE(Session.SaveAll());
        Session.OpenScene(scene);
        Settle();
        REQUIRE(Session.GetSceneAsset() == scene);
    };

    const auto checkLevel = [&]
    {
        open(level);
        CHECK(Target(bar) == here);
        REQUIRE(World().FindEntity(here));
        CHECK(World().FindEntity(here).Get<NameComponent>().Name == "Knob");
    };

    open(room);
    REQUIRE(Make(Root(0)));
    checkLevel();

    open(room);
    Unpack(Root(0));
    CHECK_FALSE(Root(0).Has<SceneInstanceComponent>());
    checkLevel();
}
