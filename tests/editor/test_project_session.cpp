#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <concepts>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/physics/physics.hpp>
#include <crimson/game/behaviour.hpp>
#include <crimson/game/game.hpp>
#include <crimson/game/input.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/scene/scene_camera.hpp>
#include <crimson/editor/inspector/type_plugin.hpp>
#include <crimson/editor/panels/asset_field.hpp>
#include <crimson/editor/panels/entity_look.hpp>
#include <crimson/editor/asset_thumbnails.hpp>
#include <crimson/editor/editor_camera.hpp>
#include <crimson/editor/editor_context.hpp>
#include <crimson/editor/project_session.hpp>
#include <crimson/editor/recent_projects.hpp>
#include <crimson/editor/ui/icons.hpp>
#include <crimson/editor/scene_view.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/physics/physics_components.hpp>

#include "support/fake_gpu.hpp"
#include "support/fake_window.hpp"
#include "support/gltf_files.hpp"
#include "support/log_counter.hpp"
#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using crimson::editor::AssetEditor;
using crimson::editor::AssetFieldText;
using crimson::editor::AssetThumbnails;
using crimson::editor::EditorContext;
using crimson::editor::MakeTypePlugins;
using crimson::editor::ProjectSession;
using crimson::editor::RecentProjects;
using crimson::editor::SceneEditor;
using crimson::editor::TypePlugins;
using crimson::tests::FakeGpuResourceManager;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;
using crimson::tests::UnderRoot;
using crimson::tests::WrittenScene;

namespace fs = std::filesystem;

namespace
{
    constexpr std::string_view kQuad = "v -1 0 1\nv 1 0 1\nv 1 0 -1\nv -1 0 -1\nvn 0 1 0\nf 1//1 2//1 3//1 4//1\n";

    // With ids, as the editor saves them. A file without any gets them written in when it is first read, so they stay.
    constexpr std::string_view kMainScene = R"({ "version": 1, "entities": [
            { "id": "00000000-0000-4000-8000-0000000000a1", "name": "Floor", "meshRenderer": { "mesh": "meshes/floor.obj", "materials": [ "materials/floor.mat" ] } },
            { "id": "00000000-0000-4000-8000-0000000000a2", "name": "Pyramid", "meshRenderer": { "mesh": "meshes/pyramid.obj" } },
            { "id": "00000000-0000-4000-8000-0000000000a3", "name": "Sun", "light": { "type": "directional" } }
        ] })";

    // One pixel
    constexpr std::string_view kPicture(
        "BM\x3A\0\0\0\0\0\0\0\x36\0\0\0\x28\0\0\0\1\0\0\0\1\0\0\0\1\0\x18\0\0\0\0\0\4\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\xFF\0\0\0", 58);

    Project MakeProject(const TempFolder& temp)
    {
        const auto project = Project::Create(temp.Path(), "Game");
        REQUIRE(project);
        return *project;
    }

    std::string ReadBytes(const fs::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
    }

    nlohmann::ordered_json MainSceneSection(AssetID id, std::string_view path)
    {
        return { { "mainScene", { { "guid", id.ToString() }, { "path", path } } } };
    }

    // What the project file says the main scene's path is
    std::string MainScenePath(const fs::path& root)
    {
        return Project::Load(root)->GetSettings().at("mainScene").at("path").get<std::string>();
    }

    bool HasEntityNamed(const Scene& scene, std::string_view name)
    {
        for (auto [handle, entityName] : scene.View<NameComponent>().each())
        {
            if (entityName.Name == name)
                return true;
        }

        return false;
    }

    EntityID IdOf(ConstEntity entity)
    {
        return entity.Get<IdComponent>().Id;
    }

    // The name of the scene's last root
    std::string LastRootName(const SceneAsset& scene)
    {
        return scene.Entities.Get<NameComponent>(UnderRoot(scene.Entities).back()).Name;
    }

    // Apart from the fixture, so the files are there before the asset manager looks
    struct ProjectFiles
    {
        TempFolder Temp;
        Project Created = MakeProject(Temp);

        ProjectFiles()
        {
            Temp.Write("Game/assets/meshes/floor.obj", kQuad);
            Temp.Write("Game/assets/meshes/pyramid.obj", kQuad);
            Temp.Write("Game/assets/textures/picture.bmp", kPicture);
            Temp.Write("Game/assets/materials/floor.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");
            Temp.Write("Game/assets/scenes/main.scene", kMainScene);
        }
    };

    struct Fixture : ProjectFiles
    {
        RecentProjects Recents{ Temp.Path() / "recent.json" };
        crimson::tests::FakeWindow Screen;
        bool Editing = false;
        std::optional<ProjectSession> Open;

        Fixture()
        {
            Recents.Add(Created);
            Reopen();
        }

        ProjectSession& Session() { return *Open; }
        const AssetManager& Assets() { return Open->GetAssets(); }
        AssetEditor& AssetEdits() { return Open->GetAssetEditor(); }
        const Scene& World() { return Open->GetScene(); }
        SceneEditor& SceneEdits() { return Open->GetSceneEditor(); }

        // Gone without closing, like a killed process. The recovery files finish what they were writing.
        void Reopen()
        {
            Open.reset();
            Open.emplace(Created, GetEngineResources(), Recents, Screen, [this] { return Editing; });
        }

        // A scene made the way the editor makes one
        SceneID NewScene(std::string_view path)
        {
            return Assets().Database().As<SceneAsset>(AssetEdits().CreateNew(TypeOf<SceneAsset>(), path));
        }

        SceneID MainScene() { return Assets().Database().Find<SceneAsset>("scenes/main.scene"); }
        fs::path MainFile() const { return Created.AssetsDir() / "scenes/main.scene"; }
        fs::path CopyOf(SceneID id) const { return Created.DataDir() / "recovery" / (id.ToString() + ".scene"); }

        // Other settings of the scene, given as a change of the ones there are
        template <std::invocable<SceneSettings&> F>
        void ChangeSettings(F&& change)
        {
            SceneSettings settings = World().GetSettings();
            std::forward<F>(change)(settings);
            SceneEdits().SetSettings(settings);
        }

        ConstEntity Root(size_t index) { return World().GetEntity(UnderRoot(World())[index]); }

        // A change to the scene the way the editor makes one: recorded, and a step once the session has seen it
        ConstEntity AddEntity(std::string_view name)
        {
            const ConstEntity entity = SceneEdits().Create(std::string(name), World().GetRoot());
            Session().Update(0.0f);
            return entity;
        }
    };
}

TEST_CASE_METHOD(Fixture, "The project opens on the scene it had open last", "[project session]")
{
    const SceneID main = MainScene();
    REQUIRE(main);
    CHECK(Session().GetSceneAsset() == main);
    CHECK(Session().TakeMissingAssets() == 0);

    const SceneID other = NewScene("scenes/other.scene");
    REQUIRE(other);

    Recents.SetLastScene(Created.Root(), other);
    Reopen();
    CHECK(Session().GetSceneAsset() == other);

    Session().OpenScene(main);
    Session().Update(0.0f);
    CHECK(Session().GetSceneAsset() == main);
    CHECK(Recents.GetLastScene(Created.Root()) == AssetID(main));
}

TEST_CASE_METHOD(Fixture, "The scene of a model is never opened, as it is made again from the model's file", "[project session]")
{
    // models/a.glb comes before scenes/main.scene
    Temp.Write("Game/assets/models/a.glb", crimson::tests::gltf::Glb(crimson::tests::gltf::Triangle()));
    Reopen();

    const SceneID main = MainScene();
    const SceneID model = Assets().Database().Find<SceneAsset>("models/a.glb");
    REQUIRE(main);
    REQUIRE(model);

    SECTION("It isn't the one a project opens on, nor the last one's id")
    {
        CHECK(Session().GetSceneAsset() == main);

        Recents.SetLastScene(Created.Root(), model);
        Reopen();
        CHECK(Session().GetSceneAsset() == main);
    }

    SECTION("It isn't the first scene there is when there is no last one")
    {
        fs::remove(MainFile());
        fs::remove(MainFile().string() + ".meta");
        Reopen();

        const SceneID chosen = Session().GetSceneAsset();
        REQUIRE(chosen);
        CHECK(chosen != model);
        CHECK(Assets().Database().GetInfo(chosen)->Path == "scenes/main.scene");
    }

    SECTION("Opening it leaves the open scene as it is")
    {
        Session().OpenScene(model);
        Session().Update(0.0f);

        CHECK(Session().GetSceneAsset() == main);
        CHECK(HasEntityNamed(World(), "Floor"));
    }
}

TEST_CASE_METHOD(Fixture, "A project with no scene gets one", "[project session]")
{
    fs::remove_all(Created.AssetsDir() / "scenes");
    Reopen();

    const SceneID main = MainScene();
    REQUIRE(main);

    CHECK(Session().GetSceneAsset() == main);
    CHECK(fs::exists(MainFile()));
    CHECK_FALSE(Session().IsSceneChanged());
}

TEST_CASE_METHOD(Fixture, "A broken scene isn't saved over", "[project session]")
{
    constexpr std::string_view kBroken = "{ not json";

    const LogCounter errors(LogLevel::Error, "scenes/main.scene");
    Temp.Write("Game/assets/scenes/main.scene", kBroken);
    Reopen();

    CHECK_FALSE(Session().GetSceneAsset());
    CHECK(errors.Count() > 0);

    SceneEdits().Create("Would be lost", World().GetRoot());
    Session().Update(0.0f);
    CHECK_FALSE(Session().IsSceneChanged());
    CHECK(Session().SaveAll());

    CHECK(ReadBytes(MainFile()) == kBroken);
}

TEST_CASE_METHOD(Fixture, "A scene with missing assets says how many, once", "[project session]")
{
    Temp.Write("Game/assets/scenes/main.scene", R"({ "version": 1, "entities": [
            { "name": "Lost", "meshRenderer": { "mesh": "meshes/gone.obj", "materials": [ "materials/gone.mat" ] } }
        ] })");
    Reopen();

    CHECK(Session().TakeMissingAssets() == 2);
    CHECK(Session().TakeMissingAssets() == 0);
}

TEST_CASE_METHOD(Fixture, "Selecting an entity and an asset replace each other", "[project session]")
{
    const ConstEntity entity = SceneEdits().Create("Thing", World().GetRoot());
    const MaterialID material = Assets().Database().Find<Material>("materials/floor.mat");

    Session().SelectEntity(entity);
    CHECK(Session().GetSelected() == entity);

    Session().SelectAsset(material);
    CHECK_FALSE(Session().GetSelected());
    CHECK(Session().GetSelectedAsset() == AssetID(material));

    Session().SelectEntity(entity);
    CHECK_FALSE(Session().GetSelectedAsset());
    CHECK(Session().GetSelected() == entity);
}

TEST_CASE_METHOD(Fixture, "A scene's changes show and can be saved", "[project session]")
{
    const SceneID id = MainScene();
    REQUIRE(Session().GetSceneAsset() == id);
    CHECK_FALSE(Session().IsSceneChanged());

    AddEntity("New");

    SECTION("Saving writes the file and clears the mark")
    {
        CHECK(Session().IsSceneChanged());
        REQUIRE(Session().SaveAll());

        CHECK_FALSE(Session().IsSceneChanged());
        CHECK(LastRootName(Assets().SavedAsset(id)) == "New");

        // The asset is what the live scene is now, which is how the file says it
        CHECK(Assets().WriteAsset<SceneAsset>(Assets().Get(id)) == WrittenScene(Assets(), World()));
    }

    SECTION("The main camera is part of the scene")
    {
        const ConstEntity camera = AddEntity("Camera");
        SceneEdits().Put(camera, AnyValue::Of(CameraComponent{}));
        REQUIRE(Session().SaveAll());
        REQUIRE_FALSE(Session().IsSceneChanged());

        ChangeSettings([&](SceneSettings& settings) { settings.MainCamera = CameraID(IdOf(camera)); });
        Session().Update(0.0f);
        CHECK(Session().IsSceneChanged());

        REQUIRE(Session().SaveAll());
        CHECK_FALSE(Session().IsSceneChanged());

        // What a reopened scene is made from
        CHECK(Assets().SavedAsset(id).MainCamera == IdOf(camera));
    }

    SECTION("What was edited is a step on the next update, and unsaved before that")
    {
        Session().SaveAll();
        REQUIRE_FALSE(Session().IsSceneChanged());
        const uint64_t position = Session().GetHistory().Position();

        SceneEdits().Create("Later", World().GetRoot());
        CHECK(Session().IsSceneChanged());
        CHECK(Session().GetHistory().Position() == position);

        Session().Update(0.0f);
        CHECK(Session().IsSceneChanged());
        CHECK(Session().GetHistory().Position() != position);
    }
}

TEST_CASE_METHOD(Fixture, "A new order of the entities is saved, and comes back when the project is opened again", "[project session]")
{
    const auto names = [this]
    {
        std::vector<std::string> order;

        for (const entt::entity root : UnderRoot(World()))
            order.push_back(World().Entities().Get<NameComponent>(root).Name);

        return order;
    };

    REQUIRE(names() == std::vector<std::string>{ "Floor", "Pyramid", "Sun" });

    REQUIRE(SceneEdits().Place(Root(2), World().GetRoot(), 0));
    Session().Update(0.0f);

    REQUIRE(Session().IsSceneChanged());
    REQUIRE(Session().SaveAll());

    Reopen();
    CHECK(names() == std::vector<std::string>{ "Sun", "Floor", "Pyramid" });
}

TEST_CASE_METHOD(Fixture, "Closing waits for an answer about unsaved changes", "[project session]")
{
    int closed = 0;

    Session().RequestClose([&] { ++closed; });
    CHECK(closed == 1);
    CHECK_FALSE(Session().IsClosePending());

    const MaterialID id = Assets().Database().Find<Material>("materials/floor.mat");

    Material data = *Assets().Find(id);
    data.Vectors["Color"] = { 0.0f, 1.0f, 0.0f, 1.0f };
    AssetEdits().Edit(id, [&](Material& asset) { asset = data; });
    Session().Update(0.0f);

    Session().RequestClose([&] { ++closed; });
    CHECK(closed == 1);
    REQUIRE(Session().IsClosePending());

    SECTION("Cancel stays")
    {
        Session().CancelClose();

        CHECK_FALSE(Session().IsClosePending());
        CHECK(closed == 1);
        CHECK(Session().IsUnsaved(id));
    }

    SECTION("Discard closes without saving")
    {
        Session().DiscardAllAndClose();

        CHECK(closed == 2);
        CHECK_FALSE(Assets().SavedAsset(id).Vectors.contains("Color"));
    }

    SECTION("Save writes it and closes")
    {
        CHECK(Session().SaveAllAndClose());

        CHECK(closed == 2);
        CHECK(Assets().SavedAsset(id).Vectors.at("Color") == data.Vectors.at("Color"));
        CHECK_FALSE(Session().GetHistory().HasUnsaved());
    }
}

TEST_CASE_METHOD(Fixture, "Opening another scene asks first, and replaces the one showing", "[project session]")
{
    const SceneID main = MainScene();
    const SceneID other = NewScene("scenes/other.scene");
    REQUIRE(other);

    AddEntity("Unsaved");
    Session().SelectEntity(Root(0));

    Session().OpenScene(main);
    CHECK_FALSE(Session().IsClosePending());

    Session().OpenScene(other);
    REQUIRE(Session().IsClosePending());
    CHECK(Session().GetSceneAsset() == main);

    // The scene changes between frames, as loading it creates GPU resources
    Session().DiscardAllAndClose();
    CHECK(Session().GetSceneAsset() == main);

    Session().Update(0.0f);

    CHECK(Session().GetSceneAsset() == other);
    CHECK_FALSE(Session().GetSelected());
    REQUIRE(UnderRoot(World()).size() == 1);
    CHECK(Root(0).Get<NameComponent>().Name == "Sun");
    CHECK_FALSE(Session().GetHistory().CanUndo());
    CHECK_FALSE(Session().GetHistory().CanRedo());
    CHECK(LastRootName(Assets().SavedAsset(main)) == "Sun");

    // What was discarded isn't what the scene is when it is opened again
    Session().OpenScene(main);
    Session().Update(0.0f);
    CHECK(Session().GetSceneAsset() == main);
    CHECK_FALSE(HasEntityNamed(World(), "Unsaved"));
    CHECK_FALSE(Session().IsSceneChanged());
}

TEST_CASE_METHOD(Fixture, "Scene edits can be undone and redone", "[project session]")
{
    const Scene& scene = World();
    REQUIRE(UnderRoot(scene).size() >= 2);
    CHECK_FALSE(Session().GetHistory().CanUndo());

    const size_t roots = UnderRoot(scene).size();
    const EntityID firstId = IdOf(Root(0));

    SECTION("A deleted entity comes back where it was, with its id, and the scene is as saved again")
    {
        SceneEdits().Destroy(Root(0));
        Session().Update(0.0f);
        REQUIRE(Session().GetHistory().CanUndo());

        Session().Undo();

        REQUIRE(UnderRoot(scene).size() == roots);
        CHECK(IdOf(Root(0)) == firstId);
        CHECK_FALSE(Session().IsSceneChanged());

        Session().Redo();

        CHECK(UnderRoot(scene).size() == roots - 1);
        CHECK(Session().IsSceneChanged());
    }

    SECTION("A deleted entity that was selected is selected again, by its id")
    {
        Session().SelectEntity(Root(0));
        Session().Update(0.0f);

        SceneEdits().Destroy(Root(0));
        Session().Update(0.0f);
        CHECK_FALSE(Session().GetSelected());

        Session().Undo();

        REQUIRE(Session().GetSelected());
        CHECK(IdOf(Session().GetSelected()) == firstId);
        CHECK(Session().GetSelected() == Root(0));

        // With nothing left to undo, the selection stays as it is
        REQUIRE_FALSE(Session().GetHistory().CanUndo());
        Session().SelectEntity({});
        Session().Undo();
        CHECK_FALSE(Session().GetSelected());
    }

    SECTION("What the Inspector or the gizmo writes to the selected entity over a few updates is one step")
    {
        const ConstEntity selected = Root(1);
        Session().SelectEntity(selected);
        Session().Update(0.0f);

        // Changed over a few updates while it is held, as a drag would
        Editing = true;

        for (int update = 0; update < 3; ++update)
        {
            SceneEdits().Edit<TransformComponent>(selected, [&](TransformComponent& c) { c.Position.x += 1.0f; });
            Session().Update(0.0f);
        }

        Editing = false;
        Session().Update(0.0f);

        Session().Undo();

        // The same entity, as only it was put back
        CHECK(Session().GetSelected() == selected);
        CHECK(selected.Get<TransformComponent>().Position.x == 0.0f);
        CHECK_FALSE(Session().GetHistory().CanUndo());
    }

    SECTION("Edits recorded between updates are each a step of their own")
    {
        AddEntity("First");
        CHECK(Session().GetHistory().CanUndo());

        AddEntity("Second");

        Session().Undo();
        CHECK(UnderRoot(scene).size() == roots + 1);

        Session().Undo();
        CHECK(UnderRoot(scene).size() == roots);
    }

    SECTION("Nothing is undone while something is being edited")
    {
        AddEntity("First");

        Editing = true;
        Session().Undo();
        CHECK(UnderRoot(scene).size() == roots + 1);

        Editing = false;
        Session().Undo();
        CHECK(UnderRoot(scene).size() == roots);
    }

    SECTION("A step ends once editing stops")
    {
        const ConstEntity selected = Root(1);
        Session().SelectEntity(selected);
        Session().Update(0.0f);

        Editing = true;
        SceneEdits().Edit<TransformComponent>(selected, [&](TransformComponent& c) { c.Position.x = 5.0f; });
        Session().Update(0.0f);
        CHECK_FALSE(Session().GetHistory().CanUndo());

        Editing = false;
        Session().Update(0.0f);
        CHECK(Session().GetHistory().CanUndo());

        Session().Undo();
        CHECK(selected.Get<TransformComponent>().Position.x == 0.0f);
    }

    SECTION("Opening another scene forgets the steps")
    {
        SceneEdits().Destroy(Root(0));
        Session().Update(0.0f);
        REQUIRE(Session().SaveAll());

        const SceneID other = NewScene("scenes/other.scene");
        REQUIRE(other);

        Session().OpenScene(other);
        Session().Update(0.0f);

        REQUIRE(Session().GetSceneAsset() == other);
        CHECK_FALSE(Session().GetHistory().CanUndo());
        CHECK_FALSE(Session().GetHistory().CanRedo());
    }

    SECTION("Undoing a settings change puts the settings back")
    {
        ChangeSettings([&](SceneSettings& settings) { settings.Environment.Exposure = 2.0f; });
        Session().Update(0.0f);

        Session().Undo();
        CHECK(Session().GetSettings().Environment.Exposure == SceneEnvironment{}.Exposure);

        Session().Redo();
        CHECK(Session().GetSettings().Environment.Exposure == 2.0f);
    }
}

TEST_CASE_METHOD(Fixture, "A material's edits show at once, and undo, redo and save", "[project session]")
{
    const MaterialID id = Assets().Database().Find<Material>("materials/floor.mat");
    const Material original = Assets().Get(id);

    Session().SelectAsset(id);

    Material data = original;
    data.Vectors["Color"] = { 0.0f, 1.0f, 0.0f, 1.0f };
    data.Textures["ColorMap"] = Assets().Database().Find<Texture>("textures/picture.bmp");
    AssetEdits().Edit(id, [&](Material& asset) { asset = data; });

    CHECK(Assets().Get(id) == data);
    CHECK(Session().IsUnsaved(id));

    Session().Update(0.0f);

    CHECK(Assets().Get(id) == data);
    CHECK(Session().IsUnsaved(id));

    // Back at the step it was as its file is, which is where the first edit started from
    Session().Undo();
    Session().Update(0.0f);

    CHECK_FALSE(Assets().Get(id).Textures.contains("ColorMap"));
    CHECK_FALSE(Session().IsUnsaved(id));

    Session().Redo();
    Session().Update(0.0f);

    CHECK(Assets().Get(id) == data);
    CHECK(Session().IsUnsaved(id));

    REQUIRE(Session().SaveAll());
    CHECK_FALSE(Session().IsUnsaved(id));
    CHECK(Assets().SavedAsset(id).Vectors.at("Color") == data.Vectors.at("Color"));

    // A scene step undone with its entity still selected leaves no selection behind for a later step to undo into
    const ConstEntity entity = Root(0);
    Session().SelectEntity(entity);
    Session().Update(0.0f);

    SceneEdits().Edit<TransformComponent>(entity, [&](TransformComponent& c) { c.Position.x += 1.0f; });
    Session().Update(0.0f);
    Session().Undo();
    Session().Redo();

    Session().SelectAsset(id);
    Session().Update(0.0f);

    Material again = *Assets().Find(id);
    again.Vectors["Color"] = { 0.0f, 0.0f, 1.0f, 1.0f };
    AssetEdits().Edit(id, [&](Material& asset) { asset = again; });
    Session().Undo();

    CHECK(Session().GetSelectedAsset() == AssetID(id));
    CHECK_FALSE(Session().GetSelected());
}

TEST_CASE_METHOD(Fixture, "Undo and redo back to where something was saved mark it saved again", "[project session]")
{
    AddEntity("Saved");
    REQUIRE(Session().SaveAll());
    REQUIRE_FALSE(Session().IsSceneChanged());

    SECTION("An edit after saving, undone and redone")
    {
        AddEntity("After");
        REQUIRE(Session().IsSceneChanged());

        Session().Undo();
        CHECK_FALSE(Session().IsSceneChanged());

        Session().Redo();
        CHECK(Session().IsSceneChanged());
    }

    SECTION("Undone below where it was saved, and redone back to it")
    {
        Session().Undo();
        CHECK(Session().IsSceneChanged());

        Session().Redo();
        CHECK_FALSE(Session().IsSceneChanged());
    }

    SECTION("A material, which the scene opening knew nothing about")
    {
        const MaterialID id = Assets().Database().Find<Material>("materials/floor.mat");

        Material data = *Assets().Find(id);
        data.Vectors["Color"] = { 0.0f, 1.0f, 0.0f, 1.0f };
        AssetEdits().Edit(id, [&](Material& asset) { asset = data; });
        Session().Update(0.0f);
        REQUIRE(Session().Save(id));

        data.Vectors["Color"] = { 0.0f, 0.0f, 1.0f, 1.0f };
        AssetEdits().Edit(id, [&](Material& asset) { asset = data; });
        Session().Update(0.0f);
        REQUIRE(Session().IsUnsaved(id));

        Session().Undo();
        CHECK_FALSE(Session().IsUnsaved(id));

        Session().Redo();
        CHECK(Session().IsUnsaved(id));
    }
}

TEST_CASE_METHOD(Fixture, "An asset patched away and back in one step is saved, and takes a change of its file", "[project session]")
{
    const MaterialID id = Assets().Database().Find<Material>("materials/floor.mat");
    const Material original = Assets().Get(id);

    // Like a field dragged away and back in one drag
    Material changed = original;
    changed.Vectors["Color"] = { 0.0f, 1.0f, 0.0f, 1.0f };
    AssetEdits().Edit(id, [&](Material& asset) { asset = changed; });
    AssetEdits().Edit(id, [&](Material& asset) { asset = original; });
    REQUIRE(Session().IsUnsaved(id));

    Session().Update(0.0f);

    CHECK_FALSE(Session().GetHistory().CanUndo());
    CHECK_FALSE(Session().IsUnsaved(id));
    CHECK_FALSE(Session().IsUnsaved(id));

    // With no edit in the way, what another program wrote is read
    const fs::path file = Created.AssetsDir() / "materials/floor.mat";
    Temp.Write("Game/assets/materials/floor.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "floats": { "Roughness": 0.25 } })");
    fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(2));

    Session().ReimportChanged();
    CHECK(Assets().Get(id).Floats.at("Roughness") == 0.25f);
}

TEST_CASE_METHOD(Fixture, "A step of an asset leaves the scene saved, and each is unsaved by its own saved position", "[project session]")
{
    const MaterialID material = Assets().Database().Find<Material>("materials/floor.mat");
    AddEntity("Saved");
    REQUIRE(Session().SaveAll());
    REQUIRE_FALSE(Session().IsSceneChanged());

    // Only the material changes, in steps after the scene was saved
    Material data = *Assets().Find(material);
    data.Vectors["Color"] = { 0.0f, 1.0f, 0.0f, 1.0f };
    AssetEdits().Edit(material, [&](Material& asset) { asset = data; });
    Session().Update(0.0f);

    CHECK_FALSE(Session().IsSceneChanged());
    CHECK(Session().IsUnsaved(material));
    CHECK(Session().IsUnsaved(material));

    // Undoing it is back at where the material was as its file is, and the scene never moved from saved
    Session().Undo();
    CHECK_FALSE(Session().IsSceneChanged());
    CHECK_FALSE(Session().IsUnsaved(material));
    CHECK_FALSE(Session().IsUnsaved(material));

    // Saved, edited and undone, an asset is as saved again, and the manager agrees
    Session().Redo();
    REQUIRE(Session().Save(material));
    CHECK_FALSE(Session().IsUnsaved(material));

    data.Vectors["Color"] = { 0.0f, 0.0f, 1.0f, 1.0f };
    AssetEdits().Edit(material, [&](Material& asset) { asset = data; });
    Session().Update(0.0f);
    CHECK(Session().IsUnsaved(material));
    CHECK(Session().IsUnsaved(material));

    Session().Undo();
    CHECK_FALSE(Session().IsUnsaved(material));
    CHECK_FALSE(Session().IsUnsaved(material));
    CHECK_FALSE(Session().IsSceneChanged());
}

TEST_CASE_METHOD(Fixture, "Selecting, drawing and what changes nothing leave the scene saved", "[project session]")
{
    REQUIRE_FALSE(Session().IsSceneChanged());

    Session().SelectEntity(Root(0));
    Session().Update(0.0f);

    // What a panel does in a frame that changes nothing
    ChangeSettings([](SceneSettings&) {});
    SceneEdits().Edit<TransformComponent>(Root(0), [](TransformComponent&) {});
    Session().Update(0.0f);

    CHECK_FALSE(Session().IsSceneChanged());
    CHECK_FALSE(Session().GetHistory().CanUndo());

    // Deleting an unrelated asset
    const MaterialID material = Assets().Database().Find<Material>("materials/floor.mat");
    REQUIRE(AssetEdits().Delete(material));
    CHECK_FALSE(Session().IsSceneChanged());
    CHECK_FALSE(Session().IsUnsaved(material));
}

TEST_CASE_METHOD(Fixture, "A change is unsaved until it is saved, and Save All saves it", "[project session]")
{
    AddEntity("Changed");
    CHECK(Session().IsSceneChanged());
    CHECK(Session().IsUnsaved(Session().GetSceneAsset()));

    REQUIRE(Session().SaveAll());
    CHECK_FALSE(Session().IsSceneChanged());
    CHECK_FALSE(Session().IsUnsaved(Session().GetSceneAsset()));
}

TEST_CASE_METHOD(Fixture, "Deleting assets", "[project session]")
{
    SECTION("The selected material")
    {
        const MaterialID id = Assets().Database().Find<Material>("materials/floor.mat");

        Material data = *Assets().Find(id);
        data.Vectors["Color"] = { 0.0f, 1.0f, 0.0f, 1.0f };
        AssetEdits().Edit(id, [&](Material& asset) { asset = data; });
        Session().SelectAsset(id);
        REQUIRE(Session().IsUnsaved(id));

        REQUIRE(AssetEdits().Delete(id));

        CHECK_FALSE(Session().GetSelectedAsset());
        CHECK_FALSE(Session().IsUnsaved(id));
    }

    SECTION("The open scene with unsaved changes")
    {
        const SceneID main = MainScene();
        const SceneID other = NewScene("scenes/other.scene");
        REQUIRE(other);

        Session().OpenScene(other);
        Session().Update(0.0f);
        REQUIRE(Session().GetSceneAsset() == other);

        AddEntity("Unsaved");
        Session().WriteRecovery();

        // Reopening finishes the write, and a copy that is offered was there. The scene open is the one that was last.
        Reopen();
        REQUIRE(Session().GetSceneAsset() == other);
        REQUIRE(Session().GetOfferedRecovery());
        REQUIRE(fs::exists(CopyOf(other)));

        AddEntity("Unsaved again");
        REQUIRE(Session().IsSceneChanged());

        REQUIRE(AssetEdits().Delete(other));

        CHECK(Session().GetSceneAsset() == main);
        CHECK_FALSE(Session().IsClosePending());
        CHECK_FALSE(fs::exists(CopyOf(other)));
    }

    SECTION("The only scene")
    {
        const SceneID id = MainScene();

        REQUIRE(AssetEdits().Delete(id));

        CHECK(Session().GetSceneAsset());
        CHECK(Session().GetSceneAsset() != id);
    }

    SECTION("An instance's source")
    {
        Temp.Write("Game/assets/scenes/crate.scene", R"({ "version": 1, "entities": [ { "name": "Crate", "meshRenderer": { "mesh": "meshes/floor.obj" } } ] })");
        AssetEdits().Refresh();

        const SceneID source = Assets().Database().Find<SceneAsset>("scenes/crate.scene");
        REQUIRE(source);

        const ConstEntity instance = SceneEdits().CreateInstance(source, World().GetRoot());
        REQUIRE(instance);
        REQUIRE(instance.Get<RelationshipComponent>().Children.size() == 1);

        const ConstEntity child = World().GetEntity(instance.Get<RelationshipComponent>().Children[0]);

        REQUIRE(AssetEdits().Delete(source));

        CHECK(instance);
        CHECK_FALSE(child);
        CHECK(Assets().Database().IsMissing(instance.Get<SceneInstanceComponent>().Scene));
    }
}

TEST_CASE_METHOD(Fixture, "Unsaved changes are copied on a timer, and offered after a crash", "[project session]")
{
    const SceneID id = MainScene();
    const std::string savedBytes = ReadBytes(MainFile());

    AddEntity("Unsaved");
    Session().Update(ProjectSession::kRecoverySeconds);

    // The recovery files finish what they were writing
    Reopen();

    REQUIRE(fs::exists(CopyOf(id)));
    REQUIRE(Session().GetOfferedRecovery());
    CHECK(Session().GetSceneAsset() == id);
    CHECK_FALSE(Session().IsSceneChanged());

    Session().RestoreRecovery();
    Session().Update(0.0f);

    CHECK_FALSE(Session().GetOfferedRecovery());
    CHECK(Session().IsSceneChanged());
    CHECK(HasEntityNamed(World(), "Unsaved"));
    CHECK(ReadBytes(MainFile()) == savedBytes);

    REQUIRE(Session().SaveAll());
    CHECK(LastRootName(Assets().SavedAsset(id)) == "Unsaved");
    CHECK_FALSE(fs::exists(CopyOf(id)));
}

TEST_CASE_METHOD(Fixture, "A copy goes once the scene is back to its file, or on closing", "[project session]")
{
    const SceneID id = MainScene();

    SECTION("Back to what the file says, by undoing")
    {
        AddEntity("Unsaved");
        Session().WriteRecovery();

        Session().Undo();
        CHECK_FALSE(Session().IsSceneChanged());
        Session().WriteRecovery();

        // Reopening finishes what was written, and removed
        Reopen();
        CHECK_FALSE(fs::exists(CopyOf(id)));
        CHECK_FALSE(Session().GetOfferedRecovery());
    }

    SECTION("It is written only while the scene is unsaved, and again when it moved")
    {
        Session().WriteRecovery();
        Reopen();
        CHECK_FALSE(fs::exists(CopyOf(id)));

        AddEntity("Unsaved");
        Session().WriteRecovery();
        AddEntity("More");
        Session().WriteRecovery();

        Reopen();
        REQUIRE(Session().GetOfferedRecovery());
        Session().RestoreRecovery();
        Session().Update(0.0f);

        CHECK(HasEntityNamed(World(), "Unsaved"));
        CHECK(HasEntityNamed(World(), "More"));
    }

    // Reopening finishes the write, and a copy that is offered was there. Restoring it makes it this session's own.
    AddEntity("Unsaved");
    Session().WriteRecovery();
    Reopen();
    REQUIRE(Session().GetOfferedRecovery());
    REQUIRE(fs::exists(CopyOf(id)));

    Session().RestoreRecovery();
    Session().Update(0.0f);
    REQUIRE(HasEntityNamed(World(), "Unsaved"));

    SECTION("Closing without saving")
    {
        int closed = 0;
        Session().RequestClose([&] { ++closed; });
        REQUIRE(Session().IsClosePending());

        Session().DiscardAllAndClose();

        CHECK(closed == 1);
        CHECK_FALSE(fs::exists(CopyOf(id)));
    }
}

TEST_CASE_METHOD(Fixture, "A scene file without ids keeps the ids it is given", "[project session]")
{
    Temp.Write("Game/assets/scenes/main.scene", R"({ "version": 1, "entities": [ { "name": "Floor" }, { "name": "Sun", "light": { "type": "directional" } } ] })");
    Reopen();

    const SceneID id = MainScene();

    SECTION("A restored copy is an unsaved change, which undoing can't take back")
    {
        AddEntity("Unsaved");
        Session().WriteRecovery();

        Reopen();
        REQUIRE(Session().GetOfferedRecovery());
        REQUIRE(fs::exists(CopyOf(id)));

        Session().RestoreRecovery();
        Session().Update(0.0f);
        REQUIRE(HasEntityNamed(World(), "Unsaved"));
        CHECK(Session().IsSceneChanged());

        // It has no step of the history that it is as saved at
        Session().Undo();
        CHECK(Session().IsSceneChanged());
    }

    SECTION("The main camera survives saving and opening again")
    {
        const ConstEntity camera = AddEntity("Camera");
        SceneEdits().Put(camera, AnyValue::Of(CameraComponent{}));
        ChangeSettings([&](SceneSettings& settings) { settings.MainCamera = CameraID(IdOf(camera)); });
        Session().Update(0.0f);
        REQUIRE(Session().SaveAll());

        Reopen();

        const EntityID main = Session().GetSettings().MainCamera;
        REQUIRE(main);

        bool found = false;

        for (auto [handle, name, identity] : World().View<NameComponent, IdComponent>().each())
        {
            if (name.Name == "Camera")
            {
                found = true;
                CHECK(identity.Id == main);
            }
        }

        CHECK(found);
    }
}

TEST_CASE_METHOD(Fixture, "Discarding a recovery copy keeps the file, and a stale one goes without asking", "[project session]")
{
    const SceneID main = MainScene();
    const SceneID other = NewScene("scenes/other.scene");
    REQUIRE(other);

    const fs::path otherFile = Created.AssetsDir() / "scenes/other.scene";
    const std::string otherBytes = ReadBytes(otherFile);

    // An hour newer than its file, as two writes close together can get the same time
    const fs::path otherCopy = Temp.Write("Game/.crimson/recovery/" + other.ToString() + ".scene",
                                          R"({ "version": 1, "entities": [ { "name": "From the copy" } ] })");
    fs::last_write_time(otherCopy, fs::last_write_time(otherFile) + std::chrono::hours(1));

    // An hour older than its file
    const fs::path mainCopy = Temp.Write("Game/.crimson/recovery/" + main.ToString() + ".scene",
                                         R"({ "version": 1, "entities": [ { "name": "Too old" } ] })");
    fs::last_write_time(mainCopy, fs::last_write_time(MainFile()) - std::chrono::hours(1));

    Session().OpenScene(other);
    Session().Update(0.0f);

    REQUIRE(Session().GetSceneAsset() == other);
    REQUIRE(Session().GetOfferedRecovery());

    Session().DiscardRecovery();
    CHECK_FALSE(Session().GetOfferedRecovery());
    CHECK_FALSE(fs::exists(otherCopy));
    CHECK_FALSE(Session().IsSceneChanged());
    CHECK_FALSE(HasEntityNamed(World(), "From the copy"));
    CHECK(ReadBytes(otherFile) == otherBytes);

    Session().OpenScene(main);
    Session().Update(0.0f);

    CHECK(Session().GetSceneAsset() == main);
    CHECK_FALSE(Session().GetOfferedRecovery());
    CHECK_FALSE(fs::exists(mainCopy));
}

TEST_CASE_METHOD(Fixture, "A copy that can't be read is kept, also from the next one", "[project session]")
{
    const SceneID id = MainScene();
    std::string text;
    std::string logged;

    SECTION("Of a newer version")
    {
        text = R"({ "version": 999, "entities": [ { "name": "From a newer editor" } ] })";
        logged = "it has version 999";
    }

    SECTION("Broken")
    {
        text = "{ not json";
        logged = "Invalid JSON";
    }

    const LogCounter errors(LogLevel::Error, logged);
    const LogCounter warnings(LogLevel::Warn, "is kept as");

    // Twice, as the first one that was kept isn't written over either
    for (int kept = 1; kept <= 2; ++kept)
    {
        const fs::path copy = Temp.Write("Game/.crimson/recovery/" + id.ToString() + ".scene", text + std::string(kept, ' '));
        fs::last_write_time(copy, fs::last_write_time(MainFile()) + std::chrono::hours(1));

        Reopen();
        REQUIRE(Session().GetOfferedRecovery());
        Session().RestoreRecovery();
        Session().Update(0.0f);

        CHECK(errors.Count() == kept);
        CHECK(warnings.Count() == kept);
        CHECK_FALSE(Session().GetOfferedRecovery());

        AddEntity("Unsaved");
        Session().WriteRecovery();

        // Reopening finishes the write
        Reopen();
        CHECK(Session().GetOfferedRecovery());
        CHECK(ReadBytes(copy).contains("Unsaved"));
    }

    CHECK(ReadBytes(CopyOf(id).string() + ".1") == text + " ");
    CHECK(ReadBytes(CopyOf(id).string() + ".2") == text + "  ");
}

TEST_CASE_METHOD(Fixture, "A copy that wasn't answered yet isn't written over", "[project session]")
{
    AddEntity("Lost");
    Session().WriteRecovery();
    Reopen();
    REQUIRE(Session().GetOfferedRecovery());

    AddEntity("Later");
    Session().WriteRecovery();
    Reopen();
    REQUIRE(Session().GetOfferedRecovery());

    Session().RestoreRecovery();
    Session().Update(0.0f);
    CHECK(HasEntityNamed(World(), "Lost"));
}

TEST_CASE_METHOD(Fixture, "A project's main scene is kept, and followed when it moves", "[project session]")
{
    const SceneID main = MainScene();
    const SceneID other = NewScene("scenes/other.scene");
    REQUIRE(other);
    CHECK_FALSE(Session().GetProjectSettings().MainScene);

    Session().SetProjectSettings({ .MainScene = other });
    CHECK(Session().GetProjectSettings().MainScene == other);

    SECTION("It is in the file, and the scene the editor opens stays the user's")
    {
        Recents.SetLastScene(Created.Root(), main);
        Open.reset();
        Open.emplace(*Project::Load(Created.Root()), GetEngineResources(), Recents, Screen, [this] { return Editing; });

        CHECK(Session().GetProjectSettings().MainScene == other);
        CHECK(Session().GetSceneAsset() == main);
    }

    SECTION("Moving the scene keeps it, with the new path")
    {
        REQUIRE(AssetEdits().Rename(other, "scenes/moved.scene"));
        Session().Update(0.0f);

        CHECK(Session().GetProjectSettings().MainScene == other);
        CHECK(MainScenePath(Created.Root()) == "scenes/moved.scene");
    }

    SECTION("A stale id is found by the path")
    {
        Project edited = *Project::Load(Created.Root());
        REQUIRE(edited.SetSettings(MainSceneSection(AssetID::Generate(), "scenes/other.scene")));

        Open.reset();
        Open.emplace(*Project::Load(Created.Root()), GetEngineResources(), Recents, Screen, [this] { return Editing; });

        CHECK(Session().GetProjectSettings().MainScene == other);
        CHECK((*Project::Load(Created.Root())).GetSettings().at("mainScene").at("guid") == AssetID(other).ToString());
    }

    SECTION("Deleting it keeps it as missing")
    {
        const LogCounter warnings(LogLevel::Warn, "main scene");

        REQUIRE(AssetEdits().Delete(other));
        Session().Update(0.0f);

        CHECK(Session().GetProjectSettings().MainScene == other);
        CHECK(Assets().Database().IsMissing(other));
        CHECK(AssetFieldText(Assets().Database(), other) == "Missing: scenes/other.scene");
        CHECK(MainScenePath(Created.Root()) == "scenes/other.scene");
        CHECK(Project::Load(Created.Root())->GetSettings().at("mainScene").at("guid") == AssetID(other).ToString());
        CHECK(warnings.Count() == 0);
    }

    SECTION("Setting none clears it, without a warning")
    {
        const LogCounter warnings(LogLevel::Warn, "main scene");

        Session().SetProjectSettings({});

        CHECK_FALSE(Session().GetProjectSettings().MainScene);
        CHECK(warnings.Count() == 0);
        CHECK_FALSE(Project::Load(Created.Root())->GetSettings().contains("mainScene"));
    }

    SECTION("Setting the same settings again leaves the file alone")
    {
        const std::string before = ReadBytes(Created.Root() / Project::kFileName);

        Session().SetProjectSettings({ .MainScene = other });

        CHECK(ReadBytes(Created.Root() / Project::kFileName) == before);
    }
}

TEST_CASE_METHOD(Fixture, "A main scene that is missing at open is kept as missing, with a warning", "[project session]")
{
    const AssetID guid = AssetID::Generate();

    Project edited = *Project::Load(Created.Root());
    REQUIRE(edited.SetSettings(MainSceneSection(guid, "scenes/gone.scene")));
    const std::string before = ReadBytes(Created.Root() / Project::kFileName);

    const LogCounter warnings(LogLevel::Warn, "main scene");
    const LogCounter errors(LogLevel::Error, "");
    Open.reset();
    Open.emplace(*Project::Load(Created.Root()), GetEngineResources(), Recents, Screen, [this] { return Editing; });

    const SceneID missing = Session().GetProjectSettings().MainScene;
    CHECK(AssetID(missing) == guid);
    CHECK(Assets().Database().IsMissing(missing));
    CHECK(AssetFieldText(Assets().Database(), missing) == "Missing: scenes/gone.scene");
    CHECK(warnings.Count() == 1);
    CHECK(errors.Count() == 0);
    CHECK(ReadBytes(Created.Root() / Project::kFileName) == before);

    SECTION("It is found again once the scene is back")
    {
        const SceneID back = NewScene("scenes/gone.scene");
        REQUIRE(back);
        Session().Update(0.0f);

        CHECK(Session().GetProjectSettings().MainScene == back);
        CHECK_FALSE(Assets().Database().IsMissing(Session().GetProjectSettings().MainScene));
        CHECK(Project::Load(Created.Root())->GetSettings().at("mainScene").at("guid") == AssetID(back).ToString());
    }
}

TEST_CASE_METHOD(Fixture, "Input actions that can't be read stay in the project file, and the other settings work", "[project session]")
{
    nlohmann::ordered_json section = MainSceneSection(MainScene(), "scenes/main.scene");
    section["input"] = input_actions::Write(input_actions::Starter());
    section["input"]["maps"][0]["actions"][0]["kind"] = "typo";

    Project edited = *Project::Load(Created.Root());
    REQUIRE(edited.SetSettings(section));
    const std::string before = ReadBytes(Created.Root() / Project::kFileName);

    const LogCounter unreadable(LogLevel::Error, "typo");
    Open.reset();
    Open.emplace(*Project::Load(Created.Root()), GetEngineResources(), Recents, Screen, [this] { return Editing; });
    CHECK_FALSE(Session().GetProjectSettings().Input);
    CHECK(Session().GetProjectSettings().MainScene == MainScene());

    // The assets changed, which reads the settings again
    const SceneID other = NewScene("scenes/other.scene");
    Session().Update(0.0f);
    CHECK(unreadable.Count() == 1);
    CHECK(ReadBytes(Created.Root() / Project::kFileName) == before);

    ProjectSettings settings = Session().GetProjectSettings();
    settings.MainScene = other;
    Session().SetProjectSettings(settings);
    CHECK(MainScenePath(Created.Root()) == "scenes/other.scene");
    CHECK(Project::Load(Created.Root())->GetSettings().at("input") == section["input"]);

    // The game has none, and not the starter's
    Session().SetPlaying(true);
    Session().Update(0.0f);
    REQUIRE(Session().GetGame());
    CHECK(unreadable.Count() == 2);
    CHECK(Session().GetGame()->Find<Input>()->ButtonName(default_actions::kJump.Id).empty());
}

TEST_CASE_METHOD(Fixture, "Physics settings that can't be read stay in the project file, and the game has the starter's", "[project session]")
{
    nlohmann::ordered_json section = MainSceneSection(MainScene(), "scenes/main.scene");
    section["physics"] = physics_settings::Write(physics_settings::Starter());
    section["physics"]["layers"][1]["id"] = "typo";

    Project edited = *Project::Load(Created.Root());
    REQUIRE(edited.SetSettings(section));

    const LogCounter unreadable(LogLevel::Error, "An id is 36 characters");
    Open.reset();
    Open.emplace(*Project::Load(Created.Root()), GetEngineResources(), Recents, Screen, [this] { return Editing; });
    CHECK_FALSE(Session().GetProjectSettings().Physics);
    CHECK(unreadable.Count() == 1);

    ProjectSettings settings = Session().GetProjectSettings();
    settings.MainScene = {};
    Session().SetProjectSettings(settings);
    CHECK(Project::Load(Created.Root())->GetSettings().at("physics") == section["physics"]);

    Session().SetPlaying(true);
    Session().Update(0.0f);
    REQUIRE(Session().GetGame());
    CHECK(unreadable.Count() == 2);
    CHECK(Session().GetGame()->Find<Physics>());
}

TEST_CASE_METHOD(Fixture, "A change of the project settings is undone and redone, in the file as well", "[project session]")
{
    const auto setGravity = [&](float gravity)
    {
        ProjectSettings settings = Session().GetProjectSettings();
        settings.Physics->Gravity.y = gravity;
        Session().SetProjectSettings(settings);
    };
    const auto gravity = [&] { return Session().GetProjectSettings().Physics->Gravity.y; };
    const auto saved = [&]
    {
        const nlohmann::ordered_json section = Project::Load(Created.Root())->GetSettings();
        return section.contains("physics") ? section.at("physics").at("gravity").at(1).get<float>() : PhysicsSettings{}.Gravity.y;
    };

    AddEntity("Before");
    setGravity(-5.0f);
    Session().Update(0.0f);
    CHECK(Session().GetHistory().UndoLabel() == "Change Project Settings");
    CHECK(saved() == -5.0f);

    // One drag is one step
    Editing = true;
    setGravity(-4.0f);
    Session().Update(0.0f);
    setGravity(-3.0f);
    Session().Update(0.0f);
    Editing = false;
    Session().Update(0.0f);
    CHECK(saved() == -3.0f);

    Session().Undo();
    CHECK(gravity() == -5.0f);
    CHECK(saved() == -5.0f);
    Session().Undo();
    CHECK(gravity() == PhysicsSettings{}.Gravity.y);
    CHECK(saved() == PhysicsSettings{}.Gravity.y);
    CHECK(HasEntityNamed(World(), "Before"));

    Session().Redo();
    Session().Redo();
    CHECK(gravity() == -3.0f);
    CHECK(saved() == -3.0f);

    // Nothing is different, so there is no step
    const uint64_t position = Session().GetHistory().Position();
    setGravity(-3.0f);
    Session().Update(0.0f);
    CHECK(Session().GetHistory().Position() == position);
}

TEST_CASE_METHOD(Fixture, "Import settings are stored and imported again after the frame", "[project session]")
{
    FakeGpuResourceManager gpu;
    AssetThumbnails thumbnails(Assets(), gpu);
    const TypePlugins plugins = MakeTypePlugins();
    EditorContext context{ .Session = Session(), .Thumbnails = thumbnails, .Plugins = plugins };

    const TextureID id = Assets().Database().Find<Texture>("textures/picture.bmp");
    REQUIRE(id);
    Session().SelectAsset(id);
    REQUIRE(Assets().Find(id));

    const auto runDeferred = [&]
    {
        for (const std::function<void()>& deferred : std::exchange(context.Deferred, {}))
            deferred();
    };

    SECTION("Applying settings changes them and imports the texture again, after the frame")
    {
        const TextureImporter edited{ .Srgb = false, .FlipY = true };
        context.ApplyImportSettings(id, AnyValue::CopyOf(ConstAnyPtr(&edited)));

        // Not in the middle of a frame, when the asset's GPU copy is in use
        REQUIRE(context.Deferred.size() == 1);
        CHECK((*Assets().FindSettings<TextureImporter>(id)) == TextureImporter{});

        runDeferred();

        CHECK_FALSE(Session().IsUnsaved(id));
        CHECK(*Assets().FindSettings<TextureImporter>(id) == edited);
        CHECK_FALSE(Assets().Get(id).Srgb);

        // One step with a name of its own, and undoing it applies the settings it replaced
        Session().Update(0.0f);
        CHECK(Session().GetHistory().UndoLabel() == "Apply Import Settings");
        CHECK_FALSE(Session().GetHistory().IsUnsaved(id));

        Session().Undo();
        CHECK(*Assets().FindSettings<TextureImporter>(id) == TextureImporter{});
    }

    SECTION("Importing it again makes its thumbnail again, between frames")
    {
        std::ignore = thumbnails.Get(id);
        thumbnails.Sync();

        const TextureHandle thumbnail = thumbnails.Get(id);
        REQUIRE(thumbnail);
        const int liveTextures = gpu.LiveTextures;

        context.Reimport(id);
        CHECK(thumbnails.Get(id).GetRaw() == thumbnail.GetRaw());

        runDeferred();
        thumbnails.Sync();

        CHECK(thumbnails.Get(id).GetRaw() != thumbnail.GetRaw());
        CHECK(gpu.LiveTextures == liveTextures);
    }

    SECTION("Applying settings makes the thumbnail again, and so does undoing it")
    {
        std::ignore = thumbnails.Get(id);
        thumbnails.Sync();

        const TextureHandle original = thumbnails.Get(id);
        REQUIRE(original);

        const TextureImporter edited{ .Srgb = false, .FlipY = true };
        context.ApplyImportSettings(id, AnyValue::CopyOf(ConstAnyPtr(&edited)));
        runDeferred();
        Session().Update(0.0f);
        thumbnails.Sync();

        const TextureHandle applied = thumbnails.Get(id);
        REQUIRE(applied);
        CHECK(applied.GetRaw() != original.GetRaw());

        Session().Undo();
        thumbnails.Sync();

        CHECK(thumbnails.Get(id).GetRaw() != applied.GetRaw());
        CHECK(gpu.LiveTextures == 1);
    }

    SECTION("An asset that is gone in the meantime is left alone")
    {
        context.ApplyImportSettings(id, AnyValue::New(TypeOf<TextureImporter>()));
        REQUIRE(AssetEdits().Delete(id));

        runDeferred();
        CHECK(Assets().Find(id) == nullptr);
    }
}

TEST_CASE_METHOD(Fixture, "Opening a scene leaves it as saved, with its instances expanded", "[project session]")
{
    Temp.Write("Game/assets/scenes/crate.scene", R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-0000000000c1", "name": "Lid" } ] })");
    Temp.Write("Game/assets/scenes/level.scene", R"({ "version": 1, "entities": [
            { "id": "00000000-0000-4000-8000-0000000000d1", "name": "Crate", "instance": "scenes/crate.scene" } ] })");
    Reopen();

    const SceneID level = Assets().Database().Find<SceneAsset>("scenes/level.scene");
    const SceneID crate = Assets().Database().Find<SceneAsset>("scenes/crate.scene");
    REQUIRE(level);

    SECTION("Nothing but what is used is imported")
    {
        // The scene it opens on is the last one, and the others are not loaded until they are used
        CHECK_FALSE(Assets().Find(level));
        CHECK_FALSE(Assets().Find(crate));
    }

    SECTION("A scene with an instance loads its source and shows what is in it")
    {
        Session().OpenScene(level);
        Session().Update(0.0f);

        REQUIRE(Session().GetSceneAsset() == level);
        CHECK_FALSE(Session().IsSceneChanged());
        CHECK(Assets().Find(crate));

        REQUIRE(UnderRoot(World()).size() == 1);
        const ConstEntity instance = Root(0);
        REQUIRE(instance.Get<RelationshipComponent>().Children.size() == 1);
        CHECK(World().GetEntity(instance.Get<RelationshipComponent>().Children[0]).Has<InstancedComponent>());
    }

    SECTION("It shows its source as it is now when opened again")
    {
        Session().OpenScene(level);
        Session().Update(0.0f);

        Session().OpenScene(MainScene());
        Session().Update(0.0f);

        Temp.Write("Game/assets/scenes/crate.scene", R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-0000000000c1", "name": "Changed" } ] })");
        REQUIRE(AssetEdits().Reimport(crate));

        Session().OpenScene(level);
        Session().Update(0.0f);

        const ConstEntity instance = Root(0);
        REQUIRE(instance.Get<RelationshipComponent>().Children.size() == 1);
        CHECK(World().GetEntity(instance.Get<RelationshipComponent>().Children[0]).Get<NameComponent>().Name == "Changed");
    }
}

TEST_CASE_METHOD(Fixture, "A camera inside an instance can be the main camera", "[project session]")
{
    Temp.Write("Game/assets/scenes/player.scene", R"({ "version": 1, "entities": [
            { "id": "00000000-0000-4000-8000-0000000000c1", "name": "Head", "children": [ { "id": "00000000-0000-4000-8000-0000000000c2", "name": "Eyes", "camera": {} } ] } ] })");
    Temp.Write("Game/assets/scenes/level.scene", R"({ "version": 1, "entities": [
            { "id": "00000000-0000-4000-8000-0000000000d1", "name": "Fallback", "camera": {} },
            { "id": "00000000-0000-4000-8000-0000000000d2", "name": "Player 1", "instance": "scenes/player.scene" },
            { "id": "00000000-0000-4000-8000-0000000000d3", "name": "Player 2", "instance": "scenes/player.scene" } ] })");
    Reopen();

    const SceneID level = Assets().Database().Find<SceneAsset>("scenes/level.scene");
    Session().OpenScene(level);
    Session().Update(0.0f);

    const auto child = [&](ConstEntity entity) { return World().GetEntity(entity.Get<RelationshipComponent>().Children.at(0)); };
    const auto eyes = [&](size_t player) { return child(child(Root(player))); };
    const auto main = [&] { return FindMainCamera(World(), Session().GetSettings().MainCamera); };

    CHECK(main() == Root(0));

    ChangeSettings([&](SceneSettings& settings) { settings.MainCamera = CameraID(IdOf(eyes(2))); });
    CHECK(main() == eyes(2));

    REQUIRE(Session().SaveAll());
    Reopen();
    Session().OpenScene(level);
    Session().Update(0.0f);
    CHECK(main() == eyes(2));

    // Without the instance it is the first camera, as when the camera itself is deleted
    SceneEdits().Destroy(Root(2));
    Session().Update(0.0f);
    CHECK(main() == Root(0));

    Session().Undo();
    CHECK(main() == eyes(2));
}

TEST_CASE_METHOD(Fixture, "Selecting an asset loads it", "[project session]")
{
    const TextureID id = Assets().Database().Find<Texture>("textures/picture.bmp");
    REQUIRE(id);
    REQUIRE_FALSE(Assets().Find(id));

    Session().SelectAsset(id);
    CHECK(Assets().Find(id));
}

TEST_CASE_METHOD(Fixture, "The open scene changed on disk shows the file, with a fresh history", "[project session]")
{
    Temp.Write("Game/assets/scenes/crate.scene", R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-0000000000c1", "name": "Lid" } ] })");
    Temp.Write("Game/assets/scenes/level.scene", R"({ "version": 1, "entities": [
            { "id": "00000000-0000-4000-8000-0000000000d1", "name": "Crate", "instance": "scenes/crate.scene" } ] })");
    Reopen();

    const SceneID level = Assets().Database().Find<SceneAsset>("scenes/level.scene");
    REQUIRE(level);
    Session().OpenScene(level);
    Session().Update(0.0f);
    REQUIRE(Session().GetSceneAsset() == level);

    // A step and a selection, both of the content the file replaces
    Session().SelectEntity(AddEntity("Added"));
    REQUIRE(Session().SaveAll());
    REQUIRE(Session().GetHistory().CanUndo());

    const fs::path file = Created.AssetsDir() / "scenes/level.scene";
    Temp.Write("Game/assets/scenes/level.scene", R"({ "version": 1, "entities": [
            { "id": "00000000-0000-4000-8000-0000000000d2", "name": "Barrel" },
            { "id": "00000000-0000-4000-8000-0000000000d1", "name": "Crate", "instance": "scenes/crate.scene" } ] })");
    fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(2));

    Session().ReimportChanged();

    CHECK_FALSE(Session().GetSelected());
    CHECK_FALSE(Session().GetHistory().CanUndo());
    CHECK_FALSE(Session().GetHistory().CanRedo());
    CHECK_FALSE(Session().IsSceneChanged());

    CHECK(HasEntityNamed(World(), "Barrel"));
    CHECK_FALSE(HasEntityNamed(World(), "Added"));

    REQUIRE(UnderRoot(World()).size() == 2);
    const ConstEntity instance = Root(1);
    REQUIRE(instance.Get<RelationshipComponent>().Children.size() == 1);
    CHECK(World().GetEntity(instance.Get<RelationshipComponent>().Children[0]).Has<InstancedComponent>());

    // The scene the file replaced reports to the history again, so an edit of it is one step of its own
    AddEntity("After");
    REQUIRE(Session().GetHistory().CanUndo());
    Session().Undo();
    CHECK_FALSE(HasEntityNamed(World(), "After"));
    CHECK(HasEntityNamed(World(), "Barrel"));
    CHECK_FALSE(Session().GetHistory().CanUndo());
}

namespace
{
    // A scene with one entity that uses a material of an .obj's .mtl, and the model
    struct ModelScene : Fixture
    {
        SceneID Model;
        AssetID Plain;
        EntityID CrateId = EntityID::FromString("00000000-0000-4000-8000-0000000000e1");

        ModelScene()
        {
            Temp.Write("Game/assets/model/model.obj", "mtllib model.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl plain\nf 1 2 3\n");
            Temp.Write("Game/assets/model/model.mtl", "newmtl plain\nKd 1 0 0\n");
            Temp.Write("Game/assets/scenes/model.scene", R"({ "version": 1, "entities": [
                { "id": "00000000-0000-4000-8000-0000000000e1", "name": "Crate", "meshRenderer": { "materials": [ "model/model.obj#plain" ] } } ] })");
            Reopen();

            Model = Assets().Database().Find<SceneAsset>("scenes/model.scene");
            Plain = Assets().Database().FindId("model/model.obj#plain");
            Session().OpenScene(Model);
            Session().Update(0.0f);
        }

        ConstEntity Crate() { return World().FindEntity(CrateId); }

        AssetID UsedMaterial() { return Crate().Get<MeshRendererComponent>().MaterialAssets.at(0); }
    };
}

TEST_CASE_METHOD(ModelScene, "Extracting a material the scene uses leaves the scene and its undo steps on the sub-asset", "[project session]")
{
    REQUIRE(Session().GetSceneAsset() == Model);
    REQUIRE(Plain);
    REQUIRE(UsedMaterial() == Plain);

    // A step that holds the entity as it was, with the material the model makes
    Session().SelectEntity(Crate());
    Session().Update(0.0f);
    SceneEdits().Edit<TransformComponent>(Crate(), [&](TransformComponent& c) { c.Position.x += 1.0f; });
    Session().Update(0.0f);
    REQUIRE(Session().GetHistory().CanUndo());

    const AssetID extracted = AssetEdits().Extract(Plain, "model/plain.mat");
    REQUIRE(extracted);
    Session().Update(0.0f);

    // The sub-asset is still there, and the scene still uses it
    CHECK(Assets().Database().GetInfo(Plain));
    CHECK(UsedMaterial() == Plain);

    SECTION("Undoing the step brings back the entity with the sub-asset it had")
    {
        Session().Undo();

        CHECK(Crate().Get<TransformComponent>().Position.x == 0.0f);
        CHECK(UsedMaterial() == Plain);
        CHECK(Assets().Database().GetInfo(UsedMaterial()));

        // The extraction wasn't a step of its own
        CHECK_FALSE(Session().GetHistory().CanUndo());

        Session().Redo();

        CHECK(Crate().Get<TransformComponent>().Position.x == 1.0f);
        CHECK(UsedMaterial() == Plain);
    }
}

TEST_CASE_METHOD(ModelScene, "Extracting what was recorded and not made a step yet is no edit", "[project session]")
{
    Session().SelectEntity(Crate());
    Session().Update(0.0f);
    REQUIRE_FALSE(Session().GetHistory().CanUndo());

    const AssetID extracted = AssetEdits().Extract(Plain, "model/plain.mat");
    REQUIRE(extracted);

    // Without an update in between, which is what a step is made on
    Session().Update(0.0f);

    CHECK(UsedMaterial() == Plain);
    CHECK_FALSE(Session().GetHistory().CanUndo());
    CHECK_FALSE(Session().IsSceneChanged());
}

TEST_CASE_METHOD(ModelScene, "The sub-asset that is selected stays selected once it is extracted", "[project session]")
{
    Session().SelectAsset(Plain);
    REQUIRE(Session().GetSelectedAsset() == Plain);

    const AssetID extracted = AssetEdits().Extract(Plain, "model/plain.mat");
    REQUIRE(extracted);
    Session().Update(0.0f);

    CHECK(Session().GetSelectedAsset() == Plain);
    CHECK(Assets().Database().GetInfo(Plain));
}

TEST_CASE_METHOD(ModelScene, "What an instance shows stays the sub-asset once its source's material is extracted", "[project session]")
{
    Temp.Write("Game/assets/scenes/prop.scene", R"({ "version": 1, "entities": [
        { "id": "00000000-0000-4000-8000-0000000000e2", "name": "Lid", "meshRenderer": { "materials": [ "model/model.obj#plain" ] } } ] })");
    Temp.Write("Game/assets/scenes/holder.scene", R"({ "version": 1, "entities": [
        { "id": "00000000-0000-4000-8000-0000000000e3", "name": "Prop", "instance": "scenes/prop.scene" } ] })");
    AssetEdits().Refresh();

    Session().OpenScene(Assets().Database().Find<SceneAsset>("scenes/holder.scene"));
    Session().Update(0.0f);

    // The entities of the instance, which the scene doesn't own
    const auto shown = [&]
    {
        std::vector<AssetID> materials;

        for (const auto [handle, renderer] : World().View<MeshRendererComponent, InstancedComponent>().each())
        {
            for (const MaterialID material : renderer.MaterialAssets)
                materials.push_back(material);
        }

        return materials;
    };

    REQUIRE(shown() == std::vector{ Plain });

    const AssetID extracted = AssetEdits().Extract(Plain, "model/plain.mat");
    REQUIRE(extracted);
    Session().Update(0.0f);

    CHECK(shown() == std::vector{ Plain });
    CHECK_FALSE(Session().IsSceneChanged());
}

TEST_CASE_METHOD(Fixture, "Discarding the changes on closing opens the scene again from its asset", "[project session]")
{
    AddEntity("Unsaved");
    Session().SelectEntity(Root(0));

    int closed = 0;
    Session().RequestClose([&] { ++closed; });
    REQUIRE(Session().IsClosePending());

    Session().DiscardAllAndClose();

    CHECK(closed == 1);
    CHECK_FALSE(HasEntityNamed(World(), "Unsaved"));
    CHECK_FALSE(Session().GetSelected());
    CHECK_FALSE(Session().IsSceneChanged());
    CHECK_FALSE(Session().GetHistory().CanUndo());
}

TEST_CASE_METHOD(Fixture, "What a step makes the scene refer to is loaded, though the scene's asset doesn't refer to it", "[project session]")
{
    Temp.Write("Game/assets/meshes/triangle.obj", "v 0 0 0\nv 1 0 0\nv 0 2 0\nf 1 2 3\n");
    Reopen();

    const MeshID mesh = Assets().Database().Find<Mesh>("meshes/triangle.obj");
    REQUIRE(mesh);
    CHECK_FALSE(Assets().Find(mesh));

    SECTION("An edit")
    {
        const ConstEntity thing = AddEntity("Thing");
        SceneEdits().Put(thing, AnyValue::Of(MeshRendererComponent{ .MeshAsset = mesh }));
        Session().Update(0.0f);

        CHECK(Assets().Find(mesh));
    }

    SECTION("A recovered copy")
    {
        const ConstEntity thing = AddEntity("Thing");
        SceneEdits().Put(thing, AnyValue::Of(MeshRendererComponent{ .MeshAsset = mesh }));
        Session().Update(0.0f);
        Session().WriteRecovery();

        Reopen();
        REQUIRE(Session().GetOfferedRecovery());
        CHECK_FALSE(Assets().Find(mesh));

        Session().RestoreRecovery();
        Session().Update(0.0f);

        CHECK(Assets().Find(mesh));
    }
}

namespace
{
    // A scene with a change of its own that its file is changed under, which was seen
    struct ChangedUnder : Fixture
    {
        SceneID Id = MainScene();

        ChangedUnder()
        {
            AddEntity("Mine");
            ChangeFile(R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-0000000000f1", "name": "Theirs" } ] })");
        }

        // Each change is later than the one before, as what was read is told apart by its time
        void ChangeFile(std::string_view text, int seconds = 2)
        {
            Temp.Write("Game/assets/scenes/main.scene", text);
            fs::last_write_time(MainFile(), fs::last_write_time(MainFile()) + std::chrono::seconds(seconds));

            Session().ReimportChanged();
        }
    };
}

TEST_CASE_METHOD(ChangedUnder, "A scene file that changes under unsaved changes asks, and shows nothing of the file until answered", "[project session]")
{
    CHECK(Session().IsReloadPending());
    CHECK(HasEntityNamed(World(), "Mine"));
    CHECK_FALSE(HasEntityNamed(World(), "Theirs"));
    CHECK(Session().IsSceneChanged());

    // Another change of the file is the same question
    ChangeFile(R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-0000000000f2", "name": "Others" } ] })", 4);

    CHECK(Session().IsReloadPending());
    CHECK(HasEntityNamed(World(), "Mine"));
    CHECK_FALSE(HasEntityNamed(World(), "Others"));
    CHECK(Session().IsSceneChanged());
}

TEST_CASE_METHOD(ChangedUnder, "Reloading drops the changes, and the scene is as the file says", "[project session]")
{
    Session().ReloadScene();

    CHECK_FALSE(Session().IsReloadPending());
    CHECK_FALSE(HasEntityNamed(World(), "Mine"));
    CHECK(HasEntityNamed(World(), "Theirs"));
    CHECK_FALSE(Session().IsSceneChanged());
    CHECK_FALSE(Session().GetHistory().CanUndo());
    CHECK(WrittenScene(Assets(), World()) == Assets().WriteAsset<SceneAsset>(Assets().Get(Id)));
}

TEST_CASE_METHOD(ChangedUnder, "Keeping the changes keeps the scene changed, and saving writes over the file", "[project session]")
{
    Session().KeepSceneEdits();

    CHECK_FALSE(Session().IsReloadPending());
    CHECK(HasEntityNamed(World(), "Mine"));

    // Where it was saved isn't what the file says now
    Session().Undo();
    CHECK_FALSE(HasEntityNamed(World(), "Mine"));
    CHECK(Session().IsSceneChanged());

    Session().Redo();
    REQUIRE(Session().SaveAll());
    CHECK_FALSE(Session().IsSceneChanged());
    CHECK(ReadBytes(MainFile()).find("Mine") != std::string::npos);
    CHECK(ReadBytes(MainFile()).find("Theirs") == std::string::npos);
}

TEST_CASE_METHOD(Fixture, "A scene file that changes under a scene without changes is shown at once", "[project session]")
{
    const SceneID id = MainScene();
    Temp.Write("Game/assets/scenes/main.scene", R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-0000000000f1", "name": "Theirs" } ] })");
    fs::last_write_time(MainFile(), fs::last_write_time(MainFile()) + std::chrono::seconds(2));

    Session().ReimportChanged();

    CHECK_FALSE(Session().IsReloadPending());
    CHECK(HasEntityNamed(World(), "Theirs"));
    CHECK_FALSE(Session().IsSceneChanged());
}

TEST_CASE_METHOD(Fixture, "A file that changes under an edit doesn't replace it, while it is held too", "[project session]")
{
    const MaterialID id = Assets().Database().Find<Material>("materials/floor.mat");

    // A field that is being dragged, whose edit isn't a step yet
    Editing = true;
    AssetEdits().Edit(id, [](Material& asset) { asset.Vectors["Color"] = { 0.0f, 1.0f, 0.0f, 1.0f }; });
    Session().Update(0.0f);
    REQUIRE_FALSE(Session().GetHistory().CanUndo());

    const fs::path file = Created.AssetsDir() / "materials/floor.mat";
    Temp.Write("Game/assets/materials/floor.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "floats": { "Roughness": 0.25 } })");
    fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(2));

    const LogCounter warnings(LogLevel::Warn, "materials/floor.mat");
    Session().ReimportChanged();

    CHECK(warnings.Count() == 1);
    CHECK(Assets().Get(id).Vectors.contains("Color"));
    CHECK_FALSE(Assets().Get(id).Floats.contains("Roughness"));
    CHECK(Session().IsUnsaved(id));

    Editing = false;
    Session().Update(0.0f);
    CHECK(Session().GetHistory().CanUndo());
    CHECK(Session().IsUnsaved(id));
}

namespace
{
    // The floor's material, which is changed here and in another program
    struct MaterialFile : Fixture
    {
        static constexpr glm::vec4 kGreen{ 0.0f, 1.0f, 0.0f, 1.0f };
        static constexpr glm::vec4 kBlue{ 0.0f, 0.0f, 1.0f, 1.0f };

        MaterialID Id = Assets().Database().Find<Material>("materials/floor.mat");
        fs::path File = Created.AssetsDir() / "materials/floor.mat";

        // A step that gives it the color
        void Paint(const glm::vec4& color)
        {
            REQUIRE(AssetEdits().Edit(Id, [&](Material& asset) { asset.Vectors["Color"] = color; }));
            Session().Update(0.0f);
        }

        // Each change is later than the one before, as what was read is told apart by its time
        void ChangeFile(std::string_view text)
        {
            const fs::file_time_type before = fs::last_write_time(File);
            Temp.Write("Game/assets/materials/floor.mat", text);
            fs::last_write_time(File, before + std::chrono::seconds(2));

            Session().ReimportChanged();
        }

        // What another program makes of it, which has no color
        void ChangeRoughness(float roughness)
        {
            ChangeFile(R"({ "shader": "engine/shaders/S_Lit.hlsl", "floats": { "Roughness": )" + std::to_string(roughness) + " } }");
        }

        bool IsPainted(const glm::vec4& color)
        {
            const auto& vectors = Assets().Get(Id).Vectors;
            const auto found = vectors.find("Color");
            return found != vectors.end() && found->second == color;
        }

        bool HasRoughness(float roughness)
        {
            const auto& floats = Assets().Get(Id).Floats;
            const auto found = floats.find("Roughness");
            return found != floats.end() && found->second == roughness;
        }

        // The file changes once more, which must leave an unsaved asset as it is
        void CheckKept(const glm::vec4& color)
        {
            CHECK(Session().IsUnsaved(Id));
            CHECK(Session().GetHistory().HasUnsaved());

            const LogCounter warnings(LogLevel::Warn, "materials/floor.mat");
            ChangeRoughness(0.75f);
            CHECK(warnings.Count() == 1);
            CHECK(IsPainted(color));
        }
    };
}

TEST_CASE_METHOD(MaterialFile, "A step from before a file was read again leaves its asset unsaved", "[project session]")
{
    Paint(kGreen);
    REQUIRE(Session().SaveAll());

    ChangeRoughness(0.25f);
    REQUIRE(HasRoughness(0.25f));
    REQUIRE_FALSE(Session().IsUnsaved(Id));

    SECTION("Undone and redone, it is the old edit and not what the file says")
    {
        Session().Undo();
        CHECK(Session().IsUnsaved(Id));

        Session().Redo();
        REQUIRE(IsPainted(kGreen));
        CheckKept(kGreen);
    }

    SECTION("Saved with nothing done since, too")
    {
        REQUIRE(Session().Save(Id));

        Session().Undo();
        Session().Redo();
        REQUIRE(IsPainted(kGreen));
        CheckKept(kGreen);
    }

    SECTION("A step from after it leads back to what the file says")
    {
        Paint(kBlue);
        CHECK(Session().IsUnsaved(Id));

        Session().Undo();
        CHECK(HasRoughness(0.25f));
        CHECK_FALSE(Session().IsUnsaved(Id));

        // Through the older one and back, the newer one still does
        Session().Undo();
        CHECK(Session().IsUnsaved(Id));
        Session().Redo();
        CHECK(Session().IsUnsaved(Id));
        Session().Redo();
        Session().Undo();
        CHECK(HasRoughness(0.25f));
        CHECK_FALSE(Session().IsUnsaved(Id));
    }

    SECTION("Saved after the undo, it is as saved there")
    {
        Session().Undo();
        REQUIRE(Session().SaveAll());
        CHECK_FALSE(Session().IsUnsaved(Id));

        Session().Redo();
        CHECK(Session().IsUnsaved(Id));
        Session().Undo();
        CHECK_FALSE(Session().IsUnsaved(Id));
    }
}

TEST_CASE_METHOD(MaterialFile, "An asset whose file changed under its edit is unsaved until it is saved, whatever is undone", "[project session]")
{
    SECTION("An edit that is undone")
    {
        Paint(kGreen);
        ChangeRoughness(0.25f);
        REQUIRE(IsPainted(kGreen));

        Session().Undo();
        CHECK_FALSE(IsPainted(kGreen));
    }

    SECTION("An edit that is put back before it is let go, which is no step")
    {
        const Material original = Assets().Get(Id);

        Editing = true;
        AssetEdits().Edit(Id, [](Material& asset) { asset.Vectors["Color"] = kGreen; });
        ChangeRoughness(0.25f);
        AssetEdits().Edit(Id, [&](Material& asset) { asset = original; });

        Editing = false;
        Session().Update(0.0f);
        REQUIRE_FALSE(Session().GetHistory().CanUndo());
    }

    REQUIRE_FALSE(HasRoughness(0.25f));
    CHECK(Session().IsUnsaved(Id));

    REQUIRE(Session().SaveAll());
    CHECK_FALSE(Session().IsUnsaved(Id));
}

TEST_CASE_METHOD(MaterialFile, "A step from before a file went and came back leaves its asset unsaved", "[project session]")
{
    Paint(kGreen);
    REQUIRE(Session().SaveAll());

    const fs::path meta = File.string() + ".meta";
    const fs::path away = Temp.Path() / "away.mat";
    const fs::path awayMeta = Temp.Path() / "away.mat.meta";

    const auto takeAway = [&]
    {
        fs::rename(File, away);
        fs::rename(meta, awayMeta);
        AssetEdits().Refresh();
        Session().Update(0.0f);
        REQUIRE_FALSE(Assets().Find(Id));
    };

    const auto putBack = [&]
    {
        fs::rename(away, File);
        fs::rename(awayMeta, meta);
        AssetEdits().Refresh();
        Session().Update(0.0f);
        REQUIRE(IsPainted(kGreen));
        REQUIRE_FALSE(Session().IsUnsaved(Id));
    };

    SECTION("Undone once it is back")
    {
        takeAway();
        putBack();

        Session().Undo();
        CHECK_FALSE(IsPainted(kGreen));
        CHECK(Session().IsUnsaved(Id));

        Session().Redo();
        CheckKept(kGreen);
    }

    SECTION("Undone while it is gone, which changes nothing, so there is nothing to save")
    {
        takeAway();

        Session().Undo();
        CHECK_FALSE(Session().GetHistory().HasUnsaved());
        CHECK(Session().SaveAll());

        putBack();
    }
}

TEST_CASE_METHOD(MaterialFile, "Discarding an edit whose file can't be read leaves it unsaved", "[project session]")
{
    const LogCounter errors(LogLevel::Error, "materials/floor.mat");
    const SceneID other = NewScene("scenes/other.scene");
    Paint(kGreen);
    ChangeFile("{ not json");

    Session().OpenScene(other);
    REQUIRE(Session().IsClosePending());
    Session().DiscardAllAndClose();
    Session().Update(0.0f);

    REQUIRE(Session().GetSceneAsset() == other);
    REQUIRE(errors.Count() > 0);
    REQUIRE(IsPainted(kGreen));
    CHECK(Session().IsUnsaved(Id));
}

TEST_CASE_METHOD(ChangedUnder, "Undoing the changes of a scene whose file changed leaves it unsaved before that is answered", "[project session]")
{
    Session().Undo();

    CHECK_FALSE(HasEntityNamed(World(), "Mine"));
    CHECK(Session().IsReloadPending());
    CHECK(Session().IsSceneChanged());
}

TEST_CASE("The session gives what it has only to be read", "[project session]")
{
    STATIC_REQUIRE(std::same_as<decltype(std::declval<ProjectSession&>().GetScene()), const Scene&>);
    STATIC_REQUIRE(std::same_as<decltype(std::declval<ProjectSession&>().GetAssets()), const AssetManager&>);
    STATIC_REQUIRE(std::same_as<decltype(std::declval<ProjectSession&>().GetHistory()), const crimson::editor::EditHistory&>);
    STATIC_REQUIRE(std::same_as<decltype(std::declval<ProjectSession&>().GetSelected()), ConstEntity>);
    STATIC_REQUIRE(std::same_as<decltype(std::declval<ProjectSession&>().GetPlayMode()), const crimson::editor::PlayMode&>);
}

namespace
{
    // What a game's code could do to the scene
    class MovesAll : public crimson::Behaviour
    {
    public:
        void BeforePhysics() override
        {
            SceneEntities& entities = *GetEntity().GetEntities();
            for (const entt::entity entity : std::as_const(entities).View<TransformComponent>())
                entities.Patch<TransformComponent>(entity, [](TransformComponent& value) { value.Position.x += 1.0f; });
        }
    };

    void Describe(BehaviourBuilder<MovesAll>& moves) { moves.Named("movesAll", "Moves All"); }

    // What the game's code is told
    class Watcher : public crimson::Behaviour
    {
    public:
        int Steps = 0;
        bool Jumped = false;

        void BeforePhysics() override
        {
            ++Steps;
            Jumped = Jumped || m_input->Pressed(default_actions::kJump);
        }
    private:
        const Input* m_input = nullptr;

        friend void Describe(BehaviourBuilder<Watcher>& watcher) { watcher.Named("watcher", "Watcher").Inject(&Watcher::m_input); }
    };

    struct PlayFixture : Fixture
    {
        void Play()
        {
            Session().SetPlaying(true);
            Session().Update(0.0f);
            REQUIRE(Session().GetPlayMode().IsPlaying());
        }

        void Stop()
        {
            Session().SetPlaying(false);
            Session().Update(0.0f);
            REQUIRE_FALSE(Session().GetPlayMode().IsPlaying());
        }

        // Under the open scene's top, which while playing isn't the root
        ConstEntity UnderTop(size_t index) { return World().GetEntity(Session().GetTop().Get<RelationshipComponent>().Children.at(index)); }

        MaterialID Floor() { return Assets().Database().Find<Material>("materials/floor.mat"); }
        ShaderID FloorShader() { return Assets().Get(Floor()).Shader; }

        void SetFloorShader(std::string_view shader)
        {
            AssetEdits().Edit(Floor(), [&](Material& material) { material.Shader = Assets().Database().Find<Shader>(shader); });
            Session().Update(0.0f);
        }
    };
}

TEST_CASE_METHOD(PlayFixture, "Stop brings back the scene and its history as they were before Play", "[project session][play]")
{
    AddEntity("First");
    AddEntity("Second");
    Session().Undo();

    const std::string before = WrittenScene(Assets(), World());
    const uint64_t position = Session().GetHistory().Position();
    const std::string redo(Session().GetHistory().RedoLabel());

    Play();
    CHECK(Session().GetTop().Get<IdComponent>().Id != World().GetRoot().Get<IdComponent>().Id);
    CHECK_FALSE(Session().GetHistory().CanUndo());
    CHECK_FALSE(Session().GetHistory().CanRedo());
    CHECK(Session().IsSceneChanged());

    // Added to the running game, as in the Inspector
    SceneEdits().Put(UnderTop(0), AnyValue::New(TypeOf<MovesAll>()));
    Session().RunGame(0.1f, {});
    CHECK(UnderTop(0).Get<TransformComponent>().Position.x > 0.0f);

    SceneEdits().Edit<TransformComponent>(UnderTop(0), [](TransformComponent& c) { c.Scale = glm::vec3(2.0f); });
    SceneEdits().Create("Added", Session().GetTop());
    SceneEdits().Destroy(UnderTop(1));
    Session().Update(0.0f);
    CHECK_FALSE(Session().GetHistory().CanUndo());

    Stop();

    CHECK(WrittenScene(Assets(), World()) == before);
    CHECK(Session().IsSceneChanged());
    CHECK(Session().GetHistory().Position() == position);
    CHECK(Session().GetHistory().RedoLabel() == redo);
    CHECK(Session().GetHistory().CanUndo());
}

TEST_CASE_METHOD(PlayFixture, "A crate falls while playing and is where it was after Stop", "[project session][play]")
{
    const ConstEntity crate = AddEntity("Crate");
    const EntityID id = IdOf(crate);
    SceneEdits().Put(crate, AnyValue::Of(ColliderComponent{}));
    SceneEdits().Put(crate, AnyValue::Of(RigidBodyComponent{}));
    SceneEdits().Edit<TransformComponent>(crate, [](TransformComponent& c) { c.Position.y = 3.0f; });

    const ConstEntity floor = AddEntity("Ground");
    SceneEdits().Put(floor, AnyValue::Of(ColliderComponent{ .Shape = { .Size = glm::vec3(10.0f, 1.0f, 10.0f) } }));
    Session().Update(0.0f);

    const auto height = [&] { return World().FindEntity(id).Get<TransformComponent>().Position.y; };

    Play();
    for (int frame = 0; frame < 150; ++frame)
        Session().RunGame(1.0f / 60.0f, {});
    CHECK(height() < 1.05f);
    CHECK(height() > 0.95f);

    Stop();
    CHECK(height() == 3.0f);
}

TEST_CASE_METHOD(PlayFixture, "A body that is dragged while playing goes along, and what physics does goes on from there", "[project session][play]")
{
    const bool isKinematic = GENERATE(false, true);
    CAPTURE(isKinematic);

    // Under one that is moved, turned and scaled, so its place in the world is another one than in its Transform
    const ConstEntity shelf = AddEntity("Shelf");
    SceneEdits().Edit<TransformComponent>(shelf, [](TransformComponent& c)
    {
        c.Position = { 5.0f, 1.0f, 0.0f };
        c.Rotation = glm::angleAxis(0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
        c.Scale = glm::vec3(2.0f);
    });
    const ConstEntity crate = SceneEdits().Create("Crate", shelf);
    const EntityID id = IdOf(crate);
    SceneEdits().Put(crate, AnyValue::Of(ColliderComponent{}));
    SceneEdits().Put(crate, AnyValue::Of(RigidBodyComponent{ .Kinematic = isKinematic }));
    Session().Update(0.0f);

    const LogCounter errors(LogLevel::Error, "[Physics]");
    constexpr float kFrame = 1.0f / 144.0f;
    const auto position = [&] { return World().FindEntity(id).Get<TransformComponent>().Position; };

    Play();
    for (int frame = 0; frame < 20; ++frame)
        Session().RunGame(kFrame, {});

    // Between two frames, as the gizmo and the Inspector do
    glm::vec3 dragged(0.0f, 3.0f, 0.0f);
    for (int frame = 0; frame < 60; ++frame)
    {
        dragged.x += 0.05f;
        SceneEdits().Edit<TransformComponent>(World().FindEntity(id), [&](TransformComponent& c) { c.Position = dragged; });
        CHECK(glm::distance(position(), dragged) < 0.0001f);

        // It falls on for up to a step in the frame, with the speed it has by then
        Session().RunGame(kFrame, {});
        CHECK(std::abs(position().x - dragged.x) < 0.0001f);
        CHECK(std::abs(position().y - dragged.y) < 0.1f);
    }

    for (int frame = 0; frame < 30; ++frame)
        Session().RunGame(kFrame, {});
    CHECK(std::abs(position().x - dragged.x) < 0.0001f);
    if (isKinematic)
        CHECK(std::abs(position().y - dragged.y) < 0.0001f);
    else
        CHECK(position().y < 2.5f);

    // Paused, it is there at once and stays
    Session().SetPaused(true);
    SceneEdits().Edit<TransformComponent>(World().FindEntity(id), [](TransformComponent& c) { c.Position = { 1.0f, 2.0f, 3.0f }; });
    Session().RunGame(kFrame, {});
    CHECK(glm::distance(position(), { 1.0f, 2.0f, 3.0f }) < 0.0001f);

    CHECK(errors.Count() == 0);
    Stop();
    CHECK(position() == glm::vec3(0.0f));
}

TEST_CASE_METHOD(PlayFixture, "The project settings that are changed while playing stay, and are undone after Stop", "[project session][play]")
{
    Play();
    ProjectSettings settings = Session().GetProjectSettings();
    settings.Physics->Gravity.y = -1.0f;
    Session().SetProjectSettings(settings);
    Session().Update(0.0f);
    CHECK(Session().GetHistory().CanUndo());

    Stop();
    CHECK(Session().GetProjectSettings().Physics->Gravity.y == -1.0f);

    Session().Undo();
    CHECK(*Session().GetProjectSettings().Physics == physics_settings::Starter());
    CHECK_FALSE(Session().GetHistory().CanUndo());
}

TEST_CASE_METHOD(PlayFixture, "An asset's edits are undone back to Play while playing, and further after Stop", "[project session][play]")
{
    const ShaderID lit = FloorShader();
    SetFloorShader("engine/shaders/S_Unlit.hlsl");
    const ShaderID unlit = FloorShader();
    AddEntity("Before");

    Play();
    SetFloorShader("engine/shaders/S_Lit.hlsl");

    Session().Undo();
    CHECK(FloorShader() == unlit);
    CHECK_FALSE(Session().GetHistory().CanUndo());
    Session().Redo();
    CHECK(FloorShader() == lit);

    Stop();
    CHECK(FloorShader() == lit);
    CHECK(HasEntityNamed(World(), "Before"));

    Session().Undo();
    CHECK(FloorShader() == unlit);
    Session().Undo();
    CHECK_FALSE(HasEntityNamed(World(), "Before"));
    Session().Undo();
    CHECK(FloorShader() == lit);
    CHECK_FALSE(Session().IsSceneChanged());
}

TEST_CASE_METHOD(PlayFixture, "Saving while playing writes the assets and the edited scene", "[project session][play]")
{
    AddEntity("Edited");

    Play();
    SceneEdits().Create("Running", Session().GetTop());
    SetFloorShader("engine/shaders/S_Unlit.hlsl");

    REQUIRE(Session().SaveAll());
    CHECK(LastRootName(Assets().SavedAsset(MainScene())) == "Edited");
    CHECK_FALSE(Session().IsSceneChanged());
    CHECK_FALSE(Session().IsUnsaved(Floor()));

    Stop();
    CHECK_FALSE(Session().IsSceneChanged());
    CHECK_FALSE(Session().IsUnsaved(Floor()));

    // The material's step, then the entity's
    Session().Undo();
    CHECK(Session().IsUnsaved(Floor()));
    Session().Undo();
    CHECK(Session().IsSceneChanged());
}

TEST_CASE_METHOD(PlayFixture, "The same entity stays selected over Play and Stop, and the camera that is looked through", "[project session][play]")
{
    const ConstEntity camera = AddEntity("Camera");
    SceneEdits().Put(camera, AnyValue::Of(CameraComponent{}));
    const EntityID id = IdOf(camera);
    Session().SelectEntity(camera);

    editor::EditorCamera editorCamera(glm::vec3(0.0f), 70.0f, 1.0f);
    crimson::editor::SceneView view(editorCamera, 1.0f);
    view.LookThrough(camera);

    Play();
    view.Update(World());
    REQUIRE(Session().GetSelected());
    CHECK(IdOf(Session().GetSelected()) == id);
    CHECK(Session().GetSelected() != camera);
    CHECK(view.GetLookThrough(World()) == Session().GetSelected());

    SECTION("And back")
    {
        Stop();
        view.Update(World());
        CHECK(Session().GetSelected() == camera);
        CHECK(view.GetLookThrough(World()) == camera);
    }

    SECTION("Nothing for one that only the game had")
    {
        Session().SelectEntity(SceneEdits().Create("Running", Session().GetTop()));
        REQUIRE(Session().GetSelected());
        Stop();
        CHECK_FALSE(Session().GetSelected());
    }
}

TEST_CASE_METHOD(PlayFixture, "Pause runs nothing, Step runs one fixed step, and the input reaches a behaviour", "[project session][play]")
{
    Play();
    SceneEdits().Put(Session().GetTop(), AnyValue::New(TypeOf<Watcher>()));
    const Watcher& seen = Session().GetTop().Get<Watcher>();

    WindowInput input;
    KeyPressEvent press(KeyPosition::Space, Key::Space, KeyModifiers::None, false);
    input.OnEvent(press);
    input.Update();

    Session().SetPaused(true);
    Session().RunGame(1.0f, input);
    CHECK(seen.Steps == 0);

    Session().Step();
    Session().RunGame(1.0f, input);
    Session().RunGame(1.0f, input);
    CHECK(seen.Steps == 1);
    CHECK(seen.Jumped);
}

TEST_CASE_METHOD(PlayFixture, "Unsaved changes are in the recovery file once Play started", "[project session][play]")
{
    AddEntity("Unsaved");
    REQUIRE_FALSE(fs::exists(CopyOf(MainScene())));

    Play();
    Reopen();

    CHECK(Session().GetOfferedRecovery());
}

TEST_CASE_METHOD(PlayFixture, "Another scene stops the game, and the open one's file changing on disk doesn't", "[project session][play]")
{
    const SceneID main = MainScene();
    const SceneID other = NewScene("scenes/other.scene");

    Play();

    SECTION("Opening one")
    {
        Session().OpenScene(other);
        Session().Update(0.0f);
        CHECK_FALSE(Session().GetPlayMode().IsPlaying());
        CHECK(Session().GetSceneAsset() == other);
    }

    SECTION("Deleting the open one")
    {
        REQUIRE(AssetEdits().Delete(main));
        Session().Update(0.0f);
        CHECK_FALSE(Session().GetPlayMode().IsPlaying());
        CHECK(Session().GetSceneAsset() == other);
    }

    SECTION("A change on disk")
    {
        Temp.Write("Game/assets/scenes/main.scene", crimson::tests::SceneWith(R"({ "name": "From Disk" })"));
        fs::last_write_time(MainFile(), fs::last_write_time(MainFile()) + std::chrono::seconds(2));
        Session().ReimportChanged();

        CHECK(Session().GetPlayMode().IsPlaying());
        CHECK_FALSE(HasEntityNamed(World(), "From Disk"));

        Stop();
        CHECK(HasEntityNamed(World(), "From Disk"));
    }
}

TEST_CASE_METHOD(Fixture, "The open scene is shown as a scene while the game runs", "[project session]")
{
    const auto icon = [&] { return std::string_view(crimson::editor::EntityLook(Session(), Session().GetTop()).Icon); };
    REQUIRE(icon() == crimson::editor::ui::icons::kScene);

    Session().SetPlaying(true);
    Session().Update(0.0f);
    REQUIRE(Session().GetGame());

    // The game has a root of its own over it
    REQUIRE(Session().GetTop() != Session().GetScene().GetRoot());
    CHECK(icon() == crimson::editor::ui::icons::kScene);
}
