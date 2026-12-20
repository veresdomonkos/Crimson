#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/scene_asset.hpp>

#include <crimson/scene/scene_camera.hpp>
#include <crimson/types/type_builder.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson/editor/edit_history.hpp>
#include <crimson/editor/scene_edits.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "support/asset_loading.hpp"
#include "support/runtime_components.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::editor::EditHistory;
using crimson::editor::SceneEdits;
using crimson::tests::LoadAll;
using crimson::tests::TempFolder;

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
        Scene World;
        SceneEdits Edits{ Assets };
        EditHistory History;

        Fixture()
        {
            LoadAll(Assets);
            Edits.SetScene(World, {});
            History.AddSource(Edits);
        }

        // What the scene would save as
        std::string Capture() { return Assets.WriteAsset<Scene>(World); }

        Entity Child(Entity parent, size_t index) { return World.GetEntity(parent.Get<RelationshipComponent>().Children.at(index)); }

        static EntityID IdOf(Entity entity) { return entity.Get<IdComponent>().Id; }
    };
}

TEST_CASE_METHOD(Fixture, "A change to an entity is undone and redone", "[scene edits]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    lamp.Emplace<LightComponent>();
    const Entity other = World.CreateEntity("Other");

    const std::string before = Capture();

    Edits.Record(lamp);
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

TEST_CASE_METHOD(Fixture, "Nothing changed is no step", "[scene edits]")
{
    const Entity entity = World.CreateEntity("Thing");

    Edits.Record(entity);
    Edits.RecordSettings();
    CHECK_FALSE(History.Commit());
    CHECK_FALSE(History.CanUndo());
}

TEST_CASE_METHOD(Fixture, "A deleted entity comes back with what was under it", "[scene edits]")
{
    const TypeInfo* health = RegisterRuntimeComponent(Runtime.Types(), "health", "Health").Field("max", "Max", int32_t{ 3 }).Type();
    REQUIRE(health);

    World.CreateEntity("First");
    const Entity parent = World.CreateEntity("Parent");
    const Entity light = World.CreateEntity("Light", parent);
    light.Emplace<LightComponent>(LightComponent{ .Type = LightType::Spot, .Intensity = 3.0f });
    const Entity guard = World.CreateEntity("Guard", parent);
    guard.Emplace(*health);
    std::get<int32_t>(crimson::tests::RuntimeValues(*health, guard)[0]) = 10;
    World.CreateEntity("Last");

    const EntityID parentId = IdOf(parent);
    const EntityID guardId = IdOf(guard);
    const std::string before = Capture();

    Edits.RecordDestroy(parent);
    World.DestroyEntity(parent);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Capture() == before);

    // In its place, with its ids and components
    const Entity restored = World.GetEntity(World.GetRoots()[1]);
    CHECK(IdOf(restored) == parentId);
    CHECK(Child(restored, 0).Get<LightComponent>().Type == LightType::Spot);
    CHECK(IdOf(Child(restored, 1)) == guardId);
    CHECK(std::get<int32_t>(crimson::tests::RuntimeValues(*health, Child(restored, 1))[0]) == 10);

    REQUIRE(History.Redo());
    CHECK_FALSE(World.FindEntity(parentId));
    CHECK_FALSE(World.FindEntity(guardId));
    CHECK(World.GetRoots().size() == 2);
}

TEST_CASE_METHOD(Fixture, "A created entity goes on undo and comes back on redo", "[scene edits]")
{
    const Entity parent = World.CreateEntity("Parent");

    const Entity created = World.CreateEntity("New", parent);
    created.Emplace<LightComponent>();
    Edits.RecordCreated(created);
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

TEST_CASE_METHOD(Fixture, "A reparented entity goes back where it was", "[scene edits]")
{
    const Entity first = World.CreateEntity("First");
    first.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(10.0f, 0.0f, 0.0f); });
    const Entity moved = World.CreateEntity("Moved");
    moved.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    World.CreateEntity("Last");

    const std::string before = Capture();

    Edits.Record(moved);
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

    const std::string before = Capture();

    Edits.Record(moved);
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

TEST_CASE_METHOD(Fixture, "Adding and removing a component is undone", "[scene edits]")
{
    const Entity entity = World.CreateEntity("Thing");

    SECTION("Added")
    {
        Edits.Record(entity);
        entity.Emplace<LightComponent>();
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        CHECK_FALSE(entity.Has<LightComponent>());
    }

    SECTION("Removed, it comes back with its values")
    {
        entity.Emplace<LightComponent>(LightComponent{ .Intensity = 7.0f });

        Edits.Record(entity);
        entity.Remove<LightComponent>();
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        REQUIRE(entity.Has<LightComponent>());
        CHECK(entity.Get<LightComponent>().Intensity == 7.0f);
    }
}

TEST_CASE_METHOD(Fixture, "A deleted instance comes back with its scene's entities", "[scene edits]")
{
    const Entity instance = CreateSceneInstance(Assets.Database().Find<Scene>("crate.scene"), World, {}, Assets.Types(), Assets, {});
    REQUIRE(instance);

    Edits.RecordDestroy(instance);
    World.DestroyEntity(instance);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    REQUIRE(World.GetRoots().size() == 1);

    const Entity restored = World.GetEntity(World.GetRoots()[0]);
    CHECK(restored.Has<SceneInstanceComponent>());
    CHECK(Child(restored, 0).Has<InstancedComponent>());
    CHECK(Child(Child(restored, 0), 0).Get<NameComponent>().Name == "Knob");
}

TEST_CASE_METHOD(Fixture, "Entities inside an instance aren't recorded", "[scene edits]")
{
    const Entity instance = CreateSceneInstance(Assets.Database().Find<Scene>("crate.scene"), World, {}, Assets.Types(), Assets, {});
    const Entity lid = Child(instance, 0);

    Edits.Record(lid);
    lid.Patch<NameComponent>([&](NameComponent& c) { c.Name = "Changed anyway"; });
    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "The scene's settings are part of a step", "[scene edits]")
{
    Edits.RecordSettings();
    World.PatchSettings([&](SceneSettings& settings) { settings.PostProcessing.Exposure = 2.0f; });
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(World.GetSettings().PostProcessing.Exposure == PostProcessSettings{}.Exposure);

    REQUIRE(History.Redo());
    CHECK(World.GetSettings().PostProcessing.Exposure == 2.0f);
}

TEST_CASE_METHOD(Fixture, "The selection before a step comes back with its undo, once", "[scene edits]")
{
    const Entity entity = World.CreateEntity("Thing");
    const Entity selected = World.CreateEntity("Selected");

    Edits.RecordSelection(IdOf(selected));
    Edits.Record(entity);
    entity.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(1.0f, 0.0f, 0.0f); });
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Edits.TakeRestoredSelection() == IdOf(selected));
    CHECK_FALSE(Edits.TakeRestoredSelection());
}

TEST_CASE_METHOD(Fixture, "An assigned asset is undone", "[scene edits]")
{
    const Entity thing = World.CreateEntity("Thing");
    thing.Emplace(TypeOf<MeshRendererComponent>());

    const FieldInfo* spawn = FindSpawnField(Assets.Types(), TypeOf<Mesh>());
    REQUIRE(spawn);
    AssignAsset(*spawn, thing, Assets.Database().Find<Mesh>("triangle.obj"), Assets);

    const MaterialID material = Assets.Database().Find<Material>("thing.mat");
    const FieldInfo* drop = FindDropField(Assets.Types(), thing, TypeOf<Material>());
    REQUIRE(drop);

    const std::string before = Capture();

    Edits.Record(thing);
    AssignAsset(*drop, thing, material, Assets);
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

    Edits.RecordSettings();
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
    Edits.RecordDestroy(camera);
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

TEST_CASE_METHOD(Fixture, "A step marks the scene as edited, and so does undoing and redoing it", "[scene edits]")
{
    const std::optional<Scene> fresh = scene_files::New(Assets);
    REQUIRE(fresh);

    const SceneID id = Assets.Create<Scene>("level.scene", *fresh);
    REQUIRE(id);

    Scene& scene = Assets.Edit(id);
    Assets.MarkSaved(id);
    Edits.SetScene(scene, id);

    const Entity lamp = scene.GetEntity(scene.GetRoots()[0]);

    SECTION("Nothing changed leaves it as it is")
    {
        Edits.Record(lamp);
        CHECK_FALSE(History.Commit());
        CHECK_FALSE(Assets.IsUnsaved(id));
    }

    SECTION("A recorded change marks it")
    {
        Edits.Record(lamp);
        lamp.Patch<TransformComponent>([&](TransformComponent& c) { c.Position = glm::vec3(4.0f, 0.0f, 0.0f); });
        REQUIRE(History.Commit());
        CHECK(Assets.IsUnsaved(id));

        // Whether it is as saved again is for whoever knows where it was saved
        Assets.MarkSaved(id);
        REQUIRE(History.Undo());
        CHECK(Assets.IsUnsaved(id));

        Assets.MarkSaved(id);
        REQUIRE(History.Redo());
        CHECK(Assets.IsUnsaved(id));
    }

    SECTION("A change to the settings marks it too")
    {
        Edits.RecordSettings();
        scene.PatchSettings([&](SceneSettings& settings) { settings.PostProcessing.Exposure = 7.0f; });
        REQUIRE(History.Commit());
        CHECK(Assets.IsUnsaved(id));
    }
}
