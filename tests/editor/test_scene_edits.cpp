#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <utility>
#include <vector>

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
#include <crimson/types/type_builder.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson/editor/component_edits.hpp>
#include <crimson/editor/edit_history.hpp>
#include <crimson/editor/inspector/type_plugin.hpp>
#include <crimson/editor/scene_edits.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "support/asset_loading.hpp"
#include "support/scene_files.hpp"
#include "support/script_types.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::editor::AssignAsset;
using crimson::editor::EditHistory;
using crimson::editor::FindDropField;
using crimson::editor::FindSpawnField;
using crimson::editor::SceneEdits;
using crimson::editor::TypePlugins;
using crimson::tests::LoadAll;
using crimson::tests::RegisterScriptComponent;
using crimson::tests::ScriptValue;
using crimson::tests::SetScriptValue;
using crimson::tests::TempFolder;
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
        ProjectRuntime Runtime{ GetEngineResources(), Temp.Path() };
        AssetManager& Assets = Runtime.Assets();
        Scene World; // before the edits, which stop listening to it when they go
        SceneEdits Edits{ Assets };
        EditHistory History;

        Fixture()
        {
            LoadAll(Assets);
            Edits.SetScene(World, {});
            History.AddSource(Edits);
        }

        // What the scene would save as
        std::string Capture() { return WrittenScene(Assets, World); }

        Entity Child(Entity parent, size_t index) { return World.GetEntity(parent.Get<RelationshipComponent>().Children.at(index)); }

        static EntityID IdOf(Entity entity) { return entity.Get<IdComponent>().Id; }

        // What a test sets up is not a step of what it tests
        void Settle() { History.Clear(); }
    };
}

TEST_CASE_METHOD(Fixture, "A change to an entity is undone and redone", "[scene edits]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    lamp.Emplace<LightComponent>();
    const Entity other = World.CreateEntity("Other");
    Settle();

    const std::string before = Capture();

    lamp.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); });
    lamp.Patch<LightComponent>([&](LightComponent& c) { c.Intensity = 5.0f; });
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

TEST_CASE_METHOD(Fixture, "Undo puts back the component that was patched, and nothing the engine worked out", "[scene edits]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    const Entity bulb = World.CreateEntity("Bulb", lamp);
    Settle();

    lamp.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); });

    // The child's world transform is worked out without telling the history, so it isn't part of the step
    World.UpdateWorldTransforms();
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(lamp.Get<TransformComponent>().Position == glm::vec3(0.0f));
    CHECK(glm::vec3(bulb.Get<TransformComponent>().World[3]) == glm::vec3(1.0f, 2.0f, 3.0f));

    REQUIRE(History.Redo());
    CHECK(lamp.Get<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));
    CHECK(glm::vec3(bulb.Get<TransformComponent>().World[3]) == glm::vec3(1.0f, 2.0f, 3.0f));
}

TEST_CASE_METHOD(Fixture, "Nothing changed is no step", "[scene edits]")
{
    const Entity entity = World.CreateEntity("Thing");
    Settle();

    // Written with what they have
    entity.Patch<TransformComponent>([](TransformComponent&) {});
    World.PatchSettings([](SceneSettings&) {});
    CHECK_FALSE(History.Commit());
    CHECK_FALSE(History.CanUndo());
}

TEST_CASE_METHOD(Fixture, "A component patched and changed back in a step makes no step", "[scene edits]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    lamp.Emplace<LightComponent>(LightComponent{ .Intensity = 2.0f });
    Settle();

    lamp.Patch<LightComponent>([&](LightComponent& c) { c.Intensity = 8.0f; });
    lamp.Patch<LightComponent>([&](LightComponent& c) { c.Intensity = 2.0f; });
    CHECK_FALSE(History.Commit());

    // The same for a drag that comes back to where it started, which the history doesn't keep either
    const Entity moved = World.CreateEntity("Moved");
    const Entity target = World.CreateEntity("Target");
    Settle();

    World.SetParent(moved, target);
    World.Move(moved, {}, 1);
    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "A component of a runtime type, or one with a list, is undone through a copy of it", "[scene edits]")
{
    const TypeInfo* health = RegisterScriptComponent(Runtime.Types(), "health", "Health", { { "max", "Max", int32_t{ 3 } } });
    REQUIRE(health);

    const Entity guard = World.CreateEntity("Guard");
    guard.Emplace(*health);
    guard.Emplace(TypeOf<MeshRendererComponent>());
    Settle();

    SetScriptValue<int32_t>(guard, *health, "max", 10);
    guard.Patch<MeshRendererComponent>([&](MeshRendererComponent& c) { c.MaterialAssets.resize(2); });
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(ScriptValue<int32_t>(guard, *health, "max") == 3);
    CHECK(guard.Get<MeshRendererComponent>().MaterialAssets.empty());

    REQUIRE(History.Redo());
    CHECK(ScriptValue<int32_t>(guard, *health, "max") == 10);
    CHECK(guard.Get<MeshRendererComponent>().MaterialAssets.size() == 2);
}

TEST_CASE_METHOD(Fixture, "Values inside a script component's own struct and list are undone with it", "[scene edits]")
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
    Settle();

    const AnyValue before = AnyValue::CopyOf(board.Find(*quest));

    board.Patch(*quest, [&](MutAnyPtr component)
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

TEST_CASE_METHOD(Fixture, "A deleted entity comes back with what was under it", "[scene edits]")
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
    Settle();

    const EntityID parentId = IdOf(parent);
    const EntityID guardId = IdOf(guard);
    const std::string before = Capture();

    World.DestroyEntity(parent);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Capture() == before);

    // In its place, with its ids and components
    const Entity restored = World.GetEntity(World.GetRoots()[1]);
    CHECK(IdOf(restored) == parentId);
    CHECK(Child(restored, 0).Get<LightComponent>().Type == LightType::Spot);
    CHECK(IdOf(Child(restored, 1)) == guardId);
    CHECK(ScriptValue<int32_t>(Child(restored, 1), *health, "max") == 10);

    REQUIRE(History.Redo());
    CHECK_FALSE(World.FindEntity(parentId));
    CHECK_FALSE(World.FindEntity(guardId));
    CHECK(World.GetRoots().size() == 2);
}

TEST_CASE_METHOD(Fixture, "A created entity goes on undo and comes back on redo", "[scene edits]")
{
    const Entity parent = World.CreateEntity("Parent");
    Settle();

    const Entity created = World.CreateEntity("New", parent);
    created.Emplace<LightComponent>();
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

TEST_CASE_METHOD(Fixture, "An entity made and patched in a step is one created entity, which comes back as patched", "[scene edits]")
{
    Settle();

    const Entity created = World.CreateEntity("New");
    created.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(5.0f, 0.0f, 0.0f); });
    REQUIRE(History.Commit());

    const EntityID id = IdOf(created);

    REQUIRE(History.Undo());
    CHECK_FALSE(World.FindEntity(id));
    CHECK(World.GetRoots().empty());

    REQUIRE(History.Redo());
    REQUIRE(World.FindEntity(id));
    CHECK(World.FindEntity(id).Get<TransformComponent>().Position == glm::vec3(5.0f, 0.0f, 0.0f));
}

TEST_CASE_METHOD(Fixture, "An entity made and deleted in a step records nothing", "[scene edits]")
{
    const Entity existing = World.CreateEntity("Existing");
    Settle();

    const Entity created = World.CreateEntity("Short-lived", existing);
    const Entity child = World.CreateEntity("Child", created);
    child.Emplace<LightComponent>();
    World.DestroyEntity(created);

    CHECK_FALSE(History.Commit());
    CHECK(existing.Get<RelationshipComponent>().Children.empty());
}

TEST_CASE_METHOD(Fixture, "An entity patched and then deleted in a step comes back as it was before the patch, with its children", "[scene edits]")
{
    const Entity parent = World.CreateEntity("Parent");
    parent.Emplace<LightComponent>(LightComponent{ .Intensity = 2.0f });
    const Entity child = World.CreateEntity("Child", parent);
    child.Emplace<LightComponent>(LightComponent{ .Intensity = 4.0f });
    Settle();

    const std::string before = Capture();
    const EntityID parentId = IdOf(parent);

    child.Patch<LightComponent>([&](LightComponent& c) { c.Intensity = 40.0f; });
    parent.Patch<LightComponent>([&](LightComponent& c) { c.Intensity = 20.0f; });
    parent.Patch<NameComponent>([&](NameComponent& c) { c.Name = "Renamed"; });
    World.DestroyEntity(parent);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Capture() == before);

    const Entity restored = World.FindEntity(parentId);
    REQUIRE(restored);
    CHECK(restored.Get<LightComponent>().Intensity == 2.0f);
    CHECK(Child(restored, 0).Get<LightComponent>().Intensity == 4.0f);
}

TEST_CASE_METHOD(Fixture, "An entity moved under one that is deleted in the same step comes back where it was", "[scene edits]")
{
    const Entity home = World.CreateEntity("Home");
    const Entity moved = World.CreateEntity("Moved", home);
    moved.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    const Entity kid = World.CreateEntity("Kid", moved);
    World.CreateEntity("Sibling", home);
    const Entity doomed = World.CreateEntity("Doomed");
    doomed.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(5.0f, 0.0f, 0.0f); });
    Settle();

    const std::string before = Capture();
    const EntityID movedId = IdOf(moved);

    REQUIRE(World.SetParent(moved, doomed));

    SECTION("Deleted along with it")
    {
        World.DestroyEntity(doomed);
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
        World.DestroyEntity(home);
        World.DestroyEntity(doomed);
        REQUIRE(History.Commit());
        REQUIRE(World.GetRoots().empty());

        REQUIRE(History.Undo());
        CHECK(Capture() == before);

        REQUIRE(History.Redo());
        CHECK(World.GetRoots().empty());
    }

    SECTION("A child of it moved out before")
    {
        REQUIRE(World.SetParent(kid, {}));
        World.DestroyEntity(doomed);
        REQUIRE(History.Commit());
        const std::string after = Capture();

        REQUIRE(History.Undo());
        CHECK(Capture() == before);

        REQUIRE(History.Redo());
        CHECK(Capture() == after);
        CHECK(World.GetRoots().size() == 2);
    }
}

TEST_CASE_METHOD(Fixture, "An entity moved under one made in the same step and deleted with it comes back where it was", "[scene edits]")
{
    const Entity home = World.CreateEntity("Home");
    World.CreateEntity("First", home);
    const Entity moved = World.CreateEntity("Moved", home);
    moved.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    World.CreateEntity("Kid", moved);
    Settle();

    const std::string before = Capture();
    const EntityID movedId = IdOf(moved);

    // Under two made in the step, so neither the one deleted nor its parent is from before it
    const Entity made = World.CreateEntity("Made");
    made.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(5.0f, 0.0f, 0.0f); });
    const Entity inner = World.CreateEntity("Inner", made);
    REQUIRE(World.SetParent(moved, inner));
    World.DestroyEntity(made);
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

TEST_CASE_METHOD(Fixture, "A reparented entity goes back where it was", "[scene edits]")
{
    const Entity first = World.CreateEntity("First");
    first.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(10.0f, 0.0f, 0.0f); });
    const Entity moved = World.CreateEntity("Moved");
    moved.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    World.CreateEntity("Last");
    Settle();

    const std::string before = Capture();

    World.SetParent(moved, first);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Capture() == before);
    CHECK(World.GetRoots()[1] == moved.GetRaw());
    CHECK(moved.Get<TransformComponent>().Position == glm::vec3(1.0f, 0.0f, 0.0f));

    REQUIRE(History.Redo());
    CHECK(moved.Get<RelationshipComponent>().Parent == first.GetRaw());
}

TEST_CASE_METHOD(Fixture, "An entity moved to another parent and index is one step, which undo and redo put back as a whole", "[scene edits]")
{
    const Entity first = World.CreateEntity("First");
    first.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(10.0f, 0.0f, 0.0f); });
    const Entity second = World.CreateEntity("Second");
    const Entity a = World.CreateEntity("A", second);
    const Entity b = World.CreateEntity("B", second);
    const Entity moved = World.CreateEntity("Moved", first);
    moved.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    const Entity last = World.CreateEntity("Last", first);
    Settle();

    const std::string before = Capture();

    REQUIRE(World.Move(moved, second, 1));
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

TEST_CASE_METHOD(Fixture, "Moving and reparenting an entity gives back the exact local transform each time", "[scene edits]")
{
    const Entity first = World.CreateEntity("First");
    first.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(10.0f, 3.0f, 0.0f); c.Scale = glm::vec3(2.0f); });
    const Entity moved = World.CreateEntity("Moved");
    moved.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 2.0f, 3.0f); c.RotationDegrees = glm::vec3(0.0f, 33.0f, 0.0f); });
    Settle();

    const glm::vec3 position = moved.Get<TransformComponent>().Position;
    const glm::vec3 rotation = moved.Get<TransformComponent>().RotationDegrees;
    const glm::vec3 scale = moved.Get<TransformComponent>().Scale;

    World.SetParent(moved, first);
    moved.Patch<TransformComponent>([&](TransformComponent& c) { c.Position.x += 1.0f; });
    REQUIRE(History.Commit());

    const glm::vec3 reparented = moved.Get<TransformComponent>().Position;

    for (int round = 0; round < 3; ++round)
    {
        REQUIRE(History.Undo());
        CHECK(moved.Get<TransformComponent>().Position == position);
        CHECK(moved.Get<TransformComponent>().RotationDegrees == rotation);
        CHECK(moved.Get<TransformComponent>().Scale == scale);
        CHECK(moved.Get<RelationshipComponent>().Parent == static_cast<entt::entity>(entt::null));

        REQUIRE(History.Redo());
        CHECK(moved.Get<TransformComponent>().Position == reparented);
        CHECK(moved.Get<RelationshipComponent>().Parent == first.GetRaw());
    }
}

TEST_CASE_METHOD(Fixture, "Adding and removing a component is undone", "[scene edits]")
{
    const Entity entity = World.CreateEntity("Thing");
    Settle();

    SECTION("Added")
    {
        entity.Emplace<LightComponent>();
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        CHECK_FALSE(entity.Has<LightComponent>());
    }

    SECTION("Removed, it comes back with its values")
    {
        entity.Emplace<LightComponent>(LightComponent{ .Intensity = 7.0f });
        Settle();

        entity.Remove<LightComponent>();
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        REQUIRE(entity.Has<LightComponent>());
        CHECK(entity.Get<LightComponent>().Intensity == 7.0f);
    }
}

TEST_CASE_METHOD(Fixture, "A rename and the header's switch are changes of components, which undo takes back", "[scene edits]")
{
    const Entity named = World.CreateEntity("Guard");
    const Entity unnamed = World.CreateEntity("Scout");
    unnamed.Remove<NameComponent>();
    Settle();

    SECTION("A rename")
    {
        named.Patch<NameComponent>([&](NameComponent& c) { c.Name = "Captain"; });
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        CHECK(named.Get<NameComponent>().Name == "Guard");

        REQUIRE(History.Redo());
        CHECK(named.Get<NameComponent>().Name == "Captain");
    }

    SECTION("Naming an entity that had no name undoes to none")
    {
        unnamed.Emplace<NameComponent>("Scout");
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        CHECK_FALSE(unnamed.Has<NameComponent>());

        REQUIRE(History.Redo());
        CHECK(unnamed.Get<NameComponent>().Name == "Scout");
    }

    SECTION("Switching it off undoes to no tag")
    {
        named.Emplace<InactiveComponent>();
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        CHECK_FALSE(named.Has<InactiveComponent>());

        REQUIRE(History.Redo());
        CHECK(named.Has<InactiveComponent>());

        // And on again
        Settle();
        named.Remove<InactiveComponent>();
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        CHECK(named.Has<InactiveComponent>());
    }
}

TEST_CASE_METHOD(Fixture, "Where an entity is among its siblings is undone", "[scene edits]")
{
    const Entity parent = World.CreateEntity("Parent");
    const Entity a = World.CreateEntity("A", parent);
    const Entity b = World.CreateEntity("B", parent);
    const Entity c = World.CreateEntity("C", parent);
    Settle();

    World.SetSiblingIndex(a, 2);
    REQUIRE(History.Commit());
    CHECK(parent.Get<RelationshipComponent>().Children == std::vector{ b.GetRaw(), c.GetRaw(), a.GetRaw() });

    REQUIRE(History.Undo());
    CHECK(parent.Get<RelationshipComponent>().Children == std::vector{ a.GetRaw(), b.GetRaw(), c.GetRaw() });

    REQUIRE(History.Redo());
    CHECK(parent.Get<RelationshipComponent>().Children == std::vector{ b.GetRaw(), c.GetRaw(), a.GetRaw() });
}

TEST_CASE_METHOD(Fixture, "A deleted instance comes back with its scene's entities", "[scene edits]")
{
    const Entity instance = CreateSceneInstance(Assets.Database().Find<SceneAsset>("crate.scene"), World, {}, Assets.Types(), Assets, {});
    REQUIRE(instance);
    Settle();

    World.DestroyEntity(instance);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    REQUIRE(World.GetRoots().size() == 1);

    const Entity restored = World.GetEntity(World.GetRoots()[0]);
    CHECK(restored.Has<SceneInstanceComponent>());
    CHECK(Child(restored, 0).Has<InstancedComponent>());
    CHECK(Child(Child(restored, 0), 0).Get<NameComponent>().Name == "Knob");
}

TEST_CASE_METHOD(Fixture, "Expanding an instance records nothing, and what an undo shows of it comes from the expansion", "[scene edits]")
{
    const SceneID crate = Assets.Database().Find<SceneAsset>("crate.scene");
    const Entity instance = CreateSceneInstance(crate, World, {}, Assets.Types(), Assets, {});
    REQUIRE(instance);
    Settle();

    // Emptied and expanded again, as when what the instance shows was imported again
    EmptySceneInstance(instance, World);
    ExpandSceneInstances(World, Assets, {});
    CHECK_FALSE(History.Commit());

    // Created with its content, and undone with it
    const Entity second = CreateSceneInstance(crate, World, {}, Assets.Types(), Assets, {});
    REQUIRE(second);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(World.GetRoots().size() == 1);

    REQUIRE(History.Redo());
    REQUIRE(World.GetRoots().size() == 2);
    CHECK(Child(World.GetEntity(World.GetRoots()[1]), 0).Has<InstancedComponent>());
}

TEST_CASE_METHOD(Fixture, "The scene's settings are part of a step", "[scene edits]")
{
    World.PatchSettings([&](SceneSettings& settings) { settings.PostProcessing.Exposure = 2.0f; });
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(World.GetSettings().PostProcessing.Exposure == PostProcessSettings{}.Exposure);

    REQUIRE(History.Redo());
    CHECK(World.GetSettings().PostProcessing.Exposure == 2.0f);
}

TEST_CASE_METHOD(Fixture, "Undo and redo write to the scene without recording", "[scene edits]")
{
    const Entity entity = World.CreateEntity("Thing");
    Settle();

    entity.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    World.PatchSettings([&](SceneSettings& settings) { settings.PostProcessing.Exposure = 2.0f; });
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK_FALSE(History.Commit());

    REQUIRE(History.Redo());
    CHECK_FALSE(History.Commit());

    // So undo is still the one step, and nothing was cut off
    CHECK(History.CanUndo());
    CHECK_FALSE(History.CanRedo());
}

TEST_CASE_METHOD(Fixture, "The selection before a step comes back with its undo, once", "[scene edits]")
{
    const Entity entity = World.CreateEntity("Thing");
    const Entity selected = World.CreateEntity("Selected");
    const Entity later = World.CreateEntity("Later");
    Settle();

    Edits.RecordSelection(IdOf(selected));
    entity.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });

    // What is selected after the edit began isn't what undo selects
    Edits.RecordSelection(IdOf(later));
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Edits.TakeRestoredSelection() == IdOf(selected));
    CHECK_FALSE(Edits.TakeRestoredSelection());
}

TEST_CASE_METHOD(Fixture, "Writes to a scene that isn't the edits' any more record nothing", "[scene edits]")
{
    const Entity entity = World.CreateEntity("Thing");
    Settle();

    Scene other;
    Edits.SetScene(other, {});

    entity.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    World.CreateEntity("Another");
    CHECK_FALSE(History.Commit());

    // The new one is what is listened to
    other.CreateEntity("Here");
    CHECK(History.Commit());
}

TEST_CASE_METHOD(Fixture, "A field changed on a copy and written back is one step of one component", "[scene edits]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    lamp.Emplace<LightComponent>(LightComponent{ .Intensity = 2.0f });
    Settle();

    const TypeInfo& light = TypeOf<LightComponent>();

    // What the Inspector does for a frame that changes nothing, and for one that does
    CHECK_FALSE(PatchIfChanged(lamp, light, [](MutAnyPtr) {}));
    CHECK_FALSE(History.Commit());

    REQUIRE(PatchIfChanged(lamp, light, [](MutAnyPtr component) { component.As<LightComponent>().Intensity = 6.0f; }));
    REQUIRE(History.Commit());
    CHECK(lamp.Get<LightComponent>().Intensity == 6.0f);

    REQUIRE(History.Undo());
    CHECK(lamp.Get<LightComponent>().Intensity == 2.0f);
    CHECK_FALSE(History.CanUndo());
}

TEST_CASE_METHOD(Fixture, "Pasting a component's values is one step, and the same values are none", "[scene edits]")
{
    const Entity source = World.CreateEntity("Source");
    source.Emplace<LightComponent>(LightComponent{ .Intensity = 9.0f });
    const Entity target = World.CreateEntity("Target");
    target.Emplace<LightComponent>(LightComponent{ .Intensity = 2.0f });
    target.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(3.0f, 0.0f, 0.0f); });
    Settle();

    const std::string text = component_values::Write(TypeOf<LightComponent>(), source, Assets.Database());

    REQUIRE(component_values::Paste(text, target, World, Assets));
    REQUIRE(History.Commit());
    CHECK(target.Get<LightComponent>().Intensity == 9.0f);

    // Only the pasted component is in it
    REQUIRE(History.Undo());
    CHECK(target.Get<LightComponent>().Intensity == 2.0f);
    CHECK(target.Get<TransformComponent>().Position == glm::vec3(3.0f, 0.0f, 0.0f));
    CHECK_FALSE(History.CanUndo());

    REQUIRE(History.Redo());
    Settle();

    REQUIRE(component_values::Paste(text, target, World, Assets));
    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "An assigned asset is undone", "[scene edits]")
{
    const Entity thing = World.CreateEntity("Thing");
    thing.Emplace(TypeOf<MeshRendererComponent>());

    const FieldInfo* spawn = FindSpawnField(Assets.Types(), TypeOf<Mesh>());
    REQUIRE(spawn);
    const TypePlugins plugins = crimson::editor::MakeTypePlugins();
    AssignAsset(plugins, *spawn, thing, Assets.Database().Find<Mesh>("triangle.obj"), Assets);

    const MaterialID material = Assets.Database().Find<Material>("thing.mat");
    const FieldInfo* drop = FindDropField(Assets.Types(), thing, TypeOf<Material>());
    REQUIRE(drop);
    Settle();

    const std::string before = Capture();

    AssignAsset(plugins, *drop, thing, material, Assets);
    REQUIRE(History.Commit());

    const auto& component = thing.Get<MeshRendererComponent>();
    REQUIRE(component.MaterialAssets.size() == 1);
    CHECK(component.MaterialAssets[0] == material);

    REQUIRE(History.Undo());
    CHECK(Capture() == before);

    // What the field named is empty again
    CHECK(component.MaterialAssets == std::vector<MaterialID>(1));
}

TEST_CASE_METHOD(Fixture, "Changing the main camera is a step", "[scene edits]")
{
    const Entity camera = World.CreateEntity("Camera");
    camera.Emplace<CameraComponent>();
    Settle();

    World.PatchSettings([&](SceneSettings& settings) { settings.MainCamera = IdOf(camera); });
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK_FALSE(World.GetSettings().MainCamera);

    REQUIRE(History.Redo());
    CHECK(World.GetSettings().MainCamera == IdOf(camera));
}

TEST_CASE_METHOD(Fixture, "A deleted main camera comes back as the main camera", "[scene edits]")
{
    const Entity camera = World.CreateEntity("Camera");
    camera.Emplace<CameraComponent>();
    World.PatchSettings([&](SceneSettings& settings) { settings.MainCamera = IdOf(camera); });
    Settle();

    World.DestroyEntity(camera);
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

TEST_CASE_METHOD(Fixture, "A step is a change of the scene's document, which is unsaved until undo goes back to where it was saved", "[scene edits]")
{
    const std::optional<SceneAsset> fresh = scene_files::New(Assets);
    REQUIRE(fresh);

    const SceneID id = Assets.Create<SceneAsset>("level.scene", *fresh);
    REQUIRE(id);

    World.Open(Assets.Get(id), Assets, id);
    Edits.SetScene(World, id);
    History.MarkSaved(id);

    const Entity lamp = World.GetEntity(World.GetRoots()[0]);

    SECTION("Nothing changed leaves it as it is")
    {
        lamp.Patch<TransformComponent>([](TransformComponent&) {});
        CHECK_FALSE(History.Commit());
        CHECK_FALSE(History.IsUnsaved(id));
    }

    SECTION("A change makes it unsaved, and undo and redo follow where it was saved")
    {
        lamp.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(4.0f, 0.0f, 0.0f); });
        REQUIRE(History.Commit());
        CHECK(History.IsUnsaved(id));

        REQUIRE(History.Undo());
        CHECK_FALSE(History.IsUnsaved(id));

        REQUIRE(History.Redo());
        CHECK(History.IsUnsaved(id));
    }

    SECTION("A change to the settings does too")
    {
        World.PatchSettings([&](SceneSettings& settings) { settings.PostProcessing.Exposure = 7.0f; });
        REQUIRE(History.Commit());
        CHECK(History.IsUnsaved(id));
    }

    // What the scene is open from is as its file says until it is saved
    CHECK_FALSE(Assets.IsUnsaved(id));
}
