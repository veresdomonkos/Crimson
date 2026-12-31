#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <concepts>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <crimson/game/behaviour.hpp>
#include <crimson/game/scope.hpp>
#include <crimson/scene/behaviour_builder.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/scene_fragment.hpp>

#include <crimson/scene/scene_camera.hpp>
#include <crimson/reflection/type_builder.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson/editor/asset_editor.hpp>
#include <crimson/editor/component_edits.hpp>
#include <crimson/editor/edit_history.hpp>
#include <crimson/editor/inspector/type_plugin.hpp>
#include <crimson/editor/scene_editor.hpp>
#include <crimson/editor/selection.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/physics/physics_components.hpp>

#include "support/asset_loading.hpp"
#include "support/health_components.hpp"
#include "support/log_counter.hpp"
#include "support/scene_files.hpp"
#include "support/script_types.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using crimson::editor::AssetEditor;
using crimson::editor::AssignAsset;
using crimson::editor::EditHistory;
using crimson::editor::FindDropField;
using crimson::editor::FindSpawnField;
using crimson::editor::SceneEditor;
using crimson::editor::Selection;
using crimson::editor::TypePlugins;
using crimson::tests::HealthBarComponent;
using crimson::tests::HealthComponent;
using crimson::tests::OrdersComponent;
using crimson::tests::LoadAll;
using crimson::tests::LogCounter;
using crimson::tests::RegisterScriptComponent;
using crimson::tests::SceneOf;
using crimson::tests::ScriptValue;
using crimson::tests::SetScriptValue;
using crimson::tests::TempFolder;
using crimson::tests::UnderRoot;
using crimson::tests::WrittenScene;

namespace
{
    // Apart from the fixture, so the files are there before the asset manager looks
    struct ProjectFiles
    {
        TempFolder Temp;

        ProjectFiles()
        {
            Temp.Write("triangle.obj", "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n");
            Temp.Write("thing.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");
            Temp.Write("crate.scene", R"({ "version": 1, "entities": [ { "name": "Lid", "children": [ { "name": "Knob" } ] } ] })");
        }
    };

    struct Fixture : ProjectFiles
    {
        ProjectRuntime Runtime{ GetEngineResources(), RegisterEngineTypes, Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        Scene World; // what a test sets up is written to it, which is no edit
        Selection Selected;
        EditHistory History;
        SceneEditor Editor{ World, &History, Assets, Selected };
        AssetEditor AssetEdits{ Assets, History, [](std::span<const AssetID>) {}, [](std::span<const AssetID>) {} };

        Fixture() { LoadAll(Assets); }

        // Other settings, given as a change of the ones there are
        template <std::invocable<SceneSettings&> F>
        void Change(F&& change)
        {
            SceneSettings settings = World.GetSettings();
            std::forward<F>(change)(settings);
            Editor.SetSettings(settings);
        }

        // What the scene would save as
        std::string Capture() { return WrittenScene(Assets, World); }

        Entity Child(ConstEntity parent, size_t index) { return World.GetEntity(parent.Get<RelationshipComponent>().Children.at(index)); }

        static EntityID IdOf(ConstEntity entity) { return entity.Get<IdComponent>().Id; }
    };
}

TEST_CASE_METHOD(Fixture, "A change to an entity is undone and redone", "[scene editor]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    lamp.Emplace<LightComponent>();
    const Entity other = World.CreateEntity("Other");

    const std::string before = Capture();

    Editor.Edit<TransformComponent>(lamp, [&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); });
    Editor.Edit<LightComponent>(lamp, [&](LightComponent& c) { c.Intensity = 5.0f; });
    REQUIRE(History.Commit());

    const std::string after = Capture();

    REQUIRE(History.Undo());
    CHECK(Capture() == before);
    CHECK_FALSE(History.CanUndo());

    REQUIRE(History.Redo());
    CHECK(Capture() == after);

    // Only that entity was touched, so the others are the same entities as before
    CHECK(other);
    CHECK(lamp);
}

TEST_CASE_METHOD(Fixture, "Undo puts back the component that was patched, and what is under the entity follows", "[scene editor]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    const Entity bulb = World.CreateEntity("Bulb", lamp);

    Editor.Edit<TransformComponent>(lamp, [&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); });

    const auto position = [&] { return glm::vec3(bulb.Get<WorldTransformComponent>().Matrix[3]); };
    CHECK(position() == glm::vec3(1.0f, 2.0f, 3.0f));
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(lamp.Get<TransformComponent>().Position == glm::vec3(0.0f));
    CHECK(position() == glm::vec3(0.0f));

    REQUIRE(History.Redo());
    CHECK(lamp.Get<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK(position() == glm::vec3(1.0f, 2.0f, 3.0f));
}

TEST_CASE_METHOD(Fixture, "Nothing changed is no step", "[scene editor]")
{
    const Entity entity = World.CreateEntity("Thing");

    // Written with what they have
    Editor.Edit<TransformComponent>(entity, [](TransformComponent&) {});
    Editor.SetSettings(World.GetSettings());
    CHECK_FALSE(History.Commit());
    CHECK_FALSE(History.CanUndo());
}

TEST_CASE_METHOD(Fixture, "A component patched and changed back in a step makes no step", "[scene editor]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    lamp.Emplace<LightComponent>(LightComponent{ .Intensity = 2.0f });

    Editor.Edit<LightComponent>(lamp, [&](LightComponent& c) { c.Intensity = 8.0f; });
    Editor.Edit<LightComponent>(lamp, [&](LightComponent& c) { c.Intensity = 2.0f; });
    CHECK_FALSE(History.Commit());

    // The same for a drag that comes back to where it started, which the history doesn't keep either
    const Entity moved = World.CreateEntity("Moved");
    const Entity target = World.CreateEntity("Target");

    Editor.Place(moved, target, 0);
    Editor.Place(moved, World.GetRoot(), 1);
    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "A component of a runtime type, or one with a list, is undone through a copy of it", "[scene editor]")
{
    const TypeInfo* health = RegisterScriptComponent(Runtime.Types(), "health", "Health", { { "max", "Max", int32_t{ 3 } } });
    REQUIRE(health);

    const Entity guard = World.CreateEntity("Guard");
    guard.Emplace(*health);
    guard.Emplace(TypeOf<MeshRendererComponent>());

    Editor.Edit(guard, *health, [&](MutAnyPtr component) { health->FindField("max")->In(component).As<int32_t>() = 10; });
    Editor.Edit<MeshRendererComponent>(guard, [&](MeshRendererComponent& c) { c.MaterialAssets.resize(2); });
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(ScriptValue<int32_t>(guard, *health, "max") == 3);
    CHECK(guard.Get<MeshRendererComponent>().MaterialAssets.empty());

    REQUIRE(History.Redo());
    CHECK(ScriptValue<int32_t>(guard, *health, "max") == 10);
    CHECK(guard.Get<MeshRendererComponent>().MaterialAssets.size() == 2);
}

TEST_CASE_METHOD(Fixture, "Values inside a script component's own struct and list are undone with it", "[scene editor]")
{
    using namespace crimson::tests;

    const TypeInfo* reward = RegisterScriptStruct(Runtime.Types(), "reward", "Reward", { { "amount", "Amount", int32_t{ 1 } } });
    const TypeInfo* rewards = RegisterScriptList(Runtime.Types(), "rewards", "Rewards", *reward);
    const TypeInfo* quest = RegisterScriptComponent(Runtime.Types(), "quest", "Quest", {
        { "title", "Title", std::string("Dig") },
        { "main", "Main", AnyValue::New(*reward) },
        { "extra", "Extra", AnyValue::New(*rewards) } });
    REQUIRE(quest);

    const Entity board = World.CreateEntity("Board");
    board.Emplace(*quest);

    const AnyValue before = AnyValue::CopyOf(board.Find(*quest));

    Editor.Edit(board, *quest, [&](MutAnyPtr component)
    {
        quest->FindField("title")->In(component).As<std::string>() = "Climb";
        reward->Fields[0].In(quest->FindField("main")->In(component)).As<int32_t>() = 5;

        const MutAnyPtr extra = quest->FindField("extra")->In(component);
        rewards->List.Resize(extra, 1);
        reward->Fields[0].In(rewards->List.MutableAt(extra, 0)).As<int32_t>() = 7;
    });

    const AnyValue after = AnyValue::CopyOf(board.Find(*quest));
    REQUIRE_FALSE(Equal(before.View(), after.View()));
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Equal(board.Find(*quest), before.View()));

    REQUIRE(History.Redo());
    CHECK(Equal(board.Find(*quest), after.View()));
}

TEST_CASE_METHOD(Fixture, "A deleted entity comes back with what was under it", "[scene editor]")
{
    const TypeInfo* health = RegisterScriptComponent(Runtime.Types(), "health", "Health", { { "max", "Max", int32_t{ 3 } } });
    REQUIRE(health);

    World.CreateEntity("First");
    const Entity parent = World.CreateEntity("Parent");
    const Entity light = World.CreateEntity("Light", parent);
    light.Emplace<LightComponent>(LightComponent{ .Type = LightType::Spot, .Intensity = 3.0f });
    const Entity guard = World.CreateEntity("Guard", parent);
    guard.Emplace(*health);
    SetScriptValue<int32_t>(guard, *health, "max", 10);
    World.CreateEntity("Last");

    const EntityID parentId = IdOf(parent);
    const EntityID guardId = IdOf(guard);
    const std::string before = Capture();

    Editor.Destroy(parent);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Capture() == before);

    // In its place, with its ids and components
    const Entity restored = World.GetEntity(UnderRoot(World)[1]);
    CHECK(IdOf(restored) == parentId);
    CHECK(Child(restored, 0).Get<LightComponent>().Type == LightType::Spot);
    CHECK(IdOf(Child(restored, 1)) == guardId);
    CHECK(ScriptValue<int32_t>(Child(restored, 1), *health, "max") == 10);

    REQUIRE(History.Redo());
    CHECK_FALSE(World.FindEntity(parentId));
    CHECK_FALSE(World.FindEntity(guardId));
    CHECK(UnderRoot(World).size() == 2);
}

TEST_CASE_METHOD(Fixture, "A created entity goes on undo and comes back on redo", "[scene editor]")
{
    const Entity parent = World.CreateEntity("Parent");

    const ConstEntity created = Editor.Create("New", parent);
    Editor.Put(created, AnyValue::Of(LightComponent{}));
    REQUIRE(History.Commit());

    const EntityID id = IdOf(created);
    const std::string after = Capture();

    REQUIRE(History.Undo());
    CHECK_FALSE(World.FindEntity(id));
    CHECK(parent.Get<RelationshipComponent>().Children.empty());

    REQUIRE(History.Redo());
    CHECK(Capture() == after);
    CHECK(World.FindEntity(id).Has<LightComponent>());
}

TEST_CASE_METHOD(Fixture, "Entities duplicated together come back in their places, whatever order they were given in", "[scene editor]")
{
    const Entity floor = World.CreateEntity("Floor");
    const Entity pyramid = World.CreateEntity("Pyramid");
    World.CreateEntity("Sun");
    World.CreateEntity("Sky");

    const std::vector<ConstEntity> copies = Editor.Duplicate(std::vector<ConstEntity>{ pyramid, floor });
    REQUIRE(History.Commit());

    // In the order they were given
    REQUIRE(copies.size() == 2);
    CHECK(copies[0].Get<NameComponent>().Name == "Pyramid");
    CHECK(copies[1].Get<NameComponent>().Name == "Floor");

    const std::string after = Capture();

    REQUIRE(History.Undo());
    CHECK(UnderRoot(World).size() == 4);

    REQUIRE(History.Redo());
    CHECK(Capture() == after);
}

TEST_CASE_METHOD(Fixture, "An entity made and patched in a step is one created entity, which comes back as patched", "[scene editor]")
{

    const ConstEntity created = Editor.Create("New", World.GetRoot());
    Editor.Edit<TransformComponent>(created, [&](TransformComponent& c) { c.Position = glm::vec3(5.0f, 0.0f, 0.0f); });
    REQUIRE(History.Commit());

    const EntityID id = IdOf(created);

    REQUIRE(History.Undo());
    CHECK_FALSE(World.FindEntity(id));
    CHECK(UnderRoot(World).empty());

    REQUIRE(History.Redo());
    REQUIRE(World.FindEntity(id));
    CHECK(World.FindEntity(id).Get<TransformComponent>().Position == glm::vec3(5.0f, 0.0f, 0.0f));
}

TEST_CASE_METHOD(Fixture, "An entity made and deleted in a step leaves nothing, whichever way it is gone through", "[scene editor]")
{
    const Entity existing = World.CreateEntity("Existing");
    const std::string before = Capture();

    const ConstEntity created = Editor.Create("Short-lived", existing);
    Editor.Put(Editor.Create("Child", created), AnyValue::Of(LightComponent{}));
    Editor.Destroy(created);
    REQUIRE(History.Commit());
    CHECK(Capture() == before);

    REQUIRE(History.Undo());
    CHECK(Capture() == before);

    REQUIRE(History.Redo());
    CHECK(Capture() == before);
}

TEST_CASE_METHOD(Fixture, "An entity patched and then deleted in a step comes back as it was before the patch, with its children", "[scene editor]")
{
    const Entity parent = World.CreateEntity("Parent");
    parent.Emplace<LightComponent>(LightComponent{ .Intensity = 2.0f });
    const Entity child = World.CreateEntity("Child", parent);
    child.Emplace<LightComponent>(LightComponent{ .Intensity = 4.0f });

    const std::string before = Capture();
    const EntityID parentId = IdOf(parent);

    Editor.Edit<LightComponent>(child, [&](LightComponent& c) { c.Intensity = 40.0f; });
    Editor.Edit<LightComponent>(parent, [&](LightComponent& c) { c.Intensity = 20.0f; });
    Editor.Edit<NameComponent>(parent, [&](NameComponent& c) { c.Name = "Renamed"; });
    Editor.Destroy(parent);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Capture() == before);

    const Entity restored = World.FindEntity(parentId);
    REQUIRE(restored);
    CHECK(restored.Get<LightComponent>().Intensity == 2.0f);
    CHECK(Child(restored, 0).Get<LightComponent>().Intensity == 4.0f);
}

TEST_CASE_METHOD(Fixture, "An entity moved under one that is deleted in the same step comes back where it was", "[scene editor]")
{
    const Entity home = World.CreateEntity("Home");
    const Entity moved = World.CreateEntity("Moved", home);
    moved.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    const Entity kid = World.CreateEntity("Kid", moved);
    World.CreateEntity("Sibling", home);
    const Entity doomed = World.CreateEntity("Doomed");
    doomed.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(5.0f, 0.0f, 0.0f); });

    const std::string before = Capture();
    const EntityID movedId = IdOf(moved);

    REQUIRE(Editor.Place(moved, doomed, 0));

    SECTION("Deleted along with it")
    {
        Editor.Destroy(doomed);
        REQUIRE(History.Commit());
        const std::string after = Capture();

        REQUIRE(History.Undo());
        CHECK(Capture() == before);

        const Entity restored = World.FindEntity(movedId);
        REQUIRE(restored);
        CHECK(home.Get<RelationshipComponent>().Children.front() == restored.GetRaw());
        CHECK(restored.Get<TransformComponent>().Position == glm::vec3(1.0f, 0.0f, 0.0f));

        REQUIRE(History.Redo());
        CHECK(Capture() == after);
        CHECK_FALSE(World.FindEntity(movedId));
    }

    SECTION("Its old parent deleted in between")
    {
        Editor.Destroy(home);
        Editor.Destroy(doomed);
        REQUIRE(History.Commit());
        REQUIRE(UnderRoot(World).empty());

        REQUIRE(History.Undo());
        CHECK(Capture() == before);

        REQUIRE(History.Redo());
        CHECK(UnderRoot(World).empty());
    }

    SECTION("A child of it moved out before")
    {
        REQUIRE(Editor.Place(kid, World.GetRoot(), 2));
        Editor.Destroy(doomed);
        REQUIRE(History.Commit());
        const std::string after = Capture();

        REQUIRE(History.Undo());
        CHECK(Capture() == before);

        REQUIRE(History.Redo());
        CHECK(Capture() == after);
        CHECK(UnderRoot(World).size() == 2);
    }
}

TEST_CASE_METHOD(Fixture, "An entity moved under one made in the same step and deleted with it comes back where it was", "[scene editor]")
{
    const Entity home = World.CreateEntity("Home");
    World.CreateEntity("First", home);
    const Entity moved = World.CreateEntity("Moved", home);
    moved.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    World.CreateEntity("Kid", moved);

    const std::string before = Capture();
    const EntityID movedId = IdOf(moved);

    // Under two made in the step, so neither the one deleted nor its parent is from before it
    const ConstEntity made = Editor.Create("Made", World.GetRoot());
    Editor.Edit<TransformComponent>(made, [&](TransformComponent& c) { c.Position = glm::vec3(5.0f, 0.0f, 0.0f); });
    const ConstEntity inner = Editor.Create("Inner", made);
    REQUIRE(Editor.Place(moved, inner, 0));
    Editor.Destroy(made);
    REQUIRE(History.Commit());
    const std::string after = Capture();

    REQUIRE(History.Undo());
    CHECK(Capture() == before);

    const Entity restored = World.FindEntity(movedId);
    REQUIRE(restored);
    CHECK(Child(home, 1) == restored);
    CHECK(Child(restored, 0).Get<NameComponent>().Name == "Kid");

    REQUIRE(History.Redo());
    CHECK(Capture() == after);
    CHECK_FALSE(World.FindEntity(movedId));
}

TEST_CASE_METHOD(Fixture, "A reparented entity goes back where it was", "[scene editor]")
{
    const Entity first = World.CreateEntity("First");
    first.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(10.0f, 0.0f, 0.0f); });
    const Entity moved = World.CreateEntity("Moved");
    moved.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    World.CreateEntity("Last");

    const std::string before = Capture();

    Editor.Place(moved, first, 0);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Capture() == before);
    CHECK(UnderRoot(World)[1] == moved.GetRaw());
    CHECK(moved.Get<TransformComponent>().Position == glm::vec3(1.0f, 0.0f, 0.0f));

    REQUIRE(History.Redo());
    CHECK(moved.Get<RelationshipComponent>().Parent == first.GetRaw());
}

TEST_CASE_METHOD(Fixture, "An entity moved to another parent and index is one step, which undo and redo put back as a whole", "[scene editor]")
{
    const Entity first = World.CreateEntity("First");
    first.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(10.0f, 0.0f, 0.0f); });
    const Entity second = World.CreateEntity("Second");
    const Entity a = World.CreateEntity("A", second);
    const Entity b = World.CreateEntity("B", second);
    const Entity moved = World.CreateEntity("Moved", first);
    moved.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    const Entity last = World.CreateEntity("Last", first);

    const std::string before = Capture();

    REQUIRE(Editor.Place(moved, second, 1));
    REQUIRE(History.Commit());

    const std::string after = Capture();
    CHECK(second.Get<RelationshipComponent>().Children == std::vector{ a.GetRaw(), moved.GetRaw(), b.GetRaw() });

    REQUIRE(History.Undo());
    CHECK(Capture() == before);
    CHECK(first.Get<RelationshipComponent>().Children == std::vector{ moved.GetRaw(), last.GetRaw() });
    CHECK_FALSE(History.CanUndo());

    REQUIRE(History.Redo());
    CHECK(Capture() == after);
    CHECK(second.Get<RelationshipComponent>().Children == std::vector{ a.GetRaw(), moved.GetRaw(), b.GetRaw() });
}

TEST_CASE_METHOD(Fixture, "Moving and reparenting an entity gives back the exact local transform each time", "[scene editor]")
{
    const Entity first = World.CreateEntity("First");
    first.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(10.0f, 3.0f, 0.0f); c.Scale = glm::vec3(2.0f); });
    const Entity moved = World.CreateEntity("Moved");
    moved.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); c.Rotation = glm::quat(glm::radians(glm::vec3(0.0f, 33.0f, 0.0f))); });

    const glm::vec3 position = moved.Get<TransformComponent>().Position;
    const glm::quat rotation = moved.Get<TransformComponent>().Rotation;
    const glm::vec3 scale = moved.Get<TransformComponent>().Scale;

    Editor.Place(moved, first, 0);
    Editor.Edit<TransformComponent>(moved, [&](TransformComponent& c) { c.Position.x += 1.0f; });
    REQUIRE(History.Commit());

    const glm::vec3 reparented = moved.Get<TransformComponent>().Position;

    for (int round = 0; round < 3; ++round)
    {
        REQUIRE(History.Undo());
        CHECK(moved.Get<TransformComponent>().Position == position);
        CHECK(moved.Get<TransformComponent>().Rotation == rotation);
        CHECK(moved.Get<TransformComponent>().Scale == scale);
        CHECK(moved.Get<RelationshipComponent>().Parent == World.GetRoot().GetRaw());

        REQUIRE(History.Redo());
        CHECK(moved.Get<TransformComponent>().Position == reparented);
        CHECK(moved.Get<RelationshipComponent>().Parent == first.GetRaw());
    }
}

TEST_CASE_METHOD(Fixture, "Adding and removing a component is undone", "[scene editor]")
{
    const Entity entity = World.CreateEntity("Thing");

    SECTION("Added")
    {
        Editor.Put(entity, AnyValue::Of(LightComponent{}));
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        CHECK_FALSE(entity.Has<LightComponent>());
    }

    SECTION("Removed, it comes back with its values")
    {
        entity.Emplace<LightComponent>(LightComponent{ .Intensity = 7.0f });

        Editor.Remove(entity, TypeOf<LightComponent>());
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        REQUIRE(entity.Has<LightComponent>());
        CHECK(entity.Get<LightComponent>().Intensity == 7.0f);
    }
}

namespace
{
    class Turret : public crimson::Behaviour
    {
    public:
        float Range = 10.0f;
        int Shots = 0;
        ComponentID<RigidBodyComponent> Body;
    };

    void Describe(BehaviourBuilder<Turret>& turret)
    {
        turret.Named("turret", "Turret").Export("range", &Turret::Range).Require(&Turret::Body);
    }

    class ArenaScope : public crimson::Scope
    {
    public:
        ComponentID<Turret> Boss;
        void Configure(crimson::ScopeContents& contents) override { contents.Add(Boss); }
    };

    void Describe(crimson::ScopeBuilder<ArenaScope>& scope) { scope.Named("arenaScope", "Arena Scope").Export("boss", &ArenaScope::Boss); }
}

TEST_CASE_METHOD(Fixture, "A behaviour and a scope are added, edited and removed like any component, and that is undone", "[scene editor]")
{
    Runtime.Types().Register<Turret>();
    Runtime.Types().Register<ArenaScope>();

    const ConstEntity tower = Editor.Create("Tower", World.GetRoot());
    Editor.Put(tower, AnyValue::New(TypeOf<RigidBodyComponent>()));
    Editor.Put(tower, AnyValue::New(TypeOf<Turret>()));
    Editor.Put(tower, AnyValue::New(TypeOf<ArenaScope>()));
    REQUIRE(History.Commit());

    // The same object all along, which only has the exported fields set
    Turret& turret = World.GetEntity(tower.GetRaw()).Get<Turret>();
    turret.Shots = 3;
    CHECK(Editor.Edit(tower, TypeOf<Turret>(), [](MutAnyPtr value) { value.As<Turret>().Range = 20.0f; }));
    CHECK(turret.Range == 20.0f);
    CHECK(turret.Shots == 3);
    REQUIRE(History.Commit());

    Editor.Edit(tower, TypeOf<ArenaScope>(), [&](MutAnyPtr value) { value.As<ArenaScope>().Boss = ComponentID<Turret>(IdOf(tower)); });
    REQUIRE(History.Commit());
    const std::string after = Capture();

    History.Undo();
    History.Undo();
    CHECK(turret.Range == 10.0f);
    History.Redo();
    History.Redo();
    CHECK(Capture() == after);

    const LogCounter errors(LogLevel::Error, "Can't remove the Rigid Body, as the Turret on the same entity requires it");
    const uint64_t position = History.Position();
    Editor.Remove(tower, TypeOf<RigidBodyComponent>());
    CHECK(errors.Count() == 1);
    CHECK(History.Position() == position);

    Editor.Remove(tower, TypeOf<Turret>());
    REQUIRE(History.Commit());
    Editor.Remove(tower, TypeOf<RigidBodyComponent>());
    REQUIRE(History.Commit());
    CHECK_FALSE(tower.Has<RigidBodyComponent>());
    History.Undo();
    History.Undo();
    CHECK(Capture() == after);

    // With its entity
    Editor.Destroy(tower);
    REQUIRE(History.Commit());
    History.Undo();
    CHECK(Capture() == after);
}

TEST_CASE_METHOD(Fixture, "A rename and the header's switch are changes of components, which undo takes back", "[scene editor]")
{
    const Entity named = World.CreateEntity("Guard");
    const Entity unnamed = World.CreateEntity("Scout");
    unnamed.Remove<NameComponent>();

    SECTION("A rename")
    {
        Editor.Edit<NameComponent>(named, [&](NameComponent& c) { c.Name = "Captain"; });
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        CHECK(named.Get<NameComponent>().Name == "Guard");

        REQUIRE(History.Redo());
        CHECK(named.Get<NameComponent>().Name == "Captain");
    }

    SECTION("Naming an entity that had no name undoes to none")
    {
        Editor.Put(unnamed, AnyValue::Of(NameComponent{ "Scout" }));
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        CHECK_FALSE(unnamed.Has<NameComponent>());

        REQUIRE(History.Redo());
        CHECK(unnamed.Get<NameComponent>().Name == "Scout");
    }

    SECTION("Switching it off undoes to no tag")
    {
        Editor.Put(named, AnyValue::Of(InactiveComponent{}));
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        CHECK_FALSE(named.Has<InactiveComponent>());

        REQUIRE(History.Redo());
        CHECK(named.Has<InactiveComponent>());

        // And on again
        Editor.Remove(named, TypeOf<InactiveComponent>());
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        CHECK(named.Has<InactiveComponent>());
    }
}

TEST_CASE_METHOD(Fixture, "Where an entity is among its siblings is undone", "[scene editor]")
{
    const Entity parent = World.CreateEntity("Parent");
    const Entity a = World.CreateEntity("A", parent);
    const Entity b = World.CreateEntity("B", parent);
    const Entity c = World.CreateEntity("C", parent);

    Editor.Place(a, parent, 2);
    REQUIRE(History.Commit());
    CHECK(parent.Get<RelationshipComponent>().Children == std::vector{ b.GetRaw(), c.GetRaw(), a.GetRaw() });

    REQUIRE(History.Undo());
    CHECK(parent.Get<RelationshipComponent>().Children == std::vector{ a.GetRaw(), b.GetRaw(), c.GetRaw() });

    REQUIRE(History.Redo());
    CHECK(parent.Get<RelationshipComponent>().Children == std::vector{ b.GetRaw(), c.GetRaw(), a.GetRaw() });
}

TEST_CASE_METHOD(Fixture, "A deleted instance comes back with its scene's entities", "[scene editor]")
{
    const Entity instance = CreateSceneInstance(Assets.Database().Find<SceneAsset>("crate.scene"), World.GetRoot(), Assets, {});
    REQUIRE(instance);

    Editor.Destroy(instance);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    REQUIRE(UnderRoot(World).size() == 1);

    const Entity restored = World.GetEntity(UnderRoot(World)[0]);
    CHECK(restored.Has<SceneInstanceComponent>());
    CHECK(Child(restored, 0).Has<InstancedComponent>());
    CHECK(Child(Child(restored, 0), 0).Get<NameComponent>().Name == "Knob");
}

TEST_CASE_METHOD(Fixture, "A reference to a component of a placed scene, or of what is in it, is undone, and works again once the scene is back", "[scene editor]")
{
    Runtime.Types().Register<HealthComponent>();
    Runtime.Types().Register<HealthBarComponent>();
    Temp.Write("player.scene", SceneOf(R"({ "health": { "max": 5 }, "children": [ { "name": "Head", "health": { "max": 2 } } ] })"));
    Assets.Refresh();

    const ConstEntity player = Editor.CreateInstance(Assets.Load<SceneAsset>("player.scene"), World.GetRoot());
    const Entity bar = World.CreateEntity("Bar");
    bar.Emplace<HealthBarComponent>();
    History.Commit();

    const bool itself = GENERATE(true, false);
    const EntityID part = IdOf(itself ? player : Child(player, 0));
    const auto shown = [&] { return World.FindEntity(bar.Get<HealthBarComponent>().Shows); };

    Editor.Edit<HealthBarComponent>(bar, [&](HealthBarComponent& c) { c.Shows = ComponentID<HealthComponent>(part); });
    REQUIRE(History.Commit());
    REQUIRE(History.Undo());
    CHECK_FALSE(bar.Get<HealthBarComponent>().Shows);
    REQUIRE(History.Redo());
    REQUIRE(shown());

    // What is selected goes with the scene too, and is selected again with it
    Selected.Select(shown());

    Editor.Destroy(player);
    REQUIRE(History.Commit());

    for (int round = 0; round < 2; ++round)
    {
        CHECK_FALSE(shown());
        CHECK_FALSE(Selected.GetEntity());
        CHECK(bar.Get<HealthBarComponent>().Shows == part);

        REQUIRE(History.Undo());
        REQUIRE(shown());
        CHECK(IdOf(shown()) == part);
        CHECK(Selected.GetEntity() == shown());
        CHECK(shown().Get<HealthComponent>().Max == (itself ? 5 : 2));

        REQUIRE(History.Redo());
    }
}

TEST_CASE_METHOD(Fixture, "What a placed scene names itself is the same once it was deleted and is back", "[scene editor]")
{
    Runtime.Types().Register<HealthComponent>();
    Runtime.Types().Register<OrdersComponent>();

    const EntityID rock = IdOf(World.CreateEntity("Rock"));
    const ConstEntity crate = Editor.CreateInstance(Assets.Database().Find<SceneAsset>("crate.scene"), World.GetRoot());
    REQUIRE(crate);
    const EntityID id = IdOf(crate);

    Editor.Put(crate, AnyValue::Of(OrdersComponent{ .Follows = rock }));
    REQUIRE(History.Commit());
    Editor.Destroy(crate);
    REQUIRE(History.Commit());
    REQUIRE(History.Undo());

    REQUIRE(World.FindEntity(id));
    CHECK(World.FindEntity(id).Get<OrdersComponent>().Follows == rock);
}

TEST_CASE_METHOD(Fixture, "Expanding an instance records nothing, and what an undo shows of it comes from the expansion", "[scene editor]")
{
    const SceneID crate = Assets.Database().Find<SceneAsset>("crate.scene");
    const Entity instance = CreateSceneInstance(crate, World.GetRoot(), Assets, {});
    REQUIRE(instance);

    // Emptied and expanded again, as when what the instance shows was imported again
    RemoveContent(instance, Assets.Types());
    ExpandSceneInstances(World.GetRoot(), Assets, {});
    CHECK_FALSE(History.Commit());

    // Created with its content, and undone with it
    const ConstEntity second = Editor.CreateInstance(crate, World.GetRoot());
    REQUIRE(second);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(UnderRoot(World).size() == 1);

    REQUIRE(History.Redo());
    REQUIRE(UnderRoot(World).size() == 2);
    CHECK(Child(World.GetEntity(UnderRoot(World)[1]), 0).Has<InstancedComponent>());
}

TEST_CASE_METHOD(Fixture, "What was selected inside stays selected through unpacking, making an instance, and undo", "[scene editor]")
{
    const SceneID crate = Assets.Database().Find<SceneAsset>("crate.scene");
    const ConstEntity instance = Editor.CreateInstance(crate, World.GetRoot());
    REQUIRE(instance);
    History.Commit();

    const EntityID knob = IdOf(Child(Child(instance, 0), 0));
    Selected.Select(World.FindEntity(knob));

    const auto checkSelected = [&]
    {
        REQUIRE(Selected.GetEntity());
        CHECK(Selected.GetEntity() == World.FindEntity(knob));
    };

    REQUIRE(Editor.Unpack(instance));
    REQUIRE(History.Commit());
    CHECK_FALSE(World.FindEntity(knob).Has<InstancedComponent>());
    checkSelected();

    REQUIRE(Editor.MakeInstance(instance, crate));
    REQUIRE(History.Commit());
    CHECK(World.FindEntity(knob).Has<InstancedComponent>());
    checkSelected();

    for (int step = 0; step < 2; ++step)
    {
        REQUIRE(History.Undo());
        checkSelected();
    }

    for (int step = 0; step < 2; ++step)
    {
        REQUIRE(History.Redo());
        checkSelected();
    }
}

TEST_CASE_METHOD(Fixture, "The scene's settings are part of a step", "[scene editor]")
{
    Change([&](SceneSettings& settings) { settings.Environment.Exposure = 2.0f; });
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(World.GetSettings().Environment.Exposure == SceneEnvironment{}.Exposure);

    REQUIRE(History.Redo());
    CHECK(World.GetSettings().Environment.Exposure == 2.0f);
}

TEST_CASE_METHOD(Fixture, "Undo and redo write to the scene without recording", "[scene editor]")
{
    const Entity entity = World.CreateEntity("Thing");

    Editor.Edit<TransformComponent>(entity, [&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    Change([&](SceneSettings& settings) { settings.Environment.Exposure = 2.0f; });
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK_FALSE(History.Commit());

    REQUIRE(History.Redo());
    CHECK_FALSE(History.Commit());

    // So undo is still the one step, and nothing was cut off
    CHECK(History.CanUndo());
    CHECK_FALSE(History.CanRedo());
}

TEST_CASE_METHOD(Fixture, "What was selected when an entity was made or deleted is selected again by undo, unless something is", "[scene editor]")
{
    const Entity entity = World.CreateEntity("Thing");
    const Entity other = World.CreateEntity("Other");
    const EntityID id = IdOf(entity);

    Selected.Select(entity);
    Editor.Destroy(entity);
    REQUIRE(History.Commit());
    CHECK(Selected.IsEmpty());

    SECTION("Nothing is")
    {
        REQUIRE(History.Undo());
        REQUIRE(Selected.GetEntity());
        CHECK(IdOf(Selected.GetEntity()) == id);
    }

    SECTION("Another entity is")
    {
        Selected.Select(other);
        REQUIRE(History.Undo());
        CHECK(Selected.GetEntity() == other);
    }

    SECTION("An asset is")
    {
        const AssetID asset = Assets.Database().Find<Material>("thing.mat");
        Selected.Select(asset);
        REQUIRE(History.Undo());
        CHECK(Selected.GetAsset() == asset);
        CHECK_FALSE(Selected.GetEntity());
    }

    SECTION("What was selected before something was made")
    {
        Selected.Select(other);
        const ConstEntity made = Editor.Create("Made", World.GetRoot());
        Selected.Select(made);
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        CHECK(Selected.GetEntity() == other);
    }
}

TEST_CASE_METHOD(Fixture, "A field changed on a copy and written back is one step of one component", "[scene editor]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    lamp.Emplace<LightComponent>(LightComponent{ .Intensity = 2.0f });

    const TypeInfo& light = TypeOf<LightComponent>();

    // What the Inspector does for a frame that changes nothing, and for one that does
    CHECK_FALSE(Editor.Edit(lamp, light, [](MutAnyPtr) {}));
    CHECK_FALSE(History.Commit());

    REQUIRE(Editor.Edit(lamp, light, [](MutAnyPtr component) { component.As<LightComponent>().Intensity = 6.0f; }));
    REQUIRE(History.Commit());
    CHECK(lamp.Get<LightComponent>().Intensity == 6.0f);

    REQUIRE(History.Undo());
    CHECK(lamp.Get<LightComponent>().Intensity == 2.0f);
    CHECK_FALSE(History.CanUndo());
}

TEST_CASE_METHOD(Fixture, "Pasting a component's values is one step, and the same values are none", "[scene editor]")
{
    const Entity source = World.CreateEntity("Source");
    source.Emplace<LightComponent>(LightComponent{ .Intensity = 9.0f });
    const Entity target = World.CreateEntity("Target");
    target.Emplace<LightComponent>(LightComponent{ .Intensity = 2.0f });
    target.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(3.0f, 0.0f, 0.0f); });

    const std::string text = component_values::Write(TypeOf<LightComponent>(), source, Assets.Database());

    Editor.Put(target, component_values::Read(text, World, Assets), "Paste Values");
    REQUIRE(History.Commit());
    CHECK(target.Get<LightComponent>().Intensity == 9.0f);

    // Only the pasted component is in it
    REQUIRE(History.Undo());
    CHECK(target.Get<LightComponent>().Intensity == 2.0f);
    CHECK(target.Get<TransformComponent>().Position == glm::vec3(3.0f, 0.0f, 0.0f));
    CHECK_FALSE(History.CanUndo());

    REQUIRE(History.Redo());

    Editor.Put(target, component_values::Read(text, World, Assets), "Paste Values");
    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "An assigned asset is undone", "[scene editor]")
{
    const Entity thing = World.CreateEntity("Thing");
    thing.Emplace(TypeOf<MeshRendererComponent>());

    const FieldInfo* spawn = FindSpawnField(Assets.Types(), TypeOf<Mesh>());
    REQUIRE(spawn);
    const TypePlugins plugins = crimson::editor::MakeTypePlugins();
    AssignAsset(plugins, *spawn, thing, Assets.Database().Find<Mesh>("triangle.obj"), Editor, AssetEdits);
    History.Clear();

    const MaterialID material = Assets.Database().Find<Material>("thing.mat");
    const FieldInfo* drop = FindDropField(Assets.Types(), thing, TypeOf<Material>());
    REQUIRE(drop);

    const std::string before = Capture();

    AssignAsset(plugins, *drop, thing, material, Editor, AssetEdits);
    REQUIRE(History.Commit());

    const auto& component = thing.Get<MeshRendererComponent>();
    REQUIRE(component.MaterialAssets.size() == 1);
    CHECK(component.MaterialAssets[0] == material);

    REQUIRE(History.Undo());
    CHECK(Capture() == before);

    // What the field named is empty again
    CHECK(component.MaterialAssets == std::vector<MaterialID>(1));
}

TEST_CASE_METHOD(Fixture, "Changing the main camera is a step", "[scene editor]")
{
    const Entity camera = World.CreateEntity("Camera");
    camera.Emplace<CameraComponent>();

    Change([&](SceneSettings& settings) { settings.MainCamera = CameraID(IdOf(camera)); });
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK_FALSE(World.GetSettings().MainCamera);

    REQUIRE(History.Redo());
    CHECK(World.GetSettings().MainCamera == IdOf(camera));
}

TEST_CASE_METHOD(Fixture, "A deleted main camera comes back as the main camera", "[scene editor]")
{
    const Entity camera = World.CreateEntity("Camera");
    camera.Emplace<CameraComponent>();
    World.SetSettings({ .MainCamera = CameraID(IdOf(camera)) });

    Editor.Destroy(camera);
    REQUIRE(History.Commit());

    // The reference stays, and the scene falls back meanwhile
    CHECK(World.GetSettings().MainCamera);
    CHECK_FALSE(FindMainCamera(World, World.GetSettings().MainCamera));

    REQUIRE(History.Undo());

    const Entity restored = FindMainCamera(World, World.GetSettings().MainCamera);
    REQUIRE(restored);
    CHECK(IdOf(restored) == World.GetSettings().MainCamera);
    CHECK(restored.Has<CameraComponent>());
}

TEST_CASE_METHOD(Fixture, "A step is a change of the scene's document, which is unsaved until undo goes back to where it was saved", "[scene editor]")
{
    const std::optional<SceneAsset> fresh = scene_files::New(Assets);
    REQUIRE(fresh);

    const SceneID id = Assets.Create<SceneAsset>("level.scene", *fresh);
    REQUIRE(id);

    World.Open(Assets.Get(id), Assets, id);
    Editor.SetDocument(id);
    History.MarkSaved(id);

    const Entity lamp = World.GetEntity(UnderRoot(World)[0]);

    SECTION("Nothing changed leaves it as it is")
    {
        Editor.Edit<TransformComponent>(lamp, [](TransformComponent&) {});
        CHECK_FALSE(History.Commit());
        CHECK_FALSE(History.IsUnsaved(id));
    }

    SECTION("A change makes it unsaved, and undo and redo follow where it was saved")
    {
        Editor.Edit<TransformComponent>(lamp, [&](TransformComponent& c) { c.Position = glm::vec3(4.0f, 0.0f, 0.0f); });
        REQUIRE(History.Commit());
        CHECK(History.IsUnsaved(id));

        REQUIRE(History.Undo());
        CHECK_FALSE(History.IsUnsaved(id));

        REQUIRE(History.Redo());
        CHECK(History.IsUnsaved(id));
    }

    SECTION("A change to the settings does too")
    {
        Change([&](SceneSettings& settings) { settings.Environment.Exposure = 7.0f; });
        REQUIRE(History.Commit());
        CHECK(History.IsUnsaved(id));
    }

    // What the scene is open from is as its file says until it is saved
    CHECK(Assets.WriteAsset<SceneAsset>(Assets.Get(id)) == Assets.WriteAsset<SceneAsset>(*fresh));
}

TEST_CASE("The scene is changed through its editor, which gives entities that can only be read", "[scene editor]")
{
    STATIC_REQUIRE(std::same_as<decltype(std::declval<SceneEditor&>().Create({}, {})), ConstEntity>);
    STATIC_REQUIRE(std::same_as<decltype(std::declval<SceneEditor&>().CreateInstance({}, {})), ConstEntity>);
    STATIC_REQUIRE(std::same_as<decltype(std::declval<SceneEditor&>().Duplicate({})), std::vector<ConstEntity>>);
    STATIC_REQUIRE(std::same_as<decltype(std::declval<SceneEditor&>().Paste({}, {}, 0)), std::vector<ConstEntity>>);
    STATIC_REQUIRE(std::same_as<decltype(std::declval<const Selection&>().GetEntity()), ConstEntity>);
}

TEST_CASE_METHOD(Fixture, "Writes to two components in turn keep one change each", "[scene editor]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    lamp.Emplace<LightComponent>(LightComponent{ .Intensity = 2.0f });
    const std::string before = Capture();

    for (int i = 1; i <= 3; ++i)
    {
        Editor.Edit<TransformComponent>(lamp, [&](TransformComponent& c) { c.Position.x = static_cast<float>(i); });
        Editor.Edit<LightComponent>(lamp, [&](LightComponent& c) { c.Intensity = 10.0f + static_cast<float>(i); });
    }

    REQUIRE(History.Commit());
    REQUIRE(History.Undo());
    CHECK(Capture() == before);
    CHECK_FALSE(History.CanUndo());

    REQUIRE(History.Redo());
    CHECK(lamp.Get<TransformComponent>().Position.x == 3.0f);
    CHECK(lamp.Get<LightComponent>().Intensity == 13.0f);
}

TEST_CASE_METHOD(Fixture, "An edit isn't merged across a move, so undo and redo go through both", "[scene editor]")
{
    const Entity home = World.CreateEntity("Home");
    home.Patch<TransformComponent>([](TransformComponent& c) { c.Position.x = 10.0f; });
    const Entity moved = World.CreateEntity("Moved");
    const std::string before = Capture();

    Editor.Edit<TransformComponent>(moved, [](TransformComponent& c) { c.Position.x = 1.0f; });
    REQUIRE(Editor.Place(moved, home, 0));
    Editor.Edit<TransformComponent>(moved, [](TransformComponent& c) { c.Position.x += 5.0f; });
    REQUIRE(Editor.Place(moved, World.GetRoot(), 0));
    REQUIRE(History.Commit());
    const std::string after = Capture();

    REQUIRE(History.Undo());
    CHECK(Capture() == before);

    REQUIRE(History.Redo());
    CHECK(Capture() == after);
}

TEST_CASE_METHOD(Fixture, "An entity or a parent that is gone makes an edit do nothing", "[scene editor]")
{
    const Entity gone = World.CreateEntity("Gone");
    const Entity kept = World.CreateEntity("Kept");
    const std::string text = scene_fragments::Write(std::vector<ConstEntity>{ kept }, Assets);
    REQUIRE_FALSE(text.empty());

    World.DestroyEntity(gone);
    const std::string before = Capture();

    CHECK_FALSE(Editor.Edit<TransformComponent>(gone, [](TransformComponent& c) { c.Position.x = 1.0f; }));
    Editor.Put(gone, AnyValue::Of(LightComponent{}));
    Editor.Remove(gone, TypeOf<NameComponent>());
    Editor.Destroy(gone);
    CHECK_FALSE(Editor.Place(gone, kept, 0));

    CHECK_FALSE(Editor.Create("New", gone));
    CHECK_FALSE(Editor.CreateInstance(Assets.Database().Find<SceneAsset>("crate.scene"), gone));
    CHECK(Editor.Paste(text, gone, 0).empty());

    // It isn't taken for no parent, which would put it at the top
    CHECK_FALSE(Editor.Place(kept, gone, 0));

    CHECK(Capture() == before);
    CHECK_FALSE(History.Commit());

    // Nor does an entity that has no such component get one by an edit
    CHECK_FALSE(Editor.Edit<LightComponent>(kept, [](LightComponent& c) { c.Intensity = 1.0f; }));
    CHECK_FALSE(kept.Has<LightComponent>());
}

TEST_CASE_METHOD(Fixture, "A step is called what was done, or what the call says", "[scene editor]")
{
    const Entity thing = World.CreateEntity("Thing");
    const Entity other = World.CreateEntity("Other");

    const auto name = [&]
    {
        REQUIRE(History.Commit());
        return std::string(History.UndoLabel());
    };

    Editor.Put(thing, AnyValue::Of(LightComponent{}));
    CHECK(name() == "Add Light");

    Editor.Edit<LightComponent>(thing, [](LightComponent& c) { c.Intensity = 9.0f; });
    CHECK(name() == "Edit Light");

    Editor.Edit<TransformComponent>(thing, [](TransformComponent& c) { c.Position.x = 9.0f; }, "Move");
    CHECK(name() == "Move");

    Editor.Remove(thing, TypeOf<LightComponent>());
    CHECK(name() == "Remove Light");

    REQUIRE(Editor.Place(thing, other, 0));
    CHECK(name() == "Reparent");

    const ConstEntity created = Editor.Create("Lamp", other);
    Editor.Put(created, AnyValue::Of(LightComponent{}));
    CHECK(name() == "Create Lamp");

    REQUIRE(Editor.Place(created, other, 0));
    CHECK(name() == "Reorder");

    Editor.Destroy(created);
    CHECK(name() == "Delete");

    Change([](SceneSettings& settings) { settings.Environment.Exposure = 3.0f; });
    CHECK(name() == "Edit Scene Settings");
}

TEST_CASE_METHOD(Fixture, "What an edit makes an entity refer to is loaded", "[scene editor]")
{
    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, Temp.Path());
    AssetManager& fresh = runtime.Assets();
    SceneEditor editor{ World, &History, fresh, Selected };

    const MeshID mesh = fresh.Database().Find<Mesh>("triangle.obj");
    REQUIRE(mesh);
    REQUIRE_FALSE(fresh.Find(mesh));

    editor.Put(World.CreateEntity("Thing"), AnyValue::Of(MeshRendererComponent{ .MeshAsset = mesh }));
    CHECK(fresh.Find(mesh));
}

TEST_CASE_METHOD(Fixture, "Without a history a scene is edited the same, and nothing is recorded", "[scene editor]")
{
    SceneEditor editor{ World, nullptr, Assets, Selected };

    const ConstEntity lamp = editor.Create("Lamp", World.GetRoot());
    REQUIRE(lamp);
    editor.Put(lamp, AnyValue::Of(LightComponent{}));
    CHECK(editor.Edit<LightComponent>(lamp, [](LightComponent& light) { light.Intensity = 5.0f; }));

    const ConstEntity crate = editor.CreateInstance(Assets.Database().Find<SceneAsset>("crate.scene"), World.GetRoot());
    REQUIRE(crate);
    CHECK(editor.Place(lamp, World.GetRoot(), 1));
    CHECK(editor.Unpack(crate));

    editor.Destroy(crate);
    CHECK(World.GetRoot().Get<RelationshipComponent>().Children.size() == 1);

    CHECK_FALSE(History.Commit());
}
