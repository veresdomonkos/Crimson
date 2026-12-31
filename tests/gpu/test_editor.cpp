#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <crimson/core/log.hpp>
#include <crimson/game/behaviour.hpp>
#include <crimson/game/input.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/project/project.hpp>
#include <crimson/assets/import_cache.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/shader.hpp>
#include <crimson/assets/texture.hpp>

#include <glm/gtc/epsilon.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include <crimson/reflection/type_builder.hpp>
#include <crimson/editor/component_edits.hpp>
#include <crimson/editor/editor_application.hpp>
#include <crimson/editor/editor_settings.hpp>
#include <crimson/editor/gizmos/gizmo_renderer.hpp>
#include <crimson/editor/project_manager_mode.hpp>
#include <crimson/editor/project_session_mode.hpp>
#include <crimson/editor/panels/asset_field.hpp>
#include <crimson/editor/panels/asset_picker.hpp>
#include <crimson/editor/panels/entity_field.hpp>
#include <crimson/editor/panels/entity_look.hpp>
#include <crimson/editor/panels/game_panel.hpp>
#include <crimson/editor/panels/scene_viewport_panel.hpp>
#include <crimson/editor/panels/viewport_panel.hpp>
#include <crimson/editor/ui/icons.hpp>
#include <crimson/editor/ui/window.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/physics/physics_components.hpp>

#include "gpu/gpu_test.hpp"
#include "crimson/editor/recent_projects.hpp"
#include "crimson/editor/editor_paths.hpp"
#include "support/imgui_items.hpp"
#include "support/scene_files.hpp"
#include "support/temp_folder.hpp"
#include "support/script_types.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using namespace crimson::tests;
using crimson::editor::AssetEditor;
using crimson::editor::EditorApplication;
using crimson::editor::EditorContext;
using crimson::editor::EditorSettings;
using crimson::editor::GamePanel;
using crimson::editor::ProjectManagerMode;
using crimson::editor::ProjectSession;
using crimson::editor::ProjectSessionMode;
using crimson::editor::SceneEditor;

constexpr std::string_view kQuad = "v -1 0 1\nv 1 0 1\nv 1 0 -1\nv -1 0 -1\nvn 0 1 0\nf 1//1 2//1 3//1 4//1\n";

constexpr int kFrames = 4;

static void RunFrames(EditorApplication& app, int frames = kFrames)
{
    for (int i = 0; i < frames; ++i)
    {
        TestDesktop().PollEvents();
        app.RunFrame();
    }
}

template <typename Mode>
static bool IsShowing(const EditorApplication& app)
{
    return dynamic_cast<const Mode*>(&app.CurrentMode()) != nullptr;
}

// A project with some meshes and a scene using them, and an empty one otherwise
static Project MakeProject(const TempFolder& temp, const char* name, bool withMeshes)
{
    const auto project = Project::Create(temp.Path(), name);
    REQUIRE(project);

    if (withMeshes)
    {
        temp.Write(std::string(name) + "/assets/meshes/floor.obj", kQuad);
        temp.Write(std::string(name) + "/assets/meshes/pyramid.obj", kQuad);
        temp.Write(std::string(name) + "/assets/materials/floor.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");
        temp.Write(std::string(name) + "/assets/scenes/main.scene", R"({ "version": 1, "entities": [
                { "name": "Floor", "meshRenderer": { "mesh": "meshes/floor.obj", "materials": [ "materials/floor.mat" ] } },
                { "name": "Pyramid", "meshRenderer": { "mesh": "meshes/pyramid.obj" } },
                { "name": "Sun", "light": { "type": "directional" } }
            ] })");
    }

    return *project;
}

// The editor opens its own window, and each of these tests starts one
TEST_CASE("The editor starts on the project manager", "[editor]")
{
    EditorApplication app(TestDesktop(), GetEngineResources(), {});
    RunFrames(app);

    CHECK(IsShowing<ProjectManagerMode>(app));
}

TEST_CASE("The editor opens a project and draws it", "[editor]")
{
    const TempFolder temp;
    EditorApplication app(TestDesktop(), GetEngineResources(), {});
    RunFrames(app);

    app.Services().OpenProject(MakeProject(temp, "Game", true));

    // It only changes after the frame
    CHECK(IsShowing<ProjectManagerMode>(app));

    RunFrames(app);

    CHECK(IsShowing<ProjectSessionMode>(app));
    CHECK(app.Services().Graphics.Renderer->GetStats().DrawCalls > 0);

    // Every panel that can be closed draws again after it was shown again
    ProjectSessionMode& session = dynamic_cast<ProjectSessionMode&>(app.CurrentMode());

    for (const auto& panel : session.GetWorkspace().Panels())
    {
        if (panel->Info().Closable)
            panel->Close();
    }

    RunFrames(app);

    for (const auto& panel : session.GetWorkspace().Panels())
    {
        CAPTURE(panel->Info().Title);
        CHECK(panel->IsOpen() == !panel->Info().Closable);

        panel->Show();
    }

    RunFrames(app);

    for (const auto& panel : session.GetWorkspace().Panels())
    {
        CAPTURE(panel->Info().Title);
        CHECK(panel->IsOpen());
    }
}

TEST_CASE("Starting with --project goes straight to it", "[editor]")
{
    const TempFolder temp;
    const Project project = MakeProject(temp, "Game", false);

    EditorApplication app(TestDesktop(), GetEngineResources(), project.Root());
    RunFrames(app);

    CHECK(IsShowing<ProjectSessionMode>(app));
}

TEST_CASE("Starting with a bad --project shows the project manager and the error", "[editor]")
{
    const TempFolder temp;

    EditorApplication app(TestDesktop(), GetEngineResources(), temp.Path() / "nothing");
    RunFrames(app);

    CHECK(IsShowing<ProjectManagerMode>(app));

    CHECK(ExpectLoggedErrors("No project.crimson") == 1);
}

// What a GPU resource left behind by the session, or a dangling log subscriber, would break
TEST_CASE("Projects can be opened and closed again and again", "[editor]")
{
    const TempFolder temp;
    const Project withMeshes = MakeProject(temp, "Meshes", true);
    const Project empty = MakeProject(temp, "Empty", false);

    EditorApplication app(TestDesktop(), GetEngineResources(), {});
    RunFrames(app);

    // The built-in shaders are what these projects use, so it is the engine's cache that fills
    std::size_t compiledAfterBoth = 0;

    for (int i = 0; i < 10; ++i)
    {
        CAPTURE(i);

        app.Services().OpenProject(i % 2 == 0 ? withMeshes : empty);
        RunFrames(app);
        REQUIRE(IsShowing<ProjectSessionMode>(app));

        app.Services().CloseProject();
        RunFrames(app);
        REQUIRE(IsShowing<ProjectManagerMode>(app));

        if (i == 0)
            CHECK_FALSE(std::filesystem::is_empty(ImportCache::Engine().Folder() / "shaders"));

        if (i == 1)
            compiledAfterBoth = ImportCache::Stats().Stores;
    }

    // Opening a project again compiles nothing that didn't change
    CHECK(ImportCache::Stats().Stores == compiledAfterBoth);

    // The console was destroyed with the project, so this would call through a dangling pointer
    LOG_INFO("Still logging after closing the project");
}

TEST_CASE("One project can replace another directly", "[editor]")
{
    const TempFolder temp;

    EditorApplication app(TestDesktop(), GetEngineResources(), MakeProject(temp, "First", true).Root());
    RunFrames(app);

    app.Services().OpenProject(MakeProject(temp, "Second", false));
    RunFrames(app);

    CHECK(IsShowing<ProjectSessionMode>(app));
}

namespace
{
    // A project with one of each kind of asset, and the session showing it
    struct AssetFixture
    {
        TempFolder Temp;
        Project OpenProject;
        EditorApplication App;

        AssetFixture()
            : OpenProject(MakeAssetProject(Temp)),
              App(TestDesktop(), GetEngineResources(), OpenProject.Root())
        {
            // A hidden window is never maximized, and these click in the panels, which need the room
            App.Services().AppWindow.SetSize(1280, 720);
            RunFrames(App);
            REQUIRE(IsShowing<ProjectSessionMode>(App));
        }

        static Project MakeAssetProject(const TempFolder& temp)
        {
            Project project = MakeProject(temp, "Assets", true);
            temp.Write("Assets/assets/textures/picture.bmp", std::string_view(
                "BM\x3A\0\0\0\0\0\0\0\x36\0\0\0\x28\0\0\0\1\0\0\0\1\0\0\0\1\0\x18\0\0\0\0\0\4\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\xFF\0\0\0", 58));
            temp.Write("Assets/assets/shaders/own.hlsl", "#include \"crimson/bindings.hlsli\"\n"
                "float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }\n"
                "float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }\n");
            return project;
        }

        ProjectSessionMode& Session() { return dynamic_cast<ProjectSessionMode&>(App.CurrentMode()); }
        EditorContext& Context() { return Session().GetContext(); }
        const AssetManager& Assets() { return Context().Session.GetAssets(); }
        AssetEditor& AssetEdits() { return Context().Session.GetAssetEditor(); }
        const GpuAssets& Resources() { return Session().GetGpuAssets(); }
    };
}

// What the Create menu gives an entity
static AnyValue FromPreset(const TypeInfo& type, const ComponentPreset& preset, const AssetDatabase& assets)
{
    AnyValue component = AnyValue::New(type);
    component.Patch([&](MutAnyPtr target) { preset.Apply(target, assets); });
    return component;
}

// The panels draw whatever is selected on every frame, so asserts and validation errors in those views show up here
TEST_CASE_METHOD(AssetFixture, "Every kind of asset can be selected", "[editor]")
{
    for (const char* path : { "materials/floor.mat", "textures/picture.bmp", "meshes/floor.obj", "shaders/own.hlsl", "scenes/main.scene",
                              "engine/materials/M_Default.mat", "engine/shaders/S_Lit.hlsl" })
    {
        CAPTURE(path);

        const AssetID id = Assets().Database().FindId(path);
        REQUIRE(id);

        Context().Session.SelectAsset(id);
        RunFrames(App);

        CHECK(Context().Session.GetSelectedAsset() == id);
    }
}

// What it lists is checked by the unit tests, as nothing here can click in it
TEST_CASE_METHOD(AssetFixture, "The Assets panel draws with a folder of the project's named like the engine's", "[editor]")
{
    // The panel warns about it
    Temp.Write("Assets/assets/engine/mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");
    Context().Deferred.emplace_back([&] { AssetEdits().Refresh(); });
    RunFrames(App);

    CHECK_FALSE(Assets().Database().FindId("engine/mine.mat"));
    CHECK(IsShowing<ProjectSessionMode>(App));
}

namespace
{
    // Draws something in every frame, before the panels, for as long as it lives
    class FrameDraw
    {
    public:
        explicit FrameDraw(std::function<void()> draw)
            : m_draw(std::move(draw)), m_context(ImGui::GetCurrentContext())
        {
            ImGuiContextHook hook;
            hook.Type = ImGuiContextHookType_NewFramePost;
            hook.Callback = [](ImGuiContext*, ImGuiContextHook* self) { (*static_cast<std::function<void()>*>(self->UserData))(); };
            hook.UserData = &m_draw;
            m_hook = ImGui::AddContextHook(m_context, &hook);
        }

        ~FrameDraw() { ImGui::RemoveContextHook(m_context, m_hook); }

        FrameDraw(const FrameDraw&) = delete;
        FrameDraw& operator=(const FrameDraw&) = delete;
    private:
        std::function<void()> m_draw;
        ImGuiContext* m_context;
        ImGuiID m_hook = 0;
    };
}

// What it picks, and when it closes, is checked by the picker's unit tests. Nothing here can click a field's button, so a
// field is drawn the way the Inspector draws its own, and the picker is opened for it.
TEST_CASE_METHOD(AssetFixture, "The asset picker opens from a field and draws both views", "[editor]")
{
    using crimson::editor::AssetField;
    using crimson::editor::PickerWindow;

    PickerWindow& picker = Context().Picker;
    AssetID texture;
    crimson::editor::ui::WidgetId owner = 0;

    const FrameDraw field([&]
    {
        const crimson::editor::ui::WindowScope window("Picker Field");
        owner = crimson::editor::ui::IdOf("##Asset");
        AssetField("##Asset", Context(), TypeOf<Texture>(), texture);
    });

    RunFrames(App, 1);
    REQUIRE(owner);

    picker.Open(owner, crimson::editor::asset_picker::Content(Context(), TypeOf<Texture>()), texture, {});
    RunFrames(App);
    CHECK(picker.IsOpenFor(owner));

    // The grid loads the texture's thumbnail on the frame it is first drawn
    picker.SetView(PickerWindow::View::Grid);
    RunFrames(App);
    CHECK(picker.IsOpenFor(owner));

    // Entities are drawn in the same window
    picker.Open(owner, crimson::editor::entity_picker::Content(Context(), nullptr, "None"), EntityID{}, {});
    RunFrames(App);
    CHECK(picker.IsOpenFor(owner));
}

TEST_CASE_METHOD(AssetFixture, "A pinged asset is shown in the Assets panel", "[editor]")
{
    const AssetID selected = Assets().Database().Find<Material>("materials/floor.mat");
    Context().Session.SelectAsset(selected);

    // It opens the panel if it was closed
    const auto assetsPanel = std::ranges::find_if(Session().GetWorkspace().Panels(), [](const auto& panel) { return panel->Info().Title == "Assets"; });
    REQUIRE(assetsPanel != Session().GetWorkspace().Panels().end());
    (*assetsPanel)->Close();

    const AssetID picture = Assets().Database().FindId("textures/picture.bmp");
    REQUIRE(picture);
    Context().ShowAsset(picture);
    RunFrames(App);

    CHECK((*assetsPanel)->IsOpen());
    CHECK(Context().Session.GetSelectedAsset() == selected);

    const AssetID engineMaterial = Assets().Database().FindId("engine/materials/M_Default.mat");
    REQUIRE(engineMaterial);
    Context().ShowAsset(engineMaterial);
    RunFrames(App);

    CHECK(Context().Session.GetSelectedAsset() == selected);
}

TEST_CASE_METHOD(AssetFixture, "A shown entity opens the Hierarchy and isn't selected", "[editor]")
{
    const ConstEntity shown = Context().Session.GetSceneEditor().Create("Shown", Context().Session.GetScene().GetRoot());
    const ConstEntity selected = Context().Session.GetSceneEditor().Create("Selected", Context().Session.GetScene().GetRoot());
    Context().Session.SelectEntity(selected);

    const auto hierarchy = std::ranges::find_if(Session().GetWorkspace().Panels(), [](const auto& panel) { return panel->Info().Title == "Hierarchy"; });
    REQUIRE(hierarchy != Session().GetWorkspace().Panels().end());
    (*hierarchy)->Close();

    Context().ShowEntity(shown);
    RunFrames(App);

    CHECK((*hierarchy)->IsOpen());
    CHECK(Context().Session.GetSelected() == selected);
}

// The Inspector draws components from their registered fields, so a field it can't draw would assert here
TEST_CASE_METHOD(AssetFixture, "Every kind of entity draws in the Inspector", "[editor]")
{
    const TypeInfo* health = crimson::tests::RegisterScriptComponent(Context().Session.GetTypes(), "health", "Health", {
        { "max", "Max", int32_t{ 3 } },
        { "title", "Title", std::string("Guard") },
        { "tint", "Tint", Color{} },
        { "size", "Size", glm::vec3(1.0f), { .Uniform = true } },
        { "owner", "Owner", EntityID{} } });
    REQUIRE(health);

    const Scene& scene = Context().Session.GetScene();
    SceneEditor& editor = Context().Session.GetSceneEditor();
    std::vector<ConstEntity> entities;

    const auto make = [&](const char* name, AnyValue component)
    {
        const ConstEntity entity = editor.Create(name, Context().Session.GetScene().GetRoot());
        editor.Put(entity, std::move(component));
        entities.push_back(entity);
        return entity;
    };

    for (const LightType type : { LightType::Directional, LightType::Point, LightType::Spot })
        make("Light", AnyValue::Of(LightComponent{ .Type = type }));

    for (const CameraProjection projection : { CameraProjection::Perspective, CameraProjection::Orthographic })
        make("Camera", AnyValue::Of(CameraComponent{ .Projection = projection }));

    for (const ColliderShape shape : { ColliderShape::Box, ColliderShape::Sphere, ColliderShape::Capsule, ColliderShape::Mesh })
        editor.Put(make("Crate", AnyValue::Of(ColliderComponent{ .Shape = { .Type = shape } })), AnyValue::Of(RigidBodyComponent{}));

    const ConstEntity guard = make("Guard", AnyValue::New(*health));

    // What the Create menu makes, with the mesh renderer's slots named after the mesh's
    const TypeInfo* renderer = &TypeOf<MeshRendererComponent>();

    const auto cube = std::ranges::find(ComponentOf(*renderer)->Presets, "Cube", &ComponentPreset::Name);
    REQUIRE(cube != ComponentOf(*renderer)->Presets.end());

    make("Cube", FromPreset(*renderer, *cube, Assets().Database()));

    // An entity that is off, and one without a name, which shows as "Unnamed"
    make("Off", AnyValue::Of(InactiveComponent{}));

    const ConstEntity unnamed = editor.Create("Unnamed", Context().Session.GetScene().GetRoot());
    editor.Remove(unnamed, TypeOf<NameComponent>());
    CHECK(crimson::editor::EntityName(Context().Session, unnamed) == "Unnamed");
    entities.push_back(unnamed);

    // A component no type is registered for, which is kept as it was read
    const std::vector<ConstEntity> door = editor.Paste(R"({ "crimson": "entities", "entities": [ { "id": "00000000-0000-4000-8000-0000000000d1", "name": "Door", "lock": { "code": 1234 } } ] })", scene.GetRoot(), 0);
    REQUIRE(door.size() == 1);
    REQUIRE(door[0].Has<UnknownComponents>());
    entities.push_back(door[0]);

    entities.push_back(scene.GetRoot());
    for (const entt::entity handle : UnderRoot(scene))
        entities.push_back(scene.GetEntity(handle));

    // An instance, and what comes from its scene, which can't be changed
    Temp.Write("Assets/assets/scenes/crate.scene", crimson::tests::SceneOf(R"({ "id": "00000000-0000-4000-8000-0000000000e1", "meshRenderer": { "mesh": "meshes/floor.obj" }, "children": [ { "name": "Lid", "light": {} } ] })"));

    ConstEntity instance;
    Context().Deferred.emplace_back([&]
    {
        AssetEdits().Refresh();
        instance = editor.CreateInstance(Assets().Database().Find<SceneAsset>("scenes/crate.scene"), Context().Session.GetScene().GetRoot());
    });
    RunFrames(App);

    REQUIRE(instance);
    REQUIRE(instance.Get<RelationshipComponent>().Children.size() == 1);
    entities.push_back(instance);
    entities.push_back(scene.GetEntity(instance.Get<RelationshipComponent>().Children[0]));

    // What was made is a step by now, and drawing every kind of entity is no more
    const uint64_t position = Context().Session.GetHistory().Position();

    for (const ConstEntity entity : entities)
    {
        CAPTURE(crimson::editor::EntityName(Context().Session, entity));
        Context().Session.SelectEntity(entity);
        RunFrames(App, 2);
    }

    CHECK(Context().Session.GetHistory().Position() == position);
    CHECK(guard.Has(*health));
}

TEST_CASE_METHOD(AssetFixture, "The Scene view draws through a scene camera", "[editor]")
{
    SceneEditor& editor = Context().Session.GetSceneEditor();

    const ConstEntity camera = editor.Create("Camera", Context().Session.GetScene().GetRoot());
    editor.Put(camera, AnyValue::Of(CameraComponent{}));
    editor.Edit<TransformComponent>(camera, [&](TransformComponent& c) { c.Position = glm::vec3(0.0f, 2.0f, 6.0f); });
    Context().Session.SelectEntity(camera);

    Context().Session.Update(0.0f);
    const uint64_t position = Context().Session.GetHistory().Position();
    const EntityID id = camera.Get<IdComponent>().Id;

    auto& view = Session().GetSceneView();
    const Scene& scene = Context().Session.GetScene();
    view.LookThrough(camera);
    REQUIRE(view.GetLookThrough(scene));
    RunFrames(App);
    CHECK(view.GetLookThrough(scene));

    // Rendering with the entity selected and moving the view write nothing to the scene
    CHECK(Context().Session.GetHistory().Position() == position);

    editor.Edit<CameraComponent>(camera, [&](CameraComponent& c) { c.Projection = CameraProjection::Orthographic; });
    RunFrames(App);
    CHECK(view.GetLookThrough(scene));

    // How the view lets go of a camera is up to its unit tests. This is that the session lets it, before drawing.
    editor.Destroy(camera);
    RunFrames(App);

    // Brought back, it is only looked through if it wasn't let go of
    Context().Deferred.emplace_back([&] { Context().Session.Undo(); });
    RunFrames(App);
    REQUIRE(scene.FindEntity(id));
    CHECK_FALSE(view.GetLookThrough(scene));
}

static crimson::editor::ui::Panel& FindPanel(ProjectSessionMode& mode, std::string_view title)
{
    const auto& panels = mode.GetWorkspace().Panels();
    const auto found = std::ranges::find(panels, title, [](const auto& panel) -> std::string_view { return panel->Info().Title; });
    REQUIRE(found != panels.end());
    return **found;
}

static void Send(EditorApplication& app, WindowEvent&& event)
{
    app.OnEvent(event);
}

namespace
{
    // How often the running game was told that Grab, which is on the left mouse button, went down
    class Grabs : public crimson::Behaviour
    {
    public:
        int Count = 0;
        void Update() override { Count += m_input->Pressed(default_actions::kGrab); }
    private:
        const Input* m_input = nullptr;

        friend void Describe(BehaviourBuilder<Grabs>& grabs) { grabs.Named("grabs", "Grabs").Inject(&Grabs::m_input); }
    };
}

TEST_CASE_METHOD(AssetFixture, "The game plays in its panel, which has the input after a click until Shift+Esc", "[editor]")
{
    ProjectSession& session = Context().Session;
    SceneEditor& editor = session.GetSceneEditor();

    const ConstEntity camera = editor.Create("Camera", session.GetTop());
    editor.Put(camera, AnyValue::Of(CameraComponent{}));
    editor.Edit<TransformComponent>(camera, [](TransformComponent& c) { c.Position = glm::vec3(0.0f, 2.0f, 6.0f); });
    RunFrames(App);

    auto& game = dynamic_cast<GamePanel&>(FindPanel(Session(), "Game"));

    // Shown, its picture gets the size of the panel
    game.Show();
    RunFrames(App);
    REQUIRE(game.IsVisible());

    session.SetPlaying(true);
    RunFrames(App);
    REQUIRE(session.GetPlayMode().IsPlaying());

    session.GetSceneEditor().Put(session.GetTop(), AnyValue::New(TypeOf<Grabs>())); // of the running scene
    const Grabs& grabs = session.GetTop().Get<Grabs>();

    const auto click = [&]
    {
        Send(App, MouseButtonPressEvent(MouseButton::Left, KeyModifiers::None));
        RunFrames(App, 2);
        Send(App, MouseButtonReleaseEvent(MouseButton::Left, KeyModifiers::None));
        RunFrames(App);
    };

    const glm::vec2 middle = game.GetImagePosition() + game.GetImageSize() * 0.5f;
    Send(App, MouseMoveEvent(middle, glm::vec2(0.0f)));
    RunFrames(App, 2);

    // The click that gives it the input isn't one in the game
    click();
    REQUIRE(game.HasInput());
    CHECK(grabs.Count == 0);
    click();
    CHECK(grabs.Count == 1);

    // A material's edit can be undone while playing, which Ctrl+Z doesn't do while the game has the input
    const MaterialID floor = Assets().Database().Find<Material>("materials/floor.mat");
    const ShaderID unlit = Assets().Database().Find<Shader>("engine/shaders/S_Unlit.hlsl");
    Context().Deferred.emplace_back([&] { AssetEdits().Edit(floor, [&](Material& material) { material.Shader = unlit; }); });
    RunFrames(App);
    REQUIRE(session.GetHistory().CanUndo());

    const auto pressUndo = [&]
    {
        Send(App, KeyPressEvent(KeyPosition::LeftControl, Key::LeftControl, KeyModifiers::Control, false));
        Send(App, KeyPressEvent(KeyPosition::Z, Key::Z, KeyModifiers::Control, false));
        RunFrames(App, 2);
        Send(App, KeyReleaseEvent(KeyPosition::Z, Key::Z, KeyModifiers::Control));
        Send(App, KeyReleaseEvent(KeyPosition::LeftControl, Key::LeftControl, KeyModifiers::None));
        RunFrames(App);
    };

    pressUndo();
    CHECK(session.GetHistory().CanUndo());

    Send(App, KeyPressEvent(KeyPosition::Escape, Key::Escape, KeyModifiers::Shift, false));
    Send(App, KeyReleaseEvent(KeyPosition::Escape, Key::Escape, KeyModifiers::Shift));
    RunFrames(App);
    CHECK_FALSE(game.HasInput());

    pressUndo();
    CHECK_FALSE(session.GetHistory().CanUndo());

    session.SetPaused(true);
    session.Step();
    RunFrames(App);

    session.SetPlaying(false);
    RunFrames(App);
    CHECK_FALSE(session.GetPlayMode().IsPlaying());
}

static ImVec2 Require(EditorApplication& app, const ImGuiWindow& window, ImGuiID item);
static void Click(EditorApplication& app, ImVec2 at);

namespace
{
    // The Input page of the Project Settings, used by the ids of its items
    struct InputPageFixture : AssetFixture
    {
        InputPageFixture()
        {
            FindPanel(Session(), "Project Settings").Show();
            RunFrames(App);
            OpenPage("Input");
        }

        void OpenPage(std::string_view name)
        {
            Activate(In(WindowNamed("##Pages").ID, name));
            m_page = "/##" + std::string(name) + "_";
        }

        void Activate(ImGuiID item)
        {
            ImGui::ActivateItemByID(item);
            RunFrames(App);
        }

        ImGuiID Page() const { return WindowNamed(m_page).ID; }
        const InputActions& Actions() { return Context().Session.GetProjectSettings().Input.value(); }
        ImGuiID MapScope(size_t map) { return In(Page(), std::hash<AssetID>{}(Actions().Maps.at(map).Id.Uuid)); }
        ImGuiID ActionScope(size_t map, size_t action) { return In(MapScope(map), std::hash<ActionID>{}(Actions().Maps.at(map).Actions.at(action).Id)); }

        // A list only stays open while it is in view
        void ScrollToEnd()
        {
            ImGuiWindow& page = WindowNamed(m_page);
            ImGui::SetScrollY(&page, page.ScrollMax.y);
            RunFrames(App);
        }

        // To the last map, whose list of kinds is at the end of the page
        void AddAction(std::string_view kind)
        {
            ScrollToEnd();
            Activate(In(In(MapScope(Actions().Maps.size() - 1), "Add Action"), "##Line"));
            Activate(In(WindowNamed("##Popup").ID, kind));
        }

        // Its name can only be changed while it is unfolded
        void Unfold(size_t action) { Activate(In(In(ActionScope(0, action), "##Action"), "##Fold")); }

        // A name's field, by the line it is on
        void Rename(ImGuiID line, std::string_view name)
        {
            Activate(In(line, "##Name"));
            Send(App, TextInputEvent(std::string(name)));
            RunFrames(App);
            Press(KeyPosition::Enter, Key::Enter);
        }

        static ImGuiID PartScope(ImGuiID action, std::string_view device, ActionPart part) { return In(In(action, device), static_cast<int>(part)); }

        static ImGuiID Cap(ImGuiID part, int index) { return In(In(part, index), "##Binding"); }

        // Takes what is pressed next
        void Listen(ImGuiID part) { Activate(In(part, "##Add")); }

        // From the list that a right click opens
        void Pick(ImGuiID part, const InputControl& control)
        {
            ImGuiWindow& page = WindowNamed(m_page);
            const ImVec2 at = Require(App, page, In(part, "##Add"));
            ImGui::GetIO().AddMousePosEvent(at.x, at.y);
            RunFrames(App, 2);

            for (const bool down : { true, false })
            {
                ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Right, down);
                RunFrames(App);
            }

            const std::span<const InputControl> all = input_actions::Controls();
            const int index = static_cast<int>(std::ranges::find(all, control) - all.begin());
            Activate(In(In(WindowNamed("##Popup").ID, index), input_actions::Label(control, InputDevice::Xbox, App.Services().AppWindow)));
        }

        void Press(KeyPosition position, Key key)
        {
            Send(App, KeyPressEvent(position, key, KeyModifiers::None, false));
            Send(App, KeyReleaseEvent(position, key, KeyModifiers::None));
            RunFrames(App);
        }
    private:
        std::string m_page;
    };
}

TEST_CASE_METHOD(InputPageFixture, "An action is added, renamed, bound and deleted, and is there when the project is opened again", "[editor]")
{
    REQUIRE(Actions() == input_actions::Starter());

    // It is added unfolded
    AddAction("Button");
    REQUIRE(Actions().Maps[0].Actions.size() == 5);
    CHECK(Actions().Maps[0].Actions[4].Name == "Button");
    const ActionID added = Actions().Maps[0].Actions[4].Id;

    // Not saved while it is a name a script can't have
    ScrollToEnd();
    Rename(In(ActionScope(0, 4), "##Action"), "Pick Up");
    CHECK(Actions().Maps[0].Actions[4].Name == "Button");
    ScrollToEnd();
    Rename(In(ActionScope(0, 4), "##Action"), "Throw");
    CHECK(Actions().Maps[0].Actions[4].Name == "Throw");

    // Ctrl+Z is a shortcut of the editor, and only its key is taken here. The binding is a step of its own.
    const uint64_t before = Context().Session.GetHistory().Position();
    ScrollToEnd();
    Listen(PartScope(ActionScope(0, 4), "KeyboardMouse", ActionPart::Whole));
    Send(App, KeyPressEvent(KeyPosition::Z, Key::Z, KeyModifiers::Control, false));
    Send(App, KeyReleaseEvent(KeyPosition::Z, Key::Z, KeyModifiers::Control));
    RunFrames(App);
    CHECK(Actions().Maps[0].Actions[4].KeyboardMouse == std::vector<ActionBinding>{ { KeyPosition::Z } });
    CHECK(Context().Session.GetHistory().Position() == before + 1);

    ScrollToEnd();
    Listen(PartScope(ActionScope(0, 4), "Gamepad", ActionPart::Whole));
    GamepadState pad;
    pad.Buttons.set(static_cast<size_t>(GamepadButton::West));
    Send(App, GamepadEvent(0, pad));
    RunFrames(App);
    CHECK(Actions().Maps[0].Actions[4].Gamepad == std::vector<ActionBinding>{ { GamepadButton::West } });

    // Esc leaves it as it was
    ScrollToEnd();
    Listen(PartScope(ActionScope(0, 4), "KeyboardMouse", ActionPart::Whole));
    Press(KeyPosition::Escape, Key::Escape);
    Press(KeyPosition::X, Key::X);
    CHECK(Actions().Maps[0].Actions[4].KeyboardMouse == std::vector<ActionBinding>{ { KeyPosition::Z } });

    // Jump
    ScrollToEnd();
    Activate(In(In(ActionScope(0, 2), "##Action"), "##RemoveAction"));
    REQUIRE(Actions().Maps[0].Actions.size() == 4);
    CHECK(Actions().Maps[0].Actions[3].Id == added);

    ScrollToEnd();
    Activate(In(Page(), "Add Map"));
    REQUIRE(Actions().Maps.size() == 2);

    const InputActions saved = Actions();
    App.Services().OpenProject(*Project::Load(OpenProject.Root()));
    RunFrames(App);
    CHECK(Actions() == saved);
}

// The keys on an action's line are part of it: a click on one opens the action, and closes it again
TEST_CASE_METHOD(InputPageFixture, "A click on a key of an action's line does what one on the line does", "[editor]")
{
    ImGuiWindow& page = WindowNamed("/##Input_");
    const float closed = page.ContentSize.y;

    // The first key of the first action, which starts 233 into the line, after the page's padding
    const ImVec2 line = Require(App, page, In(In(ActionScope(0, 0), "##Action"), "##Line"));
    const ImVec2 key(page.Pos.x + 28.0f + 241.0f, line.y + 14.0f);

    // What a page holds is measured a frame after it is drawn
    Click(App, key);
    RunFrames(App);
    CHECK(page.ContentSize.y > closed);

    // Away first, as two clicks in one place are a double click
    Click(App, ImVec2(page.Pos.x + 2.0f, page.Pos.y + 2.0f));
    Click(App, key);
    RunFrames(App);
    CHECK(page.ContentSize.y == closed);
}

TEST_CASE_METHOD(InputPageFixture, "A collision layer is added, renamed, set to ignore another and deleted", "[editor]")
{
    OpenPage("Physics");
    const auto physics = [&]() -> const PhysicsSettings& { return Context().Session.GetProjectSettings().Physics.value(); };
    const auto line = [&](CollisionLayerID layer) { return In(In(Page(), std::hash<CollisionLayerID>{}(layer)), "##Layer"); };
    REQUIRE(physics() == physics_settings::Starter());

    Activate(In(In(Page(), "Add Layer"), "##Line"));
    REQUIRE(physics().Layers.size() == 3);
    const CollisionLayerID added = physics().Layers[2].Id;

    // Not saved while it is a name a script can't have
    Rename(line(added), "The Ghosts");
    CHECK(physics().Layers[2].Name == "Layer");
    Rename(line(added), "Ghosts");
    CHECK(physics().Layers[2].Name == "Ghosts");

    // The third layer's row of the table, under the second's column
    ScrollToEnd();
    Activate(In(In(In(Page(), 1), 2), "##Collide"));
    CHECK_FALSE(physics_settings::Collide(physics(), default_layers::kPlayer, added));

    ImGui::SetScrollY(&WindowNamed("##Physics_"), 0.0f);
    RunFrames(App);
    Activate(In(line(added), "##Remove"));
    CHECK(physics() == physics_settings::Starter());

    Context().Session.Undo();
    RunFrames(App);
    CHECK(physics().Layers.size() == 3);
}

TEST_CASE_METHOD(InputPageFixture, "A second binding is added from the list and by pressing a key, and removed again", "[editor]")
{
    const auto moves = [this] { return Actions().Maps[0].Actions[0].KeyboardMouse; };
    const auto up = [this] { return PartScope(ActionScope(0, 0), "KeyboardMouse", ActionPart::Up); };

    const std::vector<ActionBinding> first = moves();
    REQUIRE(first.size() == 4);
    REQUIRE(first[0] == ActionBinding{ KeyPosition::W, ActionPart::Up });

    std::vector<ActionBinding> both = first;
    both.push_back({ KeyPosition::Up, ActionPart::Up });

    Unfold(0);
    Pick(up(), KeyPosition::Up);
    CHECK(moves() == both);
    Activate(Cap(up(), 4));
    CHECK(moves() == first);

    // One that the part already has isn't taken, and the next one is
    Listen(up());
    CHECK(moves() == first);
    Press(KeyPosition::W, Key::W);
    CHECK(moves() == first);
    Press(KeyPosition::Up, Key::Up);
    CHECK(moves() == both);
    Activate(Cap(up(), 4));
    CHECK(moves() == first);

    // Neither Esc nor a click that can't be bound changes anything, and the page can be used again
    Listen(up());
    Press(KeyPosition::Escape, Key::Escape);
    Press(KeyPosition::Up, Key::Up);
    CHECK(moves() == first);

    const std::vector<ActionBinding> gamepad = Actions().Maps[0].Actions[0].Gamepad;
    Listen(PartScope(ActionScope(0, 0), "Gamepad", ActionPart::Up));
    Send(App, MouseButtonPressEvent(MouseButton::Left, KeyModifiers::None));
    Send(App, MouseButtonReleaseEvent(MouseButton::Left, KeyModifiers::None));
    RunFrames(App);
    GamepadState pad;
    pad.Buttons.set(static_cast<size_t>(GamepadButton::West));
    Send(App, GamepadEvent(0, pad));
    RunFrames(App);
    CHECK(Actions().Maps[0].Actions[0].Gamepad == gamepad);

    // The only one of its part too
    Activate(Cap(up(), 0));
    CHECK(moves() == std::vector<ActionBinding>(first.begin() + 1, first.end()));
    Pick(up(), KeyPosition::W);
    CHECK(moves().back() == first[0]);
}

TEST_CASE_METHOD(InputPageFixture, "A main scene that is picked is saved while an action has a name that can't be", "[editor]")
{
    const auto mainScene = [this] { return Context().Session.GetProjectSettings().MainScene; };
    REQUIRE_FALSE(mainScene());

    Unfold(2);
    Rename(In(ActionScope(0, 2), "##Action"), "Pick Up");
    CHECK(Actions() == input_actions::Starter());

    OpenPage("Game");
    Activate(In(In(Page(), static_cast<int>(In(Page(), "##MainScene"))), "##Pick"));
    Press(KeyPosition::Down, Key::Down); // None is the first
    Press(KeyPosition::Enter, Key::Enter);
    CHECK(mainScene() == Assets().Database().Find<SceneAsset>("scenes/main.scene"));
    CHECK(Project::Load(OpenProject.Root())->GetSettings().contains("mainScene"));

    // The name is still there to be corrected
    OpenPage("Input");
    CHECK(Actions() == input_actions::Starter());
    Rename(In(ActionScope(0, 2), "##Action"), "Hop");
    CHECK(Actions().Maps[0].Actions[2].Name == "Hop");
    CHECK(mainScene());
}

namespace
{
    // Changes something while the UI is built, as the Inspector does
    class EditingPanel final : public crimson::editor::ui::Panel
    {
    public:
        explicit EditingPanel(std::function<void()> edit) : Panel({ .Title = "Editing", .Slot = crimson::editor::ui::DockSlot::Floating }), m_edit(std::move(edit)) {}
    protected:
        void Draw() override
        {
            if (const std::function<void()> edit = std::exchange(m_edit, {}))
                edit();
        }
    private:
        std::function<void()> m_edit;
    };
}

// The scene is recorded after the UI, so moving the entity while the UI is built would leave the handles behind it
TEST_CASE_METHOD(AssetFixture, "A dragged entity moves after the frame that drew the gizmo, in one snapped step", "[editor]")
{
    using crimson::editor::ViewportPanel;

    ProjectSession& session = Context().Session;
    SceneEditor& editor = session.GetSceneEditor();

    // In the middle of the view, where the handle that moves it freely is
    const glm::mat4 eye = glm::inverse(Session().GetSceneView().GetView(session.GetScene()).View);
    const glm::vec3 start = glm::vec3(eye[3]) - glm::vec3(eye[2]) * 8.0f;

    const ConstEntity entity = editor.Create("Dragged", session.GetTop());
    editor.Edit<TransformComponent>(entity, [&](TransformComponent& c) { c.Position = start; });
    session.SelectEntity(entity);

    auto& scene = dynamic_cast<ViewportPanel&>(FindPanel(Session(), "Scene"));
    scene.Show();
    RunFrames(App);

    const glm::vec2 middle = scene.GetImagePosition() + scene.GetImageSize() * 0.5f;
    const float distance = scene.GetImageSize().y * 0.25f;
    const auto position = [&] { return entity.Get<TransformComponent>().Position; };
    const uint64_t before = session.GetHistory().Position();

    Send(App, MouseMoveEvent(middle, glm::vec2(0.0f)));
    Send(App, KeyPressEvent(KeyPosition::LeftControl, Key::LeftControl, KeyModifiers::Control, false));
    RunFrames(App);
    Send(App, MouseButtonPressEvent(MouseButton::Left, KeyModifiers::Control));
    RunFrames(App);

    glm::vec3 whileBuilt(0.0f);
    Session().GetWorkspace().AddPanel<EditingPanel>([&] { whileBuilt = position(); });

    Send(App, MouseMoveEvent(middle + glm::vec2(distance, 0.0f), glm::vec2(distance, 0.0f)));
    RunFrames(App, 1);

    CHECK(whileBuilt == start);
    REQUIRE(position() != start);

    Send(App, MouseMoveEvent(middle + glm::vec2(distance * 2.0f, 0.0f), glm::vec2(distance, 0.0f)));
    RunFrames(App);

    const glm::vec3 dragged = position();

    Send(App, MouseButtonReleaseEvent(MouseButton::Left, KeyModifiers::Control));
    Send(App, KeyReleaseEvent(KeyPosition::LeftControl, Key::LeftControl, KeyModifiers::None));
    RunFrames(App);

    CHECK(position() == dragged);

    // Snapped to halves
    const glm::vec3 halves = (dragged - start) * 2.0f;
    CHECK(glm::all(glm::epsilonEqual(halves, glm::round(halves), 0.001f)));

    CHECK(session.GetHistory().UndoLabel() == "Move");
    session.Undo();
    CHECK(position() == start);
    CHECK(session.GetHistory().Position() == before);
}

// The panel's part of the components' gizmos, which the handles and the picking don't cover on their own
TEST_CASE_METHOD(AssetFixture, "Edit shape has handles in place of the gizmo, and a click goes to an icon, an outline and then a mesh",
                 "[editor][gizmos]")
{
    using crimson::editor::GizmoShapes;
    using crimson::editor::SceneViewportPanel;

    ProjectSession& session = Context().Session;
    SceneEditor& editor = session.GetSceneEditor();

    const std::vector<entt::entity> there = UnderRoot(session.GetScene());
    for (const entt::entity entity : there)
        editor.Destroy(session.GetScene().GetEntity(entity));

    const glm::mat4 camera = glm::inverse(Session().GetSceneView().GetView(session.GetScene()).View);
    const glm::vec3 eye(camera[3]);
    const glm::vec3 right(camera[0]);
    const glm::vec3 up(camera[1]);
    const glm::vec3 middle = eye - glm::vec3(camera[2]) * 8.0f;

    const auto create = [&](const char* name, const glm::vec3& position, AnyValue component)
    {
        const ConstEntity entity = editor.Create(name, session.GetTop());
        editor.Edit<TransformComponent>(entity, [&](TransformComponent& c) { c.Position = position; });
        editor.Put(entity, std::move(component));
        return entity;
    };

    const MeshID cubeMesh = Assets().Database().Find<Mesh>("engine/meshes/SM_Cube.obj");
    REQUIRE(AssetEdits().Load(cubeMesh));

    const glm::vec3 cubeAt = middle + right * 2.0f;
    const ConstEntity cube = create("Cube", cubeAt, AnyValue::Of(MeshRendererComponent{ .MeshAsset = cubeMesh }));
    editor.Edit<TransformComponent>(cube, [](TransformComponent& c) { c.Scale = glm::vec3(2.0f); });

    // Behind the cube, seen at its middle
    const ConstEntity marker = create("Marker", eye + (cubeAt - eye) * 1.4f, AnyValue::Of(LightComponent{ .Range = 0.1f }));

    // Colliders before the cube and behind it, both seen on it
    const ColliderComponent small{ .Shape = { .Size = glm::vec3(0.4f) } };
    const ConstEntity front = create("Front", eye + (cubeAt + right * 0.5f - eye) * 0.6f, AnyValue::Of(small));
    const ConstEntity behind = create("Behind", eye + (cubeAt - up * 0.6f - eye) * 1.5f, AnyValue::Of(small));

    const ConstEntity lamp = create("Lamp", middle - right * 2.0f, AnyValue::Of(LightComponent{ .Range = 1.5f }));

    auto& scene = dynamic_cast<SceneViewportPanel&>(FindPanel(Session(), "Scene"));
    scene.Show();

    const crimson::editor::GizmoSettings usual = scene.GetGizmoSettings();
    crimson::editor::GizmoSettings all;
    all.Types["collider"].Shapes = GizmoShapes::All;
    scene.SetGizmoSettings(all);

    session.SelectEntity(lamp);
    RunFrames(App);

    const auto onScreen = [&](const glm::vec3& point)
    {
        const glm::vec4 clip = Session().GetSceneView().GetView(session.GetScene()).GetViewProj() * glm::vec4(point, 1.0f);
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        return scene.GetImagePosition() + glm::vec2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) * scene.GetImageSize();
    };
    const auto moveTo = [&](glm::vec2 mouse)
    {
        Send(App, MouseMoveEvent(mouse, glm::vec2(0.0f)));
        RunFrames(App);
    };
    const auto button = [&](bool down)
    {
        if (down)
            Send(App, MouseButtonPressEvent(MouseButton::Left, KeyModifiers::None));
        else
            Send(App, MouseButtonReleaseEvent(MouseButton::Left, KeyModifiers::None));

        RunFrames(App);
    };

    // The handle on the axis that runs most across the picture
    const int axis = std::abs(right.x) > std::abs(right.z) ? 0 : 2;
    glm::vec3 way(0.0f);
    way[axis] = right[axis] > 0.0f ? -1.0f : 1.0f;

    const glm::vec3 lampAt = lamp.Get<TransformComponent>().Position;
    const glm::vec2 handle = onScreen(lampAt + way * 1.5f);
    const glm::vec2 outward = (handle - onScreen(lampAt)) * 0.2f;
    const auto range = [&] { return lamp.Get<LightComponent>().Range; };
    const uint64_t before = session.GetHistory().Position();

    const auto drag = [&](glm::vec2 from)
    {
        moveTo(from);
        button(true);

        for (int step = 1; step <= 3; ++step)
            moveTo(from + outward * static_cast<float>(step));

        button(false);
    };

    // The move tool has no handles
    drag(handle);
    CHECK(range() == 1.5f);
    CHECK(session.GetHistory().Position() == before);
    session.SelectEntity(lamp);

    moveTo(handle);
    Send(App, KeyPressEvent(KeyPosition::T, Key::T, KeyModifiers::None, false));
    RunFrames(App);
    Send(App, KeyReleaseEvent(KeyPosition::T, Key::T, KeyModifiers::None));
    RunFrames(App);
    REQUIRE(scene.Tool() == crimson::editor::SceneTool::EditShape);

    // Nor is the move gizmo there with this one, where it would be on the entity
    drag(onScreen(lampAt));
    CHECK(lamp.Get<TransformComponent>().Position == lampAt);
    CHECK(session.GetHistory().Position() == before);
    session.SelectEntity(lamp);
    RunFrames(App);

    drag(handle);
    CHECK(range() > 1.6f);
    CHECK(session.GetHistory().UndoLabel() == "Change Light");

    session.Undo();
    CHECK(range() == 1.5f);
    CHECK(session.GetHistory().Position() == before);

    const auto clicked = [&](const glm::vec3& at)
    {
        session.SelectEntity(ConstEntity{});
        moveTo(onScreen(at));
        button(true);
        button(false);

        const ConstEntity selected = session.GetSelected();
        return selected ? selected.Get<NameComponent>().Name : std::string();
    };
    const auto corner = [&](ConstEntity entity) { return entity.Get<TransformComponent>().Position + small.Shape.Size * 0.5f; };

    CHECK(clicked(cubeAt) == "Marker");
    CHECK(clicked(corner(front)) == "Front");
    CHECK(clicked(corner(behind)) == "Cube");
    CHECK(clicked(cubeAt - right * 0.6f) == "Cube");

    // All three are on the cube, so without gizmos they are its
    all.Show = false;
    scene.SetGizmoSettings(all);
    CHECK(clicked(cubeAt) == "Cube");
    CHECK(clicked(corner(front)) == "Cube");
    CHECK(clicked(corner(behind)) == "Cube");

    scene.SetGizmoSettings(usual);
}

// Told by the passes: only the Scene view outlines what is selected, which takes two more
TEST_CASE_METHOD(AssetFixture, "A panel that comes to the front is drawn in the same frame", "[editor]")
{
    ProjectSession& session = Context().Session;
    const auto passes = [&] { return App.Services().Graphics.Renderer->GetStats().Passes; };

    const ConstEntity camera = session.GetSceneEditor().Create("Camera", session.GetTop());
    session.GetSceneEditor().Put(camera, AnyValue::Of(CameraComponent{}));
    session.SelectEntity(session.GetScene().GetEntity(UnderRoot(session.GetScene()).front()));

    // The layout can be one that another test left
    FindPanel(Session(), "Scene").Show();
    RunFrames(App);

    crimson::editor::ui::Panel& game = FindPanel(Session(), "Game");
    REQUIRE_FALSE(game.IsVisible());
    const uint32_t before = passes();

    game.Show();
    for (int i = 0; i < kFrames && !game.IsVisible(); ++i)
        RunFrames(App, 1);

    // Drawn a frame late, it would still be the passes of the Scene view alone
    REQUIRE(game.IsVisible());
    CHECK(passes() != before);
}

// Told by the passes again, as only an entity whose mesh is on the GPU gets an outline
TEST_CASE_METHOD(AssetFixture, "A mesh that a panel loads and assigns is drawn in the same frame", "[editor]")
{
    ProjectSession& session = Context().Session;
    const auto passes = [&] { return App.Services().Graphics.Renderer->GetStats().Passes; };

    const MeshID cube = Assets().Database().Find<Mesh>("engine/meshes/SM_Cube.obj");
    REQUIRE(cube);
    REQUIRE_FALSE(Assets().Find(cube));

    const ConstEntity entity = session.GetSceneEditor().Create("Cube", session.GetTop());
    session.SelectEntity(entity);
    FindPanel(Session(), "Scene").Show();
    RunFrames(App);
    const uint32_t before = passes();

    Session().GetWorkspace().AddPanel<EditingPanel>([&]
    {
        REQUIRE(AssetEdits().Load(cube));
        session.GetSceneEditor().Put(entity, AnyValue::Of(MeshRendererComponent{ .MeshAsset = cube }));
    });

    RunFrames(App, 1);
    CHECK(passes() == before + 2);
}

// The panels queue these for after the frame, as they can't change GPU resources in the middle of it
TEST_CASE_METHOD(AssetFixture, "Creating from the Hierarchy's presets, and drawing after asset changes", "[editor]")
{
    const TypeInfo* renderer = &TypeOf<MeshRendererComponent>();

    const auto cube = std::ranges::find(ComponentOf(*renderer)->Presets, "Cube", &ComponentPreset::Name);
    REQUIRE(cube != ComponentOf(*renderer)->Presets.end());

    ConstEntity created;
    Context().Deferred.emplace_back([&]
    {
        created = Context().Session.GetSceneEditor().Create("Cube", Context().Session.GetScene().GetRoot());
        Context().Session.GetSceneEditor().Put(created, FromPreset(*renderer, *cube, Assets().Database()));
        Context().Session.SelectEntity(created);
    });
    RunFrames(App);

    REQUIRE(created);
    CHECK(Assets().Find(created.Get<MeshRendererComponent>().MeshAsset));

    Context().Deferred.emplace_back([&] { AssetEdits().Refresh(); });
    RunFrames(App);

    REQUIRE(created);
    CHECK(Assets().Find(created.Get<MeshRendererComponent>().MeshAsset));
}

TEST_CASE_METHOD(AssetFixture, "Changing a material's shader keeps the scene drawing", "[editor]")
{
    const MaterialID id = Assets().Database().Find<Material>("materials/floor.mat");
    const MaterialHandle before = Resources().Get(id);

    Material data = *Assets().Find(id);
    data.Shader = Assets().Database().Find<Shader>("shaders/own.hlsl");
    AssetEdits().Edit(id, [&](Material& asset) { asset = data; });
    RunFrames(App);

    CHECK(Resources().Get(id) != before);

    // The floor uses this material, and it still has a valid handle or a draw would have failed
    CHECK(App.Services().Graphics.Renderer->GetStats().DrawCalls > 0);
}

TEST_CASE_METHOD(AssetFixture, "Reimporting a texture a panel is showing", "[editor]")
{
    const TextureID id = Assets().Database().Find<Texture>("textures/picture.bmp");

    Context().Session.SelectAsset(id);
    RunFrames(App);

    const TextureImporter flipped{ .FlipY = true };
    Context().ApplyImportSettings(id, AnyValue::CopyOf(ConstAnyPtr(&flipped)));
    RunFrames(App);

    CHECK(Assets().FindSettings<TextureImporter>(id)->FlipY);
}

TEST_CASE_METHOD(AssetFixture, "Deleting a material and a mesh the scene draws keeps it drawing", "[editor]")
{
    // The entity falls back to the default material
    const MaterialID material = Assets().Database().Find<Material>("materials/floor.mat");
    Context().Session.SelectAsset(material);
    RunFrames(App);

    Context().Deferred.emplace_back([&] { REQUIRE(AssetEdits().Delete(material)); });
    RunFrames(App);

    CHECK_FALSE(Context().Session.GetSelectedAsset());
    CHECK(App.Services().Graphics.Renderer->GetStats().DrawCalls > 0);

    // The entity stops drawing its mesh
    const MeshID mesh = Assets().Database().Find<Mesh>("meshes/floor.obj");

    Context().Deferred.emplace_back([&] { REQUIRE(AssetEdits().Delete(mesh)); });
    RunFrames(App);

    CHECK(IsShowing<ProjectSessionMode>(App));
}

// Separate from the broken scene, as a scene that doesn't load never gets to the shader
TEST_CASE("A project with a broken shader still opens", "[editor]")
{
    const TempFolder temp;
    const Project project = MakeProject(temp, "Broken", true);
    temp.Write("Broken/assets/broken.hlsl", "this does not compile");
    temp.Write("Broken/assets/materials/floor.mat", R"({ "shader": "broken.hlsl" })");

    EditorApplication app(TestDesktop(), GetEngineResources(), project.Root());
    RunFrames(app);

    CHECK(IsShowing<ProjectSessionMode>(app));

    CHECK(ExpectLoggedErrors("broken.hlsl") > 0);
    CHECK(ExpectLoggedErrors("materials/floor.mat") > 0);
}

TEST_CASE("A project with a broken scene still opens", "[editor]")
{
    const TempFolder temp;
    const Project project = MakeProject(temp, "Broken", true);
    temp.Write("Broken/assets/scenes/main.scene", "{ not json");

    EditorApplication app(TestDesktop(), GetEngineResources(), project.Root());
    RunFrames(app);

    CHECK(IsShowing<ProjectSessionMode>(app));

    CHECK(ExpectLoggedErrors("scenes/main.scene") > 0);
}

TEST_CASE("A scene that wasn't closed normally is offered again", "[editor]")
{
    const TempFolder temp;
    const Project project = MakeProject(temp, "Crashed", true);
    const std::filesystem::path copy = project.DataDir() / "recovery";

    SceneID id;
    {
        EditorApplication app(TestDesktop(), GetEngineResources(), project.Root());
        RunFrames(app);

        ProjectSession& session = dynamic_cast<ProjectSessionMode&>(app.CurrentMode()).GetSession();
        id = session.GetSceneAsset();
        REQUIRE(id);

        session.GetSceneEditor().Create("Unsaved", session.GetScene().GetRoot());
        session.Update(0.0f);
        session.WriteRecovery();

        // Gone without closing, like a killed process. The recovery files finish what they were writing.
    }

    REQUIRE(std::filesystem::exists(copy / (id.ToString() + ".scene")));

    EditorApplication app(TestDesktop(), GetEngineResources(), project.Root());
    RunFrames(app);

    ProjectSession& session = dynamic_cast<ProjectSessionMode&>(app.CurrentMode()).GetSession();
    REQUIRE(session.GetOfferedRecovery());

    session.RestoreRecovery();
    RunFrames(app);

    CHECK_FALSE(session.GetOfferedRecovery());
    CHECK(session.IsSceneChanged());

    // The restored scene is unsaved, so closing asks
    app.RequestQuit();
    RunFrames(app);

    CHECK(app.IsRunning());
    REQUIRE(session.IsClosePending());

    REQUIRE(session.SaveAllAndClose());
    CHECK_FALSE(app.IsRunning());
}

// Where the pointer finds an item of a window, going over it. Nothing when the window shows no such item.
static std::optional<ImVec2> Find(EditorApplication& app, const ImGuiWindow& window, ImGuiID item)
{
    for (float y = window.Pos.y + 4.0f; y < window.Pos.y + window.Size.y; y += 12.0f)
    {
        for (float x = window.Pos.x + 16.0f; x < window.Pos.x + window.Size.x; x += 32.0f)
        {
            ImGui::GetIO().AddMousePosEvent(x, y);
            RunFrames(app, 2);

            if (ImGui::GetCurrentContext()->HoveredId == item)
                return ImVec2(x, y);
        }
    }

    return std::nullopt;
}

static ImVec2 Require(EditorApplication& app, const ImGuiWindow& window, ImGuiID item)
{
    const std::optional<ImVec2> at = Find(app, window, item);
    REQUIRE(at);
    return *at;
}

// The mouse as a hand does it: it is there, and the button goes down and up in frames of their own
static void Click(EditorApplication& app, ImVec2 at)
{
    ImGui::GetIO().AddMousePosEvent(at.x, at.y);
    RunFrames(app, 2);

    for (const bool down : { true, false })
    {
        ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down);
        RunFrames(app, 1);
    }
}

// Far enough apart in time not to be the second of a double-click
static void LetDoubleClickPass(EditorApplication& app)
{
    const double until = ImGui::GetTime() + ImGui::GetIO().MouseDoubleClickTime;
    while (ImGui::GetTime() <= until)
        RunFrames(app, 1);
}

TEST_CASE("A double-click opens a listed project, and a single click only selects it", "[editor]")
{
    const TempFolder temp;
    const Project project = MakeProject(temp, "Clicked", false);
    crimson::editor::RecentProjects(crimson::editor::paths::UserConfigFolder() / "recent_projects.json").Add(project);

    EditorApplication app(TestDesktop(), GetEngineResources(), {});
    RunFrames(app);

    const ImGuiWindow& list = crimson::tests::WindowNamed("##List");
    const ImVec2 row = Require(app, list, crimson::tests::In(list.ID, project.Root().string()));

    Click(app, row);
    RunFrames(app);
    CHECK(IsShowing<ProjectManagerMode>(app));

    LetDoubleClickPass(app);
    Click(app, row);
    Click(app, row);
    RunFrames(app);
    CHECK(IsShowing<ProjectSessionMode>(app));
}

TEST_CASE_METHOD(AssetFixture, "In the Assets panel a double-click enters a folder and opens a scene, and a click only selects", "[editor]")
{
    Temp.Write("Assets/assets/scenes/other.scene", R"({ "version": 1, "entities": [] })");
    AssetEdits().Refresh();
    RunFrames(App);

    const AssetID other = Assets().Database().FindId("scenes/other.scene");
    const SceneID open = Context().Session.GetSceneAsset();
    REQUIRE(other);
    REQUIRE(AssetID(open) != other);

    const ImGuiWindow& grid = crimson::tests::WindowNamed("##Grid");
    const ImGuiID folderId = crimson::tests::In(crimson::tests::In(grid.ID, "scenes"), "##Folder");
    const ImVec2 folder = Require(App, grid, folderId);

    LetDoubleClickPass(App);
    Click(App, folder);
    RunFrames(App);
    LetDoubleClickPass(App);
    CHECK(Find(App, grid, folderId)); // still at the top
    LetDoubleClickPass(App);

    Click(App, folder);
    Click(App, folder);
    RunFrames(App);

    // By the scopes the panel puts a tile in: the asset, and what kind of tile it is
    const ImGuiID scope = crimson::tests::In(grid.ID, std::hash<AssetID>{}(other));
    const ImGuiID kind = crimson::tests::In(scope, static_cast<int>(crimson::editor::asset_tiles::TileKind::File));
    const ImVec2 tile = Require(App, grid, crimson::tests::In(kind, "##Asset"));
    LetDoubleClickPass(App);

    Click(App, tile);
    RunFrames(App);
    CHECK(Context().Session.GetSelectedAsset() == other);
    CHECK(Context().Session.GetSceneAsset() == open);

    LetDoubleClickPass(App);
    Click(App, tile);
    Click(App, tile);
    RunFrames(App);
    CHECK(AssetID(Context().Session.GetSceneAsset()) == other);
}

TEST_CASE_METHOD(AssetFixture, "One button of the top line starts the game and stops it", "[editor]")
{
    const ImGuiWindow& bar = crimson::tests::WindowNamed("##MainMenuBar");
    const ImVec2 button = Require(App, bar, crimson::tests::In(crimson::tests::In(bar.ID, "##MenuBar"), "###Play"));

    Click(App, button);
    RunFrames(App);
    CHECK(Context().Session.GetPlayMode().IsPlaying());

    LetDoubleClickPass(App);
    Click(App, button);
    RunFrames(App);
    CHECK_FALSE(Context().Session.GetPlayMode().IsPlaying());
}

TEST_CASE_METHOD(AssetFixture, "Stop goes back to the Scene view that Play covered, unless a tab was picked while playing", "[editor]")
{
    auto& scene = FindPanel(Session(), "Scene");
    auto& game = FindPanel(Session(), "Game");

    const ImGuiWindow& bar = crimson::tests::WindowNamed("##MainMenuBar");
    const ImVec2 button = Require(App, bar, crimson::tests::In(crimson::tests::In(bar.ID, "##MenuBar"), "###Play"));

    const auto playOrStop = [&]
    {
        LetDoubleClickPass(App);
        Click(App, button);
        RunFrames(App);
    };

    REQUIRE(scene.IsVisible());

    playOrStop();
    REQUIRE(game.IsVisible());
    playOrStop();
    CHECK(scene.IsVisible());

    // Started from the Game view
    game.Show();
    RunFrames(App);
    playOrStop();
    playOrStop();
    CHECK(game.IsVisible());

    // Looked at the Scene view and came back while playing
    scene.Show();
    RunFrames(App);
    playOrStop();
    scene.Show();
    RunFrames(App);
    game.Show();
    RunFrames(App);
    playOrStop();
    CHECK(game.IsVisible());
}

TEST_CASE_METHOD(AssetFixture, "A click on the Scene view's floating bar doesn't reach the picture", "[editor]")
{
    ProjectSession& session = Context().Session;
    const ConstEntity entity = session.GetSceneEditor().Create("Selected", session.GetTop());
    session.SelectEntity(entity);

    auto& scene = dynamic_cast<crimson::editor::ViewportPanel&>(FindPanel(Session(), "Scene"));
    scene.Show();
    RunFrames(App);

    // Between the bar's line and its first tool, where there is no button
    const glm::vec2 onBar = scene.GetImagePosition() + glm::vec2(10.0f);
    Click(App, ImVec2(onBar.x, onBar.y));
    RunFrames(App);
    CHECK(session.GetSelected() == entity);

    // The same click right of the bar is one into the empty scene
    Click(App, ImVec2(onBar.x + 400.0f, onBar.y));
    RunFrames(App);
    CHECK_FALSE(session.GetSelected());
}

TEST_CASE_METHOD(AssetFixture, "The Game view's shape is picked at the end of its tab's line", "[editor]")
{
    auto& game = dynamic_cast<GamePanel&>(FindPanel(Session(), "Game"));
    game.Show();
    RunFrames(App);

    const ImGuiDockNode& node = *WindowNamed("Game").DockNode;
    const ImGuiID shape = In(In(In(node.HostWindow->ID, static_cast<int>(node.ID)), "Game"), "##Shape");
    Click(App, Require(App, *node.HostWindow, shape));
    RunFrames(App);

    ImGui::ActivateItemByID(In(WindowNamed("##Combo").ID, "21:9"));
    RunFrames(App);
    CHECK(game.Ratio() == 21.0f / 9.0f);
}

TEST_CASE("Gizmos are faded where the scene's depth hides them", "[editor][gizmos]")
{
    constexpr uint32_t kSize = 64;
    editor::GizmoRenderer renderer(*Gpu().GPUResources, GetEngineResources());
    OffscreenTarget target(kSize, kSize);

    // As the scene's, which unlike the target's own is sampled
    GpuResourceManager& gpu = *Gpu().GPUResources;
    const TextureHandle depth = gpu.CreateTexture({ .Width = kSize, .Height = kSize, .Format = TextureFormat::Depth32F,
                                                    .Usage = TextureUsage::DepthStencilAttachment | TextureUsage::Sampled }, nullptr);

    // Looking down -Z, a unit to the edge of the picture
    const CameraView view{ glm::mat4(1.0f), glm::orthoRH_ZO(-1.0f, 1.0f, -1.0f, 1.0f, 0.0f, 10.0f), glm::vec3(0.0f) };

    editor::GizmoList list;
    const editor::ui::Color white{ 1.0f, 1.0f, 1.0f, 1.0f };

    // One in the top half and one in the bottom half at the same depth, each between two rows of pixels, which it covers
    list.Lines.push_back({ { -1.0f, 0.5f, -5.0f }, { 1.0f, 0.5f, -5.0f }, white, entt::null, false });
    list.Lines.push_back({ { -1.0f, -0.5f, -5.0f }, { 1.0f, -0.5f, -5.0f }, white, entt::null, false });

    RenderOneFrame([&](FrameRecorder& frame)
    {
        // As if a wall were before the lines in the bottom half, and behind them in the top one
        const auto clear = [&](int32_t bottom, float to)
        {
            frame.AddPass({ .Name = "Depth", .Colors = { target.Color() }, .Depth = depth,
                            .Clear = { .Flags = ClearFlags::Color | ClearFlags::Depth, .Color = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f), .Depth = to },
                            .Viewport = RenderRect{ 0, bottom, kSize, kSize / 2 } });
        };
        clear(0, 0.2f);
        clear(static_cast<int32_t>(kSize / 2), 0.8f);

        renderer.Record(frame, list, view, target.Color(), depth, { kSize, kSize }, 1.0f);
    });

    const Image image = target.Read();
    const int front = image.AtClip(0.0f, 0.5f).r;
    const int behind = image.AtClip(0.0f, -0.5f).r;

    CHECK(front > 200);
    CHECK(behind > 30);
    CHECK(behind < front / 2);
    CHECK(IsNear(image.AtClip(0.0f, 0.0f), glm::ivec3(0, 0, 0)));

    gpu.DestroyTexture(depth);
}
