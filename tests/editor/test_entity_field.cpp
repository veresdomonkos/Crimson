#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/editor/panels/entity_drag.hpp>
#include <crimson/editor/panels/entity_field.hpp>
#include <crimson/editor/panels/entity_look.hpp>
#include <crimson/editor/project_session.hpp>
#include <crimson/editor/recent_projects.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using crimson::editor::EntityFieldOptions;
using crimson::editor::EntityFieldText;
using crimson::editor::EntityLocation;
using crimson::editor::EntityName;
using crimson::editor::PickerEntry;
using crimson::editor::PickerKey;
using crimson::editor::ProjectSession;
using crimson::editor::RecentProjects;
using crimson::tests::TempFolder;
using crimson::tests::UnderRoot;

namespace entity_drag = crimson::editor::entity_drag;
namespace entity_picker = crimson::editor::entity_picker;
namespace picker_entries = crimson::editor::picker_entries;

namespace
{
    // Two instances of a scene with a camera under a head, and an entity without one
    struct Players
    {
        TempFolder Temp;
        Project Created = MakeProject(Temp);
        RecentProjects Recents{ Temp.Path() / "recent.json" };
        ProjectSession Session{ Created, GetEngineResources(), Recents, [] { return false; } };
        const Scene& World = Session.GetScene();

        Players()
        {
            Recents.Add(Created);

            Session.OpenScene(Session.GetAssets().Database().Find<SceneAsset>("level.scene"));
            Session.Update(0.0f);
            REQUIRE(UnderRoot(World).size() == 3);
        }

        static Project MakeProject(const TempFolder& temp)
        {
            const auto project = Project::Create(temp.Path(), "Game");
            REQUIRE(project);

            temp.Write("Game/assets/player.scene", R"({ "version": 1, "entities": [ { "name": "Head", "children": [ { "name": "Eyes", "camera": {} } ] } ] })");
            temp.Write("Game/assets/level.scene", R"({ "version": 1, "entities": [
                { "name": "Player 1", "instance": "player.scene" },
                { "name": "Rock" },
                { "name": "Player 2", "instance": "player.scene" } ] })");
            return *project;
        }

        [[nodiscard]] std::vector<PickerEntry> List(const TypeInfo* component, std::string_view search = "") const
        {
            return picker_entries::Matching(entity_picker::Entries(Session, component, "None"), search);
        }

        [[nodiscard]] ConstEntity Root(size_t index) const { return World.GetEntity(UnderRoot(World)[index]); }

        [[nodiscard]] ConstEntity Child(ConstEntity parent) const { return World.GetEntity(parent.Get<RelationshipComponent>().Children.at(0)); }
    };

    std::vector<std::string> Labels(const std::vector<PickerEntry>& entries)
    {
        std::vector<std::string> labels;
        for (const PickerEntry& entry : entries)
            labels.push_back(entry.Name + (entry.Context.empty() ? "" : " " + entry.Context));
        return labels;
    }

    EntityID IdOf(ConstEntity entity) { return entity.Get<IdComponent>().Id; }
}

TEST_CASE_METHOD(Players, "Entities are listed in the order of the Hierarchy, each with where it is", "[entity field]")
{
    const std::vector<PickerEntry> entries = List(nullptr);

    CHECK(Labels(entries) == std::vector<std::string>{
        "None", "level",
        "Player 1", "Head in Player 1", "Eyes in Player 1 / Head",
        "Rock",
        "Player 2", "Head in Player 2", "Eyes in Player 2 / Head" });

    CHECK(entries[0].Key == PickerKey(EntityID{}));
    CHECK(entries[1].Key == PickerKey(IdOf(World.GetRoot())));
    CHECK(entries[5].Key == PickerKey(IdOf(Root(1))));
}

TEST_CASE_METHOD(Players, "A field for a component lists only what has it, and tells two instances apart", "[entity field]")
{
    const std::vector<PickerEntry> cameras = List(&TypeOf<CameraComponent>());

    CHECK(Labels(cameras) == std::vector<std::string>{ "None", "Eyes in Player 1 / Head", "Eyes in Player 2 / Head" });

    CHECK(cameras[1].Key == PickerKey(IdOf(Child(Child(Root(0))))));
    CHECK(cameras[2].Key == PickerKey(IdOf(Child(Child(Root(2))))));
    CHECK(cameras[1].Key != cameras[2].Key);
}

TEST_CASE_METHOD(Players, "A field for a component lists a placed scene itself when it has it, and what is in it", "[entity field]")
{
    Temp.Write("Game/assets/lamp.scene", crimson::tests::SceneOf(R"({ "light": {}, "children": [ { "name": "Bulb", "light": {} }, { "name": "Stand" } ] })"));
    Temp.Write("Game/assets/room.scene", crimson::tests::SceneWith(R"({ "name": "Desk Lamp", "instance": "lamp.scene" }, { "name": "Desk" })"));
    Session.GetAssetEditor().Refresh();
    Session.OpenScene(Session.GetAssets().Database().Find<SceneAsset>("room.scene"));
    Session.Update(0.0f);

    CHECK(Labels(List(&TypeOf<LightComponent>())) == std::vector<std::string>{ "None", "Desk Lamp", "Bulb in Desk Lamp" });
    CHECK(entity_drag::Fits(Root(0), &TypeOf<LightComponent>()));
    CHECK_FALSE(entity_drag::Fits(Root(1), &TypeOf<LightComponent>()));
}

TEST_CASE_METHOD(Players, "Entities are found by their name and by what they are under", "[entity field]")
{
    CHECK(Labels(List(nullptr, "rock")) == std::vector<std::string>{ "None", "Rock" });
    CHECK(Labels(List(nullptr, "player 2")) == std::vector<std::string>{ "None", "Player 2", "Head in Player 2", "Eyes in Player 2 / Head" });

    // Not by the "in" that is shown before it
    CHECK(Labels(List(nullptr, "in")) == std::vector<std::string>{ "None" });
}

TEST_CASE_METHOD(Players, "A field takes only entities that have its component", "[entity field]")
{
    CHECK(entity_drag::Fits(Root(1), nullptr));
    CHECK_FALSE(entity_drag::Fits(Root(1), &TypeOf<CameraComponent>()));
    CHECK(entity_drag::Fits(Child(Child(Root(0))), &TypeOf<CameraComponent>()));
    CHECK_FALSE(entity_drag::Fits(ConstEntity{}, nullptr));
}

TEST_CASE_METHOD(Players, "A field says what it names, what an empty one stands for, and what is missing", "[entity field]")
{
    const EntityID eyes = IdOf(Child(Child(Root(0))));
    const EntityFieldOptions camera{ .Component = &TypeOf<CameraComponent>(), .None = "Automatic", .WhenEmpty = eyes };

    CHECK(EntityFieldText(Session, {}, {}) == "None");
    CHECK(EntityFieldText(Session, IdOf(Root(1)), {}) == "Rock");
    CHECK(EntityFieldText(Session, EntityID::Generate(), {}) == "Missing entity");

    CHECK(EntityFieldText(Session, {}, camera) == "Automatic (Eyes)");
    CHECK(EntityFieldText(Session, eyes, camera) == "Eyes");
    CHECK(EntityFieldText(Session, {}, { .Component = camera.Component, .None = "Automatic" }) == "Automatic");

    // It is there, but isn't a camera
    CHECK(EntityFieldText(Session, IdOf(Root(1)), camera) == "Missing Camera");
}

TEST_CASE_METHOD(Players, "The root is called what the scene's file is now, until it has a name", "[entity field]")
{
    const ConstEntity root = World.GetRoot();
    REQUIRE_FALSE(root.Has<NameComponent>());

    CHECK(EntityName(Session, root) == "level");
    CHECK(EntityFieldText(Session, IdOf(root), {}) == "level");
    CHECK(EntityName(Session, Root(1)) == "Rock");

    // Nothing says that it is in the root, as everything is
    CHECK(EntityLocation(Root(1)).empty());
    CHECK(EntityLocation(Child(Root(0))) == "in Player 1");

    REQUIRE(Session.GetAssetEditor().Rename(Session.GetSceneAsset(), "arena.scene"));
    CHECK(EntityName(Session, root) == "arena");

    Session.GetSceneEditor().Put(root, AnyValue::Of(NameComponent{ "Everything" }));
    CHECK(EntityName(Session, root) == "Everything");

    // The name of a file is only the root's
    Session.GetSceneEditor().Remove(Root(1), TypeOf<NameComponent>());
    CHECK(EntityName(Session, Root(1)) == "Unnamed");
}

TEST_CASE_METHOD(Players, "The root of a scene without a file is unnamed", "[entity field]")
{
    // Which is what is open when none of the project's can be read
    for (const char* path : { "level.scene", "player.scene" })
        Temp.Write(std::string("Game/assets/") + path, "{ broken");

    const ProjectSession broken(Created, GetEngineResources(), Recents, [] { return false; });
    REQUIRE_FALSE(broken.GetSceneAsset());
    CHECK(EntityName(broken, broken.GetScene().GetRoot()) == "Unnamed");
}
