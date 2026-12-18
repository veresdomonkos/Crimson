#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/asset_manager/assets/scene.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson_editor/entity_commands.hpp>
#include <crimson_editor/project_session.hpp>
#include <crimson_editor/recent_projects.hpp>

#include "support/engine_resources.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::editor::ProjectSession;
using crimson::editor::RecentProjects;
using crimson::tests::TempFolder;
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
        ProjectSession Session{ Created, tests::GetEngineResources(), Recents, [] { return false; } };

        // The project opens the first scene there is, which is the crate
        Fixture()
        {
            Recents.Add(Created);

            Session.OpenScene(Session.GetAssets().Database().Find<Scene>("scenes/main.scene"));
            Settle();
        }

        Scene& World() { return Session.GetScene(); }
        Entity Root(size_t index) { return World().GetEntity(World().GetRoots()[index]); }
        Entity Child(Entity parent, size_t index) { return World().GetEntity(parent.GetComponent<RelationshipComponent>().Children.at(index)); }
        static size_t ChildCount(Entity parent) { return parent.GetComponent<RelationshipComponent>().Children.size(); }

        std::string NameAt(size_t index) { return Root(index).GetComponent<NameComponent>().Name; }

        // Ends the step, as the editor does on the frame after something was done
        void Settle() { Session.Update(0.0f); }

        // A parent with two children, one of them with a child, as a step of its own
        Entity AddFamily()
        {
            const Entity parent = World().CreateEntity("Parent");
            parent.AddComponent<LightComponent>(LightComponent{ .Intensity = 4.0f });
            const Entity first = World().CreateEntity("First", parent);
            World().CreateEntity("Second", parent);
            World().CreateEntity("Grandchild", first);

            Session.GetSceneEdits().RecordCreated(parent);
            Session.GetSceneEdits().RecordCreated(first);
            Session.GetSceneEdits().RecordCreated(Child(parent, 1));
            Session.GetSceneEdits().RecordCreated(Child(first, 0));
            Session.MarkEdited();
            Settle();
            return parent;
        }

        Entity AddInstance()
        {
            AssetManager& assets = Session.GetAssets();
            const SceneID crate = assets.Database().Find<Scene>("scenes/crate.scene");
            REQUIRE(crate);
            assets.Load(crate);

            const Entity instance = CreateSceneInstance(crate, World(), {}, assets.Types(), assets, Session.GetSceneAsset());
            REQUIRE(instance);

            Session.GetSceneEdits().RecordCreated(instance);
            Session.MarkEdited();
            Settle();
            return instance;
        }
    };
}

TEST_CASE_METHOD(Fixture, "Duplicating a parent copies what is under it, and undo and redo take it all", "[entity commands]")
{
    const Entity parent = AddFamily();
    const size_t entities = World().GetRegistry().view<NameComponent>().size();
    const size_t index = World().GetSiblingIndex(parent);

    Session.SelectEntity(parent);
    REQUIRE(entity_commands::CanCopy(Session));
    entity_commands::Duplicate(Session);
    Settle();

    CHECK(World().GetRegistry().view<NameComponent>().size() == entities + 4);

    const Entity copy = Root(index + 1);
    const EntityID copyId = copy.GetComponent<NameComponent>().Id;
    CHECK(copy.GetComponent<NameComponent>().Name == "Parent");
    CHECK(copyId != parent.GetComponent<NameComponent>().Id);
    CHECK(copy.GetComponent<LightComponent>().Intensity == 4.0f);
    CHECK(Session.GetSelected() == copy);
    REQUIRE(ChildCount(copy) == 2);
    CHECK(ChildCount(Child(copy, 0)) == 1);

    REQUIRE(Session.GetHistory().CanUndo());
    Session.Undo();
    CHECK(World().GetRegistry().view<NameComponent>().size() == entities);
    CHECK(World().GetRoots().size() == index + 1);

    Session.Redo();
    REQUIRE(World().GetRoots().size() == index + 2);

    const Entity redone = Root(index + 1);
    CHECK(redone.GetComponent<NameComponent>().Id == copyId);
    REQUIRE(ChildCount(redone) == 2);
    CHECK(Child(redone, 1).GetComponent<NameComponent>().Name == "Second");
    CHECK(ChildCount(Child(redone, 0)) == 1);
}

TEST_CASE_METHOD(Fixture, "Pasting goes after the selection, under it, or at the end, and keeps where things were", "[entity commands]")
{
    Root(0).GetComponent<TransformComponent>().Position = glm::vec3(4.0f, 5.0f, 6.0f);

    Session.SelectEntity(Root(0));
    const std::string text = entity_commands::Copy(Session);
    REQUIRE_FALSE(text.empty());

    const EntityID original = Root(0).GetComponent<NameComponent>().Id;

    SECTION("After the selection, under its parent")
    {
        Session.SelectEntity(Root(1));
        entity_commands::Paste(Session, text, Root(1), false);
        Settle();

        REQUIRE(World().GetRoots().size() == 4);
        CHECK(NameAt(2) == "Floor");
        CHECK(NameAt(3) == "Sun");
        CHECK(Root(2).GetComponent<NameComponent>().Id != original);
        CHECK(Root(2).GetComponent<TransformComponent>().Position == glm::vec3(4.0f, 5.0f, 6.0f));
        CHECK(Session.GetSelected() == Root(2));

        Session.Undo();
        CHECK(World().GetRoots().size() == 3);
        CHECK(NameAt(2) == "Sun");
    }

    SECTION("As the last child of the selection, where it stays in the world")
    {
        Root(1).GetComponent<TransformComponent>().Position = glm::vec3(10.0f, 0.0f, 0.0f);
        Root(1).GetComponent<TransformComponent>().Scale = glm::vec3(2.0f);
        World().CreateEntity("Existing", Root(1));

        entity_commands::Paste(Session, text, Root(1), true);
        Settle();

        REQUIRE(ChildCount(Root(1)) == 2);
        const Entity pasted = Child(Root(1), 1);
        CHECK(pasted.GetComponent<NameComponent>().Name == "Floor");
        CHECK(World().ComputeWorldMatrix(pasted)[3] == glm::vec4(4.0f, 5.0f, 6.0f, 1.0f));
        CHECK(World().GetRoots().size() == 3);
    }

    SECTION("With nothing selected, at the end of the top level")
    {
        Session.SelectEntity({});
        REQUIRE(entity_commands::CanPaste(Session));
        REQUIRE_FALSE(entity_commands::CanPasteAsChild(Session));

        entity_commands::Paste(Session, text, Entity{}, false);
        Settle();

        REQUIRE(World().GetRoots().size() == 4);
        CHECK(NameAt(3) == "Floor");
    }

    SECTION("Text that isn't entities changes nothing")
    {
        entity_commands::Paste(Session, "just some text", Root(1), false);
        Settle();

        CHECK(World().GetRoots().size() == 3);
        CHECK_FALSE(Session.GetHistory().CanUndo());
    }
}

TEST_CASE_METHOD(Fixture, "What is inside an instance can't be copied, pasted onto or duplicated", "[entity commands]")
{
    const Entity instance = AddInstance();
    REQUIRE(ChildCount(instance) == 1);
    const Entity inside = Child(instance, 0);
    REQUIRE(inside.HasComponent<InstancedComponent>());

    SECTION("The instance root is an entity of the scene")
    {
        Session.SelectEntity(instance);

        CHECK(entity_commands::CanCopy(Session));
        CHECK(entity_commands::CanPaste(Session));
        CHECK_FALSE(entity_commands::CanPasteAsChild(Session));

        // It is another instance, with what is in it
        entity_commands::Duplicate(Session);
        Settle();

        REQUIRE(World().GetRoots().size() == 5);
        const Entity copy = Session.GetSelected();
        CHECK(copy.HasComponent<SceneInstanceComponent>());
        REQUIRE(ChildCount(copy) == 1);
        CHECK(Child(copy, 0).HasComponent<InstancedComponent>());

        // And can't be pasted into
        const std::string text = entity_commands::Copy(Session);
        entity_commands::Paste(Session, text, copy, true);
        CHECK(ChildCount(copy) == 1);
    }

    SECTION("What is in it")
    {
        Session.SelectEntity(inside);

        CHECK_FALSE(entity_commands::CanCopy(Session));
        CHECK_FALSE(entity_commands::CanPaste(Session));
        CHECK_FALSE(entity_commands::CanPasteAsChild(Session));

        entity_commands::Duplicate(Session);
        CHECK(entity_commands::Copy(Session).empty());
        CHECK(World().GetRoots().size() == 4);

        Session.SelectEntity(Root(0));
        const std::string text = entity_commands::Copy(Session);
        entity_commands::Paste(Session, text, inside, false);
        entity_commands::Paste(Session, text, inside, true);
        CHECK(World().GetRoots().size() == 4);
        CHECK(ChildCount(instance) == 1);
    }
}

TEST_CASE_METHOD(Fixture, "A dropped entity goes before, after or into the target, as one step", "[entity commands]")
{
    const Entity floor = Root(0);
    const Entity pyramid = Root(1);
    const Entity sun = Root(2);

    SECTION("Before a row of another parent, which makes it that parent's child")
    {
        World().CreateEntity("Inner", pyramid);
        World().CreateEntity("Other", pyramid);
        Session.GetSceneEdits().RecordCreated(Child(pyramid, 0));
        Session.GetSceneEdits().RecordCreated(Child(pyramid, 1));
        Session.MarkEdited();
        Settle();

        const Entity other = Child(pyramid, 1);

        REQUIRE(entity_commands::Reorder(Session, sun, other, RowZone::Before, false));
        Settle();

        REQUIRE(ChildCount(pyramid) == 3);
        CHECK(Child(pyramid, 1) == sun);
        CHECK(Child(pyramid, 2) == other);
        CHECK(World().GetRoots().size() == 2);

        Session.Undo();
        CHECK(World().GetRoots().size() == 3);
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
        World().CreateEntity("Inner", pyramid);
        World().CreateEntity("Other", pyramid);

        REQUIRE(entity_commands::Reorder(Session, floor, pyramid, RowZone::After, true));
        Settle();

        REQUIRE(ChildCount(pyramid) == 3);
        CHECK(Child(pyramid, 0) == floor);
    }

    SECTION("After a row that is closed is a sibling")
    {
        World().CreateEntity("Inner", pyramid);

        REQUIRE(entity_commands::Reorder(Session, floor, pyramid, RowZone::After, false));
        Settle();

        CHECK(NameAt(0) == "Pyramid");
        CHECK(NameAt(1) == "Floor");
        CHECK(ChildCount(pyramid) == 1);
    }

    SECTION("Into makes it the last child, where it is in the world")
    {
        floor.GetComponent<TransformComponent>().Position = glm::vec3(2.0f, 0.0f, 0.0f);
        pyramid.GetComponent<TransformComponent>().Position = glm::vec3(0.0f, 3.0f, 0.0f);

        REQUIRE(entity_commands::Reorder(Session, floor, pyramid, RowZone::Into, true));
        Settle();

        CHECK(Child(pyramid, 0) == floor);
        CHECK(World().ComputeWorldMatrix(floor)[3] == glm::vec4(2.0f, 0.0f, 0.0f, 1.0f));
    }

    SECTION("Not onto itself or what is under it")
    {
        const Entity inner = World().CreateEntity("Inner", floor);

        CHECK_FALSE(entity_commands::Reorder(Session, floor, floor, RowZone::Into, false));
        CHECK_FALSE(entity_commands::Reorder(Session, floor, inner, RowZone::Into, false));
        CHECK_FALSE(entity_commands::Reorder(Session, floor, inner, RowZone::Before, false));
        CHECK(NameAt(0) == "Floor");
        CHECK(inner.GetComponent<RelationshipComponent>().Parent == floor.GetHandle());
    }

    SECTION("Not into an instance, nor from inside one, but beside an instance root")
    {
        const Entity instance = AddInstance();
        const Entity inside = Child(instance, 0);

        CHECK_FALSE(entity_commands::Reorder(Session, floor, instance, RowZone::Into, false));
        CHECK_FALSE(entity_commands::Reorder(Session, inside, floor, RowZone::Before, false));
        CHECK_FALSE(entity_commands::Reorder(Session, floor, inside, RowZone::After, false));

        REQUIRE(entity_commands::Reorder(Session, instance, floor, RowZone::Before, false));
        CHECK(Root(0) == instance);
    }
}
