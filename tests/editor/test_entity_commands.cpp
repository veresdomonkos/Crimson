#include <catch2/catch_test_macros.hpp>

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

#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using crimson::editor::ProjectSession;
using crimson::editor::RecentProjects;
using crimson::editor::SceneEditor;
using crimson::tests::SceneOf;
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
        ProjectSession Session{ Created, GetEngineResources(), Recents, [] { return false; } };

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

    Session.SelectEntity(parent);
    REQUIRE(entity_commands::CanCopy(Session));
    entity_commands::Duplicate(Session);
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

    Session.SelectEntity(Root(0));
    const std::string text = entity_commands::Copy(Session);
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
        Session.SelectEntity({});
        REQUIRE(entity_commands::CanPaste(Session));
        REQUIRE_FALSE(entity_commands::CanPasteAsChild(Session));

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

TEST_CASE_METHOD(Fixture, "What is inside an instance can't be copied, pasted onto or duplicated", "[entity commands]")
{
    const ConstEntity instance = AddInstance();
    REQUIRE(ChildCount(instance) == 1);
    const ConstEntity inside = Child(instance, 0);
    REQUIRE(inside.Has<InstancedComponent>());

    SECTION("The instance root is an entity of the scene")
    {
        Session.SelectEntity(instance);

        CHECK(entity_commands::CanCopy(Session));
        CHECK(entity_commands::CanPaste(Session));
        CHECK_FALSE(entity_commands::CanPasteAsChild(Session));

        // It is another instance, with what is in it
        entity_commands::Duplicate(Session);
        Settle();

        REQUIRE(UnderRoot(World()).size() == 5);
        const ConstEntity copy = Session.GetSelected();
        CHECK(copy.Has<SceneInstanceComponent>());
        REQUIRE(ChildCount(copy) == 1);
        CHECK(Child(copy, 0).Has<InstancedComponent>());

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
        CHECK(UnderRoot(World()).size() == 4);

        Session.SelectEntity(Root(0));
        const std::string text = entity_commands::Copy(Session);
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
        entity_commands::Reparent(Session, floor, pyramid);
        Settle();

        REQUIRE(ChildCount(pyramid) == 2);
        CHECK(Child(pyramid, 1) == floor);

        entity_commands::Reparent(Session, floor, World().GetRoot());
        Settle();
        CHECK(Root(2) == floor);
        CHECK(Session.GetHistory().UndoLabel() == "Reparent");
    }

    SECTION("Where it is already, at the top and under a parent")
    {
        entity_commands::Reparent(Session, floor, World().GetRoot());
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
        entity_commands::Reparent(Session, Child(instance, 0), World().GetRoot());
        CHECK(ChildCount(instance) == 1);
    }
}

TEST_CASE_METHOD(Fixture, "The scene's root can be copied and pasted into, but stays the one at the top", "[entity commands]")
{
    const ConstEntity root = World().GetRoot();
    const std::vector<entt::entity> before = UnderRoot(World());
    Session.SelectEntity(root);

    CHECK(entity_commands::CanCopy(Session));
    CHECK(entity_commands::CanPaste(Session));
    CHECK(entity_commands::CanPasteAsChild(Session));
    CHECK_FALSE(entity_commands::CanDuplicate(Session));
    CHECK_FALSE(entity_commands::CanDelete(Session));
    CHECK_FALSE(entity_commands::CanMove(World(), root));

    SECTION("Nothing takes it away or moves it")
    {
        entity_commands::Duplicate(Session);
        CHECK(Editor().Duplicate(std::vector{ root }).empty());
        Editor().Destroy(root);
        entity_commands::Reparent(Session, root, Root(0));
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
        const std::string text = entity_commands::Copy(Session);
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

    Session.SelectEntity(made);
    REQUIRE(entity_commands::CanDelete(Session));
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
    Session.SelectEntity(Root(0));
    const std::string text = entity_commands::Copy(Session);

    Temp.Write("Game/assets/scenes/boss.scene", SceneOf(R"({ "id": "00000000-0000-4000-8000-0000000000e1", "instance": "scenes/crate.scene" })"));
    Session.GetAssetEditor().Refresh();
    Session.OpenScene(Session.GetAssets().Database().Find<SceneAsset>("scenes/boss.scene"));
    Settle();

    const ConstEntity root = World().GetRoot();
    REQUIRE(root.Has<SceneInstanceComponent>());
    REQUIRE(ChildCount(root) == 1);

    CHECK_FALSE(entity_commands::CanPaste(Session));
    Session.SelectEntity(root);
    CHECK_FALSE(entity_commands::CanPaste(Session));
    CHECK_FALSE(entity_commands::CanPasteAsChild(Session));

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
