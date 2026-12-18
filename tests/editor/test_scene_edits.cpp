#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include <crimson/asset_manager/asset_manager.hpp>
#include <crimson/project/project_runtime.hpp>
#include <crimson/asset_manager/assets/material.hpp>
#include <crimson/asset_manager/assets/mesh.hpp>
#include <crimson/asset_manager/assets/scene.hpp>

#include <crimson/scene/scene_camera.hpp>
#include <crimson/types/type_builder.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <crimson_editor/edit_history.hpp>
#include <crimson_editor/scene_edits.hpp>

#include "support/asset_loading.hpp"
#include "support/engine_resources.hpp"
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
        ProjectRuntime Runtime{ tests::GetEngineResources(), Temp.Path() };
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

        Entity Child(Entity parent, size_t index) { return World.GetEntity(parent.GetComponent<RelationshipComponent>().Children.at(index)); }

        static EntityID IdOf(Entity entity) { return entity.GetComponent<NameComponent>().Id; }
    };
}

TEST_CASE_METHOD(Fixture, "A change to an entity is undone and redone", "[scene edits]")
{
    const Entity lamp = World.CreateEntity("Lamp");
    lamp.AddComponent<LightComponent>();
    const Entity other = World.CreateEntity("Other");

    const std::string before = Capture();

    Edits.Record(lamp);
    lamp.GetComponent<TransformComponent>().Position = glm::vec3(1.0f, 2.0f, 3.0f);
    lamp.GetComponent<LightComponent>().Intensity = 5.0f;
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
    const TypeRegistration* health = Runtime.Types().RegisterRuntimeComponent("health", "Health").Field("max", "Max", int32_t{ 3 }).Type();
    REQUIRE(health);

    World.CreateEntity("First");
    const Entity parent = World.CreateEntity("Parent");
    const Entity light = World.CreateEntity("Light", parent);
    light.AddComponent<LightComponent>(LightComponent{ .Type = LightType::Spot, .Intensity = 3.0f });
    const Entity guard = World.CreateEntity("Guard", parent);
    health->Component->Add(guard);
    std::get<int32_t>(static_cast<RuntimeComponent*>(health->Component->Get(guard))->Values[0]) = 10;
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
    CHECK(Child(restored, 0).GetComponent<LightComponent>().Type == LightType::Spot);
    CHECK(IdOf(Child(restored, 1)) == guardId);
    CHECK(std::get<int32_t>(static_cast<RuntimeComponent*>(health->Component->Get(Child(restored, 1)))->Values[0]) == 10);

    REQUIRE(History.Redo());
    CHECK_FALSE(World.FindEntity(parentId));
    CHECK_FALSE(World.FindEntity(guardId));
    CHECK(World.GetRoots().size() == 2);
}

TEST_CASE_METHOD(Fixture, "A created entity goes on undo and comes back on redo", "[scene edits]")
{
    const Entity parent = World.CreateEntity("Parent");

    const Entity created = World.CreateEntity("New", parent);
    created.AddComponent<LightComponent>();
    Edits.RecordCreated(created);
    REQUIRE(History.Commit());

    const EntityID id = IdOf(created);
    const std::string after = Capture();

    REQUIRE(History.Undo());
    CHECK_FALSE(World.FindEntity(id));
    CHECK(parent.GetComponent<RelationshipComponent>().Children.empty());

    REQUIRE(History.Redo());
    CHECK(Capture() == after);
    CHECK(World.FindEntity(id).HasComponent<LightComponent>());
}

TEST_CASE_METHOD(Fixture, "A reparented entity goes back where it was", "[scene edits]")
{
    const Entity first = World.CreateEntity("First");
    first.GetComponent<TransformComponent>().Position = glm::vec3(10.0f, 0.0f, 0.0f);
    const Entity moved = World.CreateEntity("Moved");
    moved.GetComponent<TransformComponent>().Position = glm::vec3(1.0f, 0.0f, 0.0f);
    World.CreateEntity("Last");

    const std::string before = Capture();

    Edits.Record(moved);
    World.SetParent(moved, first);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Capture() == before);
    CHECK(World.GetRoots()[1] == moved.GetHandle());
    CHECK(moved.GetComponent<TransformComponent>().Position == glm::vec3(1.0f, 0.0f, 0.0f));

    REQUIRE(History.Redo());
    CHECK(moved.GetComponent<RelationshipComponent>().Parent == first.GetHandle());
}

TEST_CASE_METHOD(Fixture, "An entity moved to another parent and index is one step, which undo and redo put back as a whole", "[scene edits]")
{
    const Entity first = World.CreateEntity("First");
    first.GetComponent<TransformComponent>().Position = glm::vec3(10.0f, 0.0f, 0.0f);
    const Entity second = World.CreateEntity("Second");
    const Entity a = World.CreateEntity("A", second);
    const Entity b = World.CreateEntity("B", second);
    const Entity moved = World.CreateEntity("Moved", first);
    moved.GetComponent<TransformComponent>().Position = glm::vec3(1.0f, 0.0f, 0.0f);
    const Entity last = World.CreateEntity("Last", first);

    const std::string before = Capture();

    Edits.Record(moved);
    REQUIRE(World.Move(moved, second, 1));
    REQUIRE(History.Commit());

    const std::string after = Capture();
    CHECK(second.GetComponent<RelationshipComponent>().Children == std::vector{ a.GetHandle(), moved.GetHandle(), b.GetHandle() });

    REQUIRE(History.Undo());
    CHECK(Capture() == before);
    CHECK(first.GetComponent<RelationshipComponent>().Children == std::vector{ moved.GetHandle(), last.GetHandle() });
    CHECK_FALSE(History.CanUndo());

    REQUIRE(History.Redo());
    CHECK(Capture() == after);
    CHECK(second.GetComponent<RelationshipComponent>().Children == std::vector{ a.GetHandle(), moved.GetHandle(), b.GetHandle() });
}

TEST_CASE_METHOD(Fixture, "Adding and removing a component is undone", "[scene edits]")
{
    const Entity entity = World.CreateEntity("Thing");

    SECTION("Added")
    {
        Edits.Record(entity);
        entity.AddComponent<LightComponent>();
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        CHECK_FALSE(entity.HasComponent<LightComponent>());
    }

    SECTION("Removed, it comes back with its values")
    {
        entity.AddComponent<LightComponent>(LightComponent{ .Intensity = 7.0f });

        Edits.Record(entity);
        entity.RemoveComponent<LightComponent>();
        REQUIRE(History.Commit());

        REQUIRE(History.Undo());
        REQUIRE(entity.HasComponent<LightComponent>());
        CHECK(entity.GetComponent<LightComponent>().Intensity == 7.0f);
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
    CHECK(restored.HasComponent<SceneInstanceComponent>());
    CHECK(Child(restored, 0).HasComponent<InstancedComponent>());
    CHECK(Child(Child(restored, 0), 0).GetComponent<NameComponent>().Name == "Knob");
}

TEST_CASE_METHOD(Fixture, "Entities inside an instance aren't recorded", "[scene edits]")
{
    const Entity instance = CreateSceneInstance(Assets.Database().Find<Scene>("crate.scene"), World, {}, Assets.Types(), Assets, {});
    const Entity lid = Child(instance, 0);

    Edits.Record(lid);
    lid.GetComponent<NameComponent>().Name = "Changed anyway";
    CHECK_FALSE(History.Commit());
}

TEST_CASE_METHOD(Fixture, "The scene's settings are part of a step", "[scene edits]")
{
    Edits.RecordSettings();
    World.Settings.PostProcessing.Exposure = 2.0f;
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(World.Settings.PostProcessing.Exposure == PostProcessSettings{}.Exposure);

    REQUIRE(History.Redo());
    CHECK(World.Settings.PostProcessing.Exposure == 2.0f);
}

TEST_CASE_METHOD(Fixture, "The selection before a step comes back with its undo, once", "[scene edits]")
{
    const Entity entity = World.CreateEntity("Thing");
    const Entity selected = World.CreateEntity("Selected");

    Edits.RecordSelection(IdOf(selected));
    Edits.Record(entity);
    entity.GetComponent<TransformComponent>().Position = glm::vec3(1.0f, 0.0f, 0.0f);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK(Edits.TakeRestoredSelection() == IdOf(selected));
    CHECK_FALSE(Edits.TakeRestoredSelection());
}

TEST_CASE_METHOD(Fixture, "An assigned asset is undone", "[scene edits]")
{
    const TypeRegistration* renderer = Assets.Types().Find<MeshRendererComponent>();
    REQUIRE(renderer);

    const Entity thing = World.CreateEntity("Thing");
    renderer->Component->Add(thing);

    const FieldRef spawn = FindSpawnField(Assets.Types(), AssetType::Of<Mesh>());
    REQUIRE(spawn);
    AssignAsset(*spawn.Type, spawn.Field, thing, Assets.Database().Find<Mesh>("triangle.obj"), Assets);

    const MaterialID material = Assets.Database().Find<Material>("thing.mat");
    const FieldRef drop = FindDropField(Assets.Types(), thing, AssetType::Of<Material>());
    REQUIRE(drop);

    const std::string before = Capture();

    Edits.Record(thing);
    AssignAsset(*drop.Type, drop.Field, thing, material, Assets);
    REQUIRE(History.Commit());

    const auto& component = thing.GetComponent<MeshRendererComponent>();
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
    camera.AddComponent<CameraComponent>();

    Edits.RecordSettings();
    World.Settings.MainCamera = IdOf(camera);
    REQUIRE(History.Commit());

    REQUIRE(History.Undo());
    CHECK_FALSE(World.Settings.MainCamera);

    REQUIRE(History.Redo());
    CHECK(World.Settings.MainCamera == IdOf(camera));
}

TEST_CASE_METHOD(Fixture, "A deleted main camera comes back as the main camera", "[scene edits]")
{
    const Entity camera = World.CreateEntity("Camera");
    camera.AddComponent<CameraComponent>();
    World.Settings.MainCamera = IdOf(camera);

    Edits.RecordDestroy(camera);
    World.DestroyEntity(camera);
    REQUIRE(History.Commit());

    // The reference stays, and the scene falls back meanwhile
    CHECK(World.Settings.MainCamera);
    CHECK_FALSE(FindMainCamera(World, World.Settings.MainCamera));

    REQUIRE(History.Undo());

    const Entity restored = FindMainCamera(World, World.Settings.MainCamera);
    REQUIRE(restored);
    CHECK(IdOf(restored) == World.Settings.MainCamera);
    CHECK(restored.HasComponent<CameraComponent>());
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
        lamp.GetComponent<TransformComponent>().Position = glm::vec3(4.0f, 0.0f, 0.0f);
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
        scene.Settings.PostProcessing.Exposure = 7.0f;
        REQUIRE(History.Commit());
        CHECK(Assets.IsUnsaved(id));
    }
}
