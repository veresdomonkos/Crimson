#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/editor/panels/entity_drag.hpp>
#include <crimson/editor/panels/entity_field.hpp>
#include <crimson/editor/panels/entity_look.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::editor::EntityFieldOptions;
using crimson::editor::EntityFieldText;
using crimson::editor::EntityLocation;
using crimson::editor::PickerEntry;
using crimson::editor::PickerKey;
using crimson::tests::TempFolder;

namespace entity_drag = crimson::editor::entity_drag;
namespace entity_picker = crimson::editor::entity_picker;
namespace picker_entries = crimson::editor::picker_entries;

namespace
{
    // Two instances of a scene with a camera under a head, and an entity without one
    struct Players
    {
        TempFolder Temp;
        ProjectRuntime Runtime{ GetEngineResources(), WriteScenes(Temp) };
        Scene World;

        Players()
        {
            const SceneID level = Runtime.Assets().Load<SceneAsset>("level.scene");
            REQUIRE(level);
            World.Open(Runtime.Assets().Get(level), Runtime.Assets(), level);
        }

        static std::filesystem::path WriteScenes(const TempFolder& temp)
        {
            temp.Write("player.scene", R"({ "version": 1, "entities": [ { "name": "Head", "children": [ { "name": "Eyes", "camera": {} } ] } ] })");
            temp.Write("level.scene", R"({ "version": 1, "entities": [
                { "name": "Player 1", "instance": "player.scene" },
                { "name": "Rock" },
                { "name": "Player 2", "instance": "player.scene" } ] })");
            return temp.Path();
        }

        [[nodiscard]] std::vector<PickerEntry> List(const TypeInfo* component, std::string_view search = "") const
        {
            return picker_entries::Matching(entity_picker::Entries(World, Runtime.Types(), component, "None"), search);
        }

        [[nodiscard]] ConstEntity Root(size_t index) const { return World.GetEntity(World.GetRoots()[index]); }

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
        "None",
        "Player 1", "Head in Player 1", "Eyes in Player 1 / Head",
        "Rock",
        "Player 2", "Head in Player 2", "Eyes in Player 2 / Head" });

    CHECK(entries[0].Key == PickerKey(EntityID{}));
    CHECK(entries[4].Key == PickerKey(IdOf(Root(1))));
}

TEST_CASE_METHOD(Players, "A field for a component lists only what has it, and tells two instances apart", "[entity field]")
{
    const std::vector<PickerEntry> cameras = List(&TypeOf<CameraComponent>());

    CHECK(Labels(cameras) == std::vector<std::string>{ "None", "Eyes in Player 1 / Head", "Eyes in Player 2 / Head" });

    CHECK(cameras[1].Key == PickerKey(IdOf(Child(Child(Root(0))))));
    CHECK(cameras[2].Key == PickerKey(IdOf(Child(Child(Root(2))))));
    CHECK(cameras[1].Key != cameras[2].Key);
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

    CHECK(EntityFieldText(World, {}, {}) == "None");
    CHECK(EntityFieldText(World, IdOf(Root(1)), {}) == "Rock");
    CHECK(EntityFieldText(World, EntityID::Generate(), {}) == "Missing entity");

    CHECK(EntityFieldText(World, {}, camera) == "Automatic (Eyes)");
    CHECK(EntityFieldText(World, eyes, camera) == "Eyes");
    CHECK(EntityFieldText(World, {}, { .Component = camera.Component, .None = "Automatic" }) == "Automatic");

    // It is there, but isn't a camera
    CHECK(EntityFieldText(World, IdOf(Root(1)), camera) == "Missing Camera");
}
