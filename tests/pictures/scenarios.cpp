#include "pictures/scenarios.hpp"

#include <array>
#include <string>

#include <crimson/core/log.hpp>
#include <crimson/editor/ui/icons.hpp>
#include <crimson/physics/physics_components.hpp>
#include <crimson/game/behaviour.hpp>
#include <crimson/scene/components.hpp>

#include "pictures/gallery.hpp"
#include "support/imgui_items.hpp"

namespace crimson::pictures
{
    using tests::In;
    using tests::WindowNamed;

    constexpr glm::uvec2 kWindow{ 1600, 900 };
    constexpr glm::uvec2 kProjectManager{ 1120, 630 };

    static void ShowEntity(Stage& stage, std::string_view name)
    {
        stage.OpenProject(Sample::Models);
        stage.SelectEntity(name);
    }

    // As the mockup starts
    static void ShowStart(Stage& stage)
    {
        stage.OpenProject(Sample::Mockup);
        stage.ShowAsset("props/house.glb#Walls");
        stage.SelectEntity("Bunny");
    }

    // In a window of that size after the one it opened at, as after leaving the maximized window
    static void ShowStartResized(Stage& stage, glm::uvec2 size)
    {
        ShowStart(stage);
        stage.Resize(size);
    }

    static void ShowNarrowInspector(Stage& stage)
    {
        ShowEntity(stage, "Ball");
        stage.SetPanelWidth("Inspector", 270.0f);
    }

    // The Bunny in the narrowest the Inspector gets, with a name and numbers that don't fit
    static void ShowSlimInspector(Stage& stage)
    {
        ShowStart(stage);
        stage.SetPanelWidth("Inspector", 250.0f);
    }

    // As wide as an Inspector, with an entry held where it would go
    static void ShowDraggedEntry(Stage& stage)
    {
        stage.ShowGallery(gallery::DrawLists);

        const ImGuiID list = In(In(WindowNamed("Gallery").ID, "##Rows"), "Materials");
        stage.DragOnto(In(In(list, std::size_t{ 0 }), "##Grip"), In(In(list, std::size_t{ 2 }), "##Grip"), ImVec2(0.0f, 4.0f));
    }

    static void ShowSizedInspector(Stage& stage, float width, std::string_view name)
    {
        ShowStart(stage);
        stage.SelectEntity(name);
        stage.SetPanelWidth("Inspector", width);
    }

    static void ShowTextGallery(Stage& stage)
    {
        stage.ShowGallery(gallery::DrawText);
        stage.Point(In(WindowNamed("Gallery").ID, "Button"));
    }

    // A scrolling area or a popup, by part of the name ImGui gives it
    static const ImGuiWindow& ChildWindow(std::string_view id)
    {
        for (const ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
        {
            if (std::string_view(window->Name).find(id) != std::string_view::npos)
                return *window;
        }

        throw std::runtime_error(std::format("There is no area {}", id));
    }

    static void PressInBar(Stage& stage, const char* menu)
    {
        stage.Press(In(In(WindowNamed("##MainMenuBar").ID, "##MenuBar"), menu), menu);
    }

    static void ShowCreateMenu(Stage& stage)
    {
        ShowStart(stage);
        PressInBar(stage, "Create");

        // By where the second line is, as Point moves the focus, which closes a menu of the bar
        const ImGuiWindow& menu = ChildWindow("###Menu_00");
        // Twice, as ImGui takes the pointer to have moved only from where it already was
        ImGui::GetIO().AddMousePosEvent(menu.Pos.x + 30.0f, menu.Pos.y + 6.0f + 28.0f * 1.5f);
        stage.Run(0.1f);
        ImGui::GetIO().AddMousePosEvent(menu.Pos.x + 40.0f, menu.Pos.y + 6.0f + 28.0f * 1.5f);
        stage.Run(0.2f);

        if (ImGui::GetCurrentContext()->HoveredId != In(menu.ID, "##3D Object"))
            throw std::runtime_error("The Create menu has no 3D Object on its second line");
    }

    // The id of an entity's row in the Hierarchy, which is under those of the rows it is in. The entity ends up selected.
    static ImGuiID RowOf(Stage& stage, std::string_view name)
    {
        stage.SelectEntity(name);
        editor::ProjectSession& session = stage.Session().GetSession();

        const auto row = [&](const auto& self, ConstEntity entity) -> ImGuiID
        {
            const ConstEntity parent = session.GetScene().GetEntity(entity.Get<RelationshipComponent>().Parent);
            const ImGuiID under = parent ? self(self, parent) : WindowNamed("Hierarchy").ID;
            return In(In(under, static_cast<int>(std::hash<EntityID>{}(entity.Get<IdComponent>().Id))), "##Entity");
        };

        return row(row, session.GetSelected());
    }

    static void ShowHierarchy(Stage& stage)
    {
        ShowStart(stage);
        stage.Point(RowOf(stage, "Camera"));
        stage.SelectEntity("Bunny");
    }

    static void ShowSearchedHierarchy(Stage& stage)
    {
        ShowStart(stage);
        stage.Press(In(WindowNamed("Hierarchy").ID, "##Search"), "the Hierarchy's search");
        ImGui::GetIO().AddInputCharactersUTF8("sp");
        stage.Run(0.1f);
    }

    static void ShowSlimHierarchy(Stage& stage)
    {
        ShowStart(stage);
        stage.SetPanelWidth("Hierarchy", 170.0f);
    }

    static void ShowRename(Stage& stage)
    {
        ShowStart(stage);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_F2, true);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_F2, false);
        stage.Run(0.2f);
    }

    // With an entity held, and the other rows as they would take it
    static void ShowDrop(Stage& stage, std::string_view held, std::string_view over, ImVec2 offset)
    {
        ShowStart(stage);
        const ImGuiID target = RowOf(stage, over);
        const ImGuiID row = RowOf(stage, held);
        stage.SelectEntity("Bunny");
        stage.DragOnto(row, target, offset);
    }

    static void ShowEntityMenu(Stage& stage)
    {
        ShowStart(stage);

        stage.RightClick(RowOf(stage, "Bunny"));
    }

    static void ShowViewMenu(Stage& stage)
    {
        ShowStart(stage);
        PressInBar(stage, "View");
    }

    // The Mockup scene seen from near the entity, as F frames it, with it selected
    static void ShowNear(Stage& stage, std::string_view framed, std::string_view selected)
    {
        ShowStart(stage);
        stage.SelectEntity(framed);

        editor::ProjectSessionMode& session = stage.Session();
        session.GetContext().FocusEntity(session.GetSession().GetSelected());

        stage.SelectEntity(selected);
    }

    // The same with its handles
    static void ShowShapeTool(Stage& stage, std::string_view entity)
    {
        ShowNear(stage, entity, entity);
        stage.Press(In(In(ChildWindow("##FloatingBar").ID, "Edit shape"), editor::ui::icons::kEditShape), "Edit shape");
    }

    // With the Gizmos menu open
    static const ImGuiWindow& OpenGizmoMenu(Stage& stage)
    {
        stage.Press(In(ChildWindow("##FloatingBar").ID, "Gizmos"), "Gizmos");
        return ChildWindow("##Popup_");
    }

    static void ShowGizmoMenu(Stage& stage)
    {
        ShowNear(stage, "Bunny", "Bunny");
        OpenGizmoMenu(stage);
    }

    // Every light's, collider's and trigger's shapes, also those behind what stands in front of them
    static void ShowAllGizmos(Stage& stage)
    {
        ShowNear(stage, "House", "House");
        const ImGuiID menu = OpenGizmoMenu(stage).ID;

        for (const char* type : { "light", "collider", "trigger" })
            stage.Press(In(In(In(menu, type), "Shapes"), "All"), type);
    }

    static void ShowRowGallery(Stage& stage)
    {
        stage.ShowGallery(gallery::DrawRows);
        stage.Point(In(ChildWindow("##Column").ID, "Physics"));
    }

    static void ShowControlGallery(Stage& stage, const char* pointed)
    {
        stage.ShowGallery(gallery::DrawControls);
        stage.Point(In(WindowNamed("Gallery").ID, pointed));
    }

    // With the list open and the pointer on a line of it
    static void ShowListGallery(Stage& stage)
    {
        stage.ShowGallery(gallery::DrawControls);
        stage.Press(In(WindowNamed("Gallery").ID, "##Shape"), "the list");
        stage.Run(0.1f);
        stage.Point(In(ChildWindow("##Combo").ID, "Sphere"));
    }

    // The id of a gallery field's row, under which its widgets are
    static ImGuiID FieldRow(const char* label)
    {
        return In(In(WindowNamed("Gallery").ID, "##Rows"), label);
    }

    static void ShowFieldGallery(Stage& stage)
    {
        stage.ShowGallery(gallery::DrawFields);
        stage.Point(In(FieldRow("Friction"), "##Slider"));
    }

    static void ShowTypedField(Stage& stage)
    {
        stage.ShowGallery(gallery::DrawFields);
        stage.Press(In(FieldRow("Distance"), "##Value"), "the Distance field");
    }

    // With the button still down, so the exact value is in its bubble
    static void ShowDraggedField(Stage& stage)
    {
        stage.ShowGallery(gallery::DrawFields);
        const ImGuiID field = In(FieldRow("Distance"), "##Value");
        stage.DragOnto(field, field, ImVec2(60.0f, 3.0f));
    }

    static void ShowDraggedSlider(Stage& stage)
    {
        stage.ShowGallery(gallery::DrawFields);
        const ImGuiID slider = In(FieldRow("Friction"), "##Slider");
        stage.DragOnto(slider, slider, ImVec2(40.0f, 2.0f));
    }

    static void ShowPanel(Stage& stage, std::string_view title)
    {
        stage.OpenProject(Sample::Models);
        stage.ShowPanel(title);
    }

    static void ShowMaterial(Stage& stage, Sample sample, std::string_view path)
    {
        stage.OpenProject(sample);
        stage.SelectAsset(path);
        stage.ShowAsset(path);
    }

    // The folder of the model with its parts out, one of them or the model selected, and the pointer at that place in the
    // Assets panel's grid
    static void ShowAssetParts(Stage& stage, std::string_view selected, ImVec2 pointed)
    {
        ShowStart(stage);
        stage.SelectAsset(selected);

        const ImVec2 grid = ChildWindow("##Grid").Pos;
        stage.PointAt({ grid.x + pointed.x, grid.y + pointed.y });
    }

    static void ShowLargeTiles(Stage& stage)
    {
        ShowStart(stage);
        const ImGuiID slider = In(WindowNamed("Assets").ID, "##TileSize");
        stage.DragOnto(slider, slider, ImVec2(55.0f, 0.0f));
    }

    // The editor itself would open the last scene, or the first by name
    static void OpenSponza(Stage& stage)
    {
        stage.OpenProject(Sample::Docs);
        editor::ProjectSession& session = stage.Session().GetSession();
        const AssetDatabase& assets = session.GetAssets().Database();
        session.OpenScene(assets.As<SceneAsset>(assets.FindId("scenes/main.scene")));
        stage.Run(1.0f);

        // Brighter than one walks it, as a small picture swallows the shadows
        SceneSettings settings = session.GetScene().GetSettings();
        settings.Environment.Exposure = 7.0f;
        session.GetSceneEditor().SetSettings(settings);
    }

    // A camera at a place in Sponza, in the model's centimeters, so the pictures don't depend on where the project has it
    static ConstEntity AddCamera(Stage& stage, glm::vec3 from, glm::vec3 to)
    {
        stage.SelectEntity("sponza");
        editor::ProjectSession& session = stage.Session().GetSession();
        editor::SceneEditor& scene = session.GetSceneEditor();

        const glm::vec3 origin(session.GetSelected().Get<WorldTransformComponent>().Matrix[3]);
        const glm::vec3 position = origin + from * 0.01f;

        const ConstEntity camera = scene.Create("Camera", session.GetScene().GetRoot());
        scene.Put(camera, AnyValue::New(TypeOf<CameraComponent>()));
        scene.Edit<TransformComponent>(camera, [&](TransformComponent& transform)
        {
            transform.Position = position;
            transform.Rotation = glm::quatLookAt(glm::normalize(origin + to * 0.01f - position), glm::vec3(0.0f, 1.0f, 0.0f));
        });
        stage.Run(0.1f);
        return camera;
    }

    static void ShowSponza(Stage& stage, glm::vec3 from, glm::vec3 to)
    {
        OpenSponza(stage);
        stage.Session().GetSceneView().LookThrough(AddCamera(stage, from, to));
    }

    static void ShowDocsOverview(Stage& stage)
    {
        ShowSponza(stage, { 600.0f, 180.0f, 100.0f }, { -600.0f, 420.0f, -250.0f });
        stage.SelectEntity("Sun");
    }

    static void ShowDocsMaterial(Stage& stage)
    {
        ShowSponza(stage, { -850.0f, 170.0f, -40.0f }, { -1250.0f, 170.0f, -40.0f });
        stage.SelectAsset("Sponza-master/SM_Sponzan.obj#Material__25");
        stage.ShowAsset("Sponza-master/SM_Sponzan.obj#Material__25");
    }

    static void ShowDocsPlaying(Stage& stage)
    {
        OpenSponza(stage);
        const ConstEntity camera = AddCamera(stage, { -950.0f, 600.0f, -40.0f }, { 300.0f, 250.0f, -40.0f });
        editor::ProjectSession& session = stage.Session().GetSession();
        SceneSettings settings = session.GetScene().GetSettings();
        settings.MainCamera = CameraID(camera.Get<IdComponent>().Id);
        session.GetSceneEditor().SetSettings(settings);
        stage.Press(In(In(WindowNamed("##MainMenuBar").ID, "##MenuBar"), "###Play"), "Play");
        stage.Run(1.5f);
    }

    static void ShowDocsModel(Stage& stage)
    {
        ShowSponza(stage, { 1100.0f, 250.0f, -40.0f }, { -200.0f, 260.0f, -40.0f });
        stage.SelectAsset("Sponza-master/SM_Sponzan.obj");
        stage.ShowAsset("Sponza-master/SM_Sponzan.obj");
    }

    // Opened and closed again, so the project has its picture
    static void ShowDocsProjects(Stage& stage)
    {
        ShowDocsOverview(stage);
        stage.CloseProject();
    }

    static void ShowConsole(Stage& stage)
    {
        ShowPanel(stage, "Console");

        // Without what the program has logged so far, which depends on what ran before
        stage.Press(In(WindowNamed("Console").ID, "###Clear"), "the Console's Clear button");

        LOG_INFO("[Assets] Imported meshes/house.glb");
        LOG_WARN("[Assets] materials/brick.mat isn't used by any mesh");
        LOG_ERROR("[Shaders] shaders/water.hlsl doesn't compile\nwater.hlsl:12:18: error: undeclared identifier 'foam'");
        LOG_INFO("[Editor] Saved scenes/main.scene");
        stage.Run(0.1f);

        // The error is the third message
        stage.Press(In(In(ChildWindow("##Logs").ID, 2), "##Row"), "the error's row");
    }

    // The stats only have times while the game runs
    static void ShowGameStats(Stage& stage)
    {
        ShowStart(stage);
        stage.ShowPanel("Game");
        stage.Press(In(In(WindowNamed("##MainMenuBar").ID, "##MenuBar"), "###Play"), "Play");
        stage.Run(1.5f);
    }

    static void ShowNotifications(Stage& stage)
    {
        ShowStart(stage);
        LOG_ERROR("[Shader] shaders/water.hlsl doesn't compile");
        LOG_ERROR("[Shader] shaders/water.hlsl doesn't compile");
        LOG_WARN("[Assets] meshes/house.glb can't be read, as the file is cut off in the middle of its second mesh");
        stage.Run(0.3f);
    }

    static void ShowProjectSettings(Stage& stage, std::string_view page)
    {
        stage.ShowPanel("Project Settings");
        stage.Press(In(WindowNamed("##Pages").ID, page), page);
    }

    // The settings of the mockup's project, at a page
    static void ShowSettings(Stage& stage, std::string_view page)
    {
        ShowStart(stage);
        ShowProjectSettings(stage, page);
    }

    // The id of an action's line and what is under it, on the Input page
    static ImGuiID ActionScope(Stage& stage, size_t map, size_t action)
    {
        const InputActions& actions = *stage.Session().GetSession().GetProjectSettings().Input;
        const ImGuiID body = WindowNamed("##Input").ID;

        return In(In(body, std::hash<AssetID>{}(actions.Maps[map].Id.Uuid)), std::hash<ActionID>{}(actions.Maps[map].Actions[action].Id));
    }

    static ImGuiID UnfoldAction(Stage& stage, size_t action)
    {
        ShowSettings(stage, "Input");

        const ImGuiID scope = ActionScope(stage, 0, action);
        stage.Press(In(In(scope, "##Action"), "##Fold"), "the action's arrow");
        return scope;
    }

    static void ShowUnfoldedAction(Stage& stage)
    {
        UnfoldAction(stage, 0);
    }

    static void ShowListening(Stage& stage)
    {
        const ImGuiID scope = UnfoldAction(stage, 2);
        stage.Press(In(In(In(scope, "KeyboardMouse"), static_cast<int>(ActionPart::Whole)), "##Add"), "the + after the keys");
    }

    static void ShowPointedKey(Stage& stage)
    {
        UnfoldAction(stage, 0);
        stage.PointAt({ 613.0f, 315.0f }); // the W after Up
    }

    // Scrolled to the end, with the pointer on a box of the table
    static void ShowCollisions(Stage& stage)
    {
        ShowSettings(stage, "Physics");

        ImGuiWindow& body = WindowNamed("##Physics");
        ImGui::SetScrollY(&body, body.ScrollMax.y);
        stage.Run(0.1f);
        stage.PointAt({ 660.0f, 676.0f });
    }

    static void ShowUnsavedDialog(Stage& stage)
    {
        ShowStart(stage);

        auto& session = stage.Session().GetSession();
        session.GetSceneEditor().Create("Unsaved", session.GetScene().GetRoot());
        stage.Session().RequestClose([] {});
        stage.Run(0.3f);
    }

    static void ShowNewProjectDialog(Stage& stage)
    {
        stage.ShowProjectManager({ Sample::Models });
        stage.Press(In(WindowNamed("##Sidebar").ID, "New Project"), "New Project");
        ImGui::GetIO().AddInputCharactersUTF8("Marble Run");
        stage.Run(0.3f);
    }

    static void ShowGameWithoutCamera(Stage& stage)
    {
        ShowStart(stage);
        stage.SelectEntity("Camera");

        for (const bool down : { true, false })
        {
            ImGui::GetIO().AddKeyEvent(ImGuiKey_Delete, down);
            stage.Run(0.1f);
        }

        stage.ShowPanel("Game");
    }

    // The Assets panel's menu of the tile at that place of the grid, and then the menu's line of that name
    static void PickAssetMenu(Stage& stage, ImVec2 tile, const char* line)
    {
        ShowStart(stage);

        const ImVec2 grid = ChildWindow("##Grid").Pos;
        stage.PointAt({ grid.x + tile.x, grid.y + tile.y });

        for (const bool down : { true, false })
        {
            ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Right, down);
            stage.Run(0.1f);
        }

        stage.Press(In(In(WindowNamed("##Popup").ID, std::string("##") + line), ""), line);
        stage.Run(0.3f);
    }

    static void ShowDeleteDialog(Stage& stage)
    {
        PickAssetMenu(stage, { 145.0f, 51.0f }, "Delete...");
    }

    static void ShowNameProblem(Stage& stage)
    {
        PickAssetMenu(stage, { 145.0f, 51.0f }, "Rename...");
        ImGui::GetIO().AddInputCharactersUTF8("floor");
        stage.Run(0.3f);
    }

    // Of the selected entity, by which the Inspector scopes what it draws of it
    static ImGuiID InspectedEntity(Stage& stage)
    {
        return In(WindowNamed("Inspector").ID, stage.Session().GetSession().GetSelected().Get<IdComponent>().Id.ToString());
    }

    static ImGuiID MeshRendererRows(Stage& stage)
    {
        const TypeInfo& renderer = TypeOf<MeshRendererComponent>();
        return In(In(InspectedEntity(stage), renderer.Name), renderer.Id);
    }

    // What needs a rigid body on its own entity
    class Lifter : public Behaviour
    {
    public:
        ComponentID<RigidBodyComponent> Body;
    };

    static void Describe(BehaviourBuilder<Lifter>& lifter) { lifter.Named("lifter", "Lifter").Require(&Lifter::Body); }

    // The menu of a component that another one on the entity requires
    static void ShowRequiredComponentMenu(Stage& stage)
    {
        ShowStart(stage);
        stage.SelectEntity("House");

        editor::ProjectSession& session = stage.Session().GetSession();
        session.GetSceneEditor().Put(session.GetSelected(), AnyValue::New(TypeOf<RigidBodyComponent>()));
        session.GetSceneEditor().Put(session.GetSelected(), AnyValue::New(TypeOf<Lifter>()));
        stage.Settle();

        stage.RightClick(In(InspectedEntity(stage), TypeOf<RigidBodyComponent>().Name));
    }

    // Opens the picker of the asset field in that row
    static void PressPick(Stage& stage, ImGuiID row, const char* field)
    {
        stage.Press(In(In(row, static_cast<int>(In(row, "##Asset"))), "##Pick"), field);
    }

    static void ShowMeshPicker(Stage& stage)
    {
        ShowStart(stage);
        stage.SelectEntity("House");
        PressPick(stage, In(MeshRendererRows(stage), "Mesh"), "the Mesh field's picker button");
    }

    // Materials open as pictures
    static void ShowMaterialPicker(Stage& stage)
    {
        ShowStart(stage);
        stage.SelectEntity("House");

        // The second slot
        PressPick(stage, In(In(MeshRendererRows(stage), 1), "Roof"), "the Roof's picker button");
    }

    static void ShowAddComponent(Stage& stage)
    {
        ShowStart(stage);
        stage.SelectEntity("House");
        stage.Press(In(InspectedEntity(stage), "Add Component"), "Add Component");
    }

    static void ShowAddComponentSearch(Stage& stage)
    {
        ShowAddComponent(stage);
        ImGui::GetIO().AddInputCharactersUTF8("li");
        stage.Run(0.1f);
    }

    static void ShowFilled(Stage& stage, const char* panel, glm::vec2 pointed)
    {
        ShowStart(stage);
        stage.ShowPanel(panel);

        for (const auto& shown : stage.Session().GetWorkspace().Panels())
        {
            if (shown->Info().Title == panel)
                stage.Session().GetWorkspace().ToggleFill(*shown);
        }

        stage.Run(0.3f);
        stage.PointAt(pointed);
    }

    static void ShowTabMenu(Stage& stage)
    {
        ShowStart(stage);
        stage.PointAt({ 30.0f, 56.0f });

        for (const bool down : { true, false })
        {
            ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Right, down);
            stage.Run(0.1f);
        }

        stage.PointAt({ 60.0f, 80.0f });
    }

    static void ShowAddAction(Stage& stage)
    {
        ShowSettings(stage, "Input");
        stage.PointAt({ 572.0f, 461.0f });

        for (const bool down : { true, false })
        {
            ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down);
            stage.Run(0.1f);
        }

        stage.Run(0.2f);
    }

    // A window of settings made as small as it gets, at a page
    static void ShowSmallest(Stage& stage, const char* window, const char* page)
    {
        ShowStart(stage);
        stage.ShowPanel(window);
        stage.Press(In(WindowNamed("##Pages").ID, page), page);
        ImGui::SetWindowSize(window, ImVec2(1.0f, 1.0f));
        stage.Run(0.3f);
    }

    static void ShowSmallestAction(Stage& stage)
    {
        UnfoldAction(stage, 0);
        ImGui::SetWindowSize("Project Settings", ImVec2(1.0f, 1.0f));
        stage.Run(0.3f);
    }

    static void ShowPreferences(Stage& stage, const char* page)
    {
        ShowStart(stage);
        stage.ShowPanel("Preferences");
        stage.Press(In(WindowNamed("##Pages").ID, page), page);
    }

    // Equal values, at a width where the letters' own widths would leave one field less room than another
    static void ShowEqualNumbers(Stage& stage, float width)
    {
        ShowStart(stage);
        editor::ProjectSession& session = stage.Session().GetSession();
        session.GetSceneEditor().Edit<TransformComponent>(session.GetSelected(), [](TransformComponent& transform)
        {
            transform.Scale = glm::vec3(0.005f);
        });
        stage.SetPanelWidth("Inspector", width);
    }

    // The first action open with W held, and the pointer on the W of its line
    static void ShowHeldKey(Stage& stage)
    {
        UnfoldAction(stage, 0);
        stage.PointAt({ 767.0f, 235.0f });

        KeyPressEvent press(KeyPosition::W, Key::W, KeyModifiers::None, false);
        stage.Send(press);
        stage.Run(0.3f);
    }

    static void ShowSmallNumbers(Stage& stage)
    {
        ShowStart(stage);
        editor::ProjectSession& session = stage.Session().GetSession();
        session.GetSceneEditor().Edit<TransformComponent>(session.GetSelected(), [](TransformComponent& transform)
        {
            transform.Position = { 0.003f, -0.0001f, 0.5f };
        });
        stage.SetPanelWidth("Inspector", 250.0f);
    }

    // The values of the mockup, which the Inspector has room for only where it is wide
    static void ShowLongNumbers(Stage& stage, float width)
    {
        ShowStart(stage);
        editor::ProjectSession& session = stage.Session().GetSession();
        session.GetSceneEditor().Edit<TransformComponent>(session.GetSelected(), [](TransformComponent& transform)
        {
            transform.Position = { 1250000.0f, 0.0032f, 12.0f };
            transform.Scale = { 1.0f / 3.0f, 1e-7f, 1e20f };
        });
        stage.SetPanelWidth("Inspector", width);
    }

    static void ShowScale(Stage& stage, int percent)
    {
        ShowStart(stage);
        stage.Settings().SetUiScale(percent);
        stage.Run(0.3f);
    }

    static void Click(Stage& stage, ImVec2 at)
    {
        stage.PointAt({ at.x, at.y });

        for (const bool down : { true, false })
        {
            ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down);
            stage.Run(0.1f);
        }
    }

    // Playing, with the game given the input by a click into its picture
    static void ShowGameInput(Stage& stage, glm::uvec2 size)
    {
        ShowGameStats(stage);
        stage.Resize(size);
        const ImGuiWindow& game = WindowNamed("Game");
        Click(stage, ImVec2(game.Pos.x + game.Size.x * 0.5f, game.Pos.y + game.Size.y * 0.6f));
    }

    // The stats with the rest unfolded, in a window of a size
    static void ShowMoreStats(Stage& stage, glm::uvec2 size)
    {
        ShowGameStats(stage);
        stage.Resize(size);
        stage.Press(In(ChildWindow("##PictureCard").ID, "##Fold"), "More");
        stage.Run(0.5f);
    }

    // A panel's tab held over a place in another panel, with the button still down
    static void ShowDocking(Stage& stage, const char* panel, const char* over, ImVec2 fromMiddle)
    {
        ShowStart(stage);
        const ImRect tab = WindowNamed(panel).DC.DockTabItemRect;
        const ImGuiDockNode& node = *WindowNamed(over).DockNode;
        const ImVec2 from = tab.GetCenter();
        const ImVec2 to(node.Pos.x + node.Size.x * 0.5f + fromMiddle.x, node.Pos.y + node.Size.y * 0.5f + fromMiddle.y);

        stage.PointAt({ from.x, from.y });
        ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        stage.Run(0.1f);

        for (int step = 1; step <= 8; ++step)
        {
            const float t = static_cast<float>(step) / 8.0f;
            ImGui::GetIO().AddMousePosEvent(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t);
            stage.Run(0.05f);
        }

        stage.Run(0.3f);
    }

    // Takes a panel out of the dock, and returns the window of the dock node that then floats, which has its place and size
    static std::string Undock(Stage& stage, const char* panel)
    {
        // By the whole name, as "Scene" is in that of the Scene Settings too
        ImGui::DockContextQueueUndockWindow(ImGui::GetCurrentContext(), ImGui::FindWindowByName(panel));
        stage.Run(0.5f);

        return ImGui::FindWindowByName(panel)->DockNode->HostWindow->Name;
    }

    // Dragged out of the dock and made as small as it gets
    static void ShowSmallestFloating(Stage& stage, const char* panel)
    {
        ShowStart(stage);
        stage.ShowPanel(panel);

        const std::string host = Undock(stage, panel);
        ImGui::SetWindowPos(host.c_str(), ImVec2(500.0f, 200.0f));
        ImGui::SetWindowSize(host.c_str(), ImVec2(1.0f, 1.0f));
        stage.Run(0.5f);
    }

    // The Scene's tab dragged out of the dock, with the pointer on its close button
    static void ShowFloating(Stage& stage)
    {
        ShowStart(stage);

        const std::string host = Undock(stage, "Scene");
        ImGui::SetWindowPos(host.c_str(), ImVec2(330.0f, 150.0f));
        ImGui::SetWindowSize(host.c_str(), ImVec2(820.0f, 520.0f));
        stage.Run(0.3f);
        stage.PointAt({ 1134.0f, 166.0f });
    }

    // With the picture a project has once it was closed
    static void ShowProjects(Stage& stage)
    {
        stage.OpenProject(Sample::Mockup);
        stage.Run(0.3f);
        stage.CloseProject();
        stage.Run(0.3f);
    }

    const std::array kScenarios{
        Scenario{ "overview", kWindow, ShowStart },
        Scenario{ "overview-small", kWindow, [](Stage& stage) { ShowStartResized(stage, { 900, 600 }); } },
        Scenario{ "overview-smaller-than-allowed", kWindow, [](Stage& stage) { ShowStartResized(stage, { 800, 500 }); } },
        Scenario{ "overview-720", kWindow, [](Stage& stage) { ShowStartResized(stage, { 1280, 720 }); } },
        Scenario{ "overview-1080", kWindow, [](Stage& stage) { ShowStartResized(stage, { 1920, 1080 }); } },
        Scenario{ "gallery-tabs", kWindow, [](Stage& stage) { ShowStart(stage); stage.Point(WindowNamed("Game").TabId); } },
        Scenario{ "menu-create", kWindow, ShowCreateMenu },
        Scenario{ "menu-entity", kWindow, ShowEntityMenu },
        Scenario{ "menu-required-component", kWindow, ShowRequiredComponentMenu },
        Scenario{ "menu-view", kWindow, ShowViewMenu },
        Scenario{ "gizmos-collider", kWindow, [](Stage& stage) { ShowShapeTool(stage, "Bunny"); } },
        Scenario{ "gizmos-trigger", kWindow, [](Stage& stage) { ShowShapeTool(stage, "Trigger"); } },
        Scenario{ "gizmos-spot", kWindow, [](Stage& stage) { ShowShapeTool(stage, "Blue Spot"); } },
        Scenario{ "gizmos-point", kWindow, [](Stage& stage) { ShowShapeTool(stage, "Orange Point"); } },
        Scenario{ "gizmos-sun", kWindow, [](Stage& stage) { ShowNear(stage, "Sun", "Sun"); } },
        Scenario{ "gizmos-camera", kWindow, [](Stage& stage) { ShowNear(stage, "Camera", "Camera"); } },
        Scenario{ "gizmos-menu", kWindow, ShowGizmoMenu },
        Scenario{ "gizmos-all", kWindow, ShowAllGizmos },
        Scenario{ "hierarchy", kWindow, ShowHierarchy },
        Scenario{ "hierarchy-search", kWindow, ShowSearchedHierarchy },
        Scenario{ "hierarchy-slim", kWindow, ShowSlimHierarchy },
        Scenario{ "hierarchy-rename", kWindow, ShowRename },
        Scenario{ "hierarchy-drop-between", kWindow, [](Stage& stage) { ShowDrop(stage, "Camera", "Bunny", ImVec2(0.0f, -10.0f)); } },
        Scenario{ "hierarchy-drop-into", kWindow, [](Stage& stage) { ShowDrop(stage, "Camera", "Lights", ImVec2(0.0f, 0.0f)); } },
        Scenario{ "hierarchy-drop-end", kWindow, [](Stage& stage) { ShowDrop(stage, "Trigger", "Blue Spot", ImVec2(20.0f, 10.0f)); } },
        Scenario{ "gallery-text", kWindow, ShowTextGallery },
        Scenario{ "gallery-rows", kWindow, ShowRowGallery },
        Scenario{ "gallery-controls", kWindow, [](Stage& stage) { ShowControlGallery(stage, "Button"); } },
        Scenario{ "gallery-controls-field", kWindow, [](Stage& stage) { ShowControlGallery(stage, "##Name"); } },
        Scenario{ "gallery-controls-check", kWindow, [](Stage& stage) { ShowControlGallery(stage, "Use Gravity"); } },
        Scenario{ "gallery-list", kWindow, ShowListGallery },
        Scenario{ "gallery-list-edit", { 370, 330 }, [](Stage& stage) { stage.ShowGallery(gallery::DrawLists); } },
        Scenario{ "gallery-list-edit-narrow", { 270, 330 }, [](Stage& stage) { stage.ShowGallery(gallery::DrawLists); } },
        Scenario{ "gallery-list-edit-drag", { 370, 330 }, ShowDraggedEntry },
        Scenario{ "gallery-fields", kProjectManager, ShowFieldGallery },
        Scenario{ "gallery-fields-typed", kProjectManager, ShowTypedField },
        Scenario{ "gallery-fields-dragged", kProjectManager, ShowDraggedField },
        Scenario{ "gallery-fields-slider", kProjectManager, ShowDraggedSlider },
        Scenario{ "gallery-fields-narrow", glm::uvec2(300, 620), ShowFieldGallery },
        Scenario{ "recent-projects", kProjectManager, [](Stage& stage) { stage.ShowProjectManager({ Sample::Models }); } },
        Scenario{ "inspector-bunny-270", kWindow, [](Stage& stage) { ShowSizedInspector(stage, 270.0f, "Bunny"); } },
        Scenario{ "inspector-numbers-300", kWindow, [](Stage& stage) { ShowSizedInspector(stage, 300.0f, "Spawn Point"); } },
        Scenario{ "inspector-numbers-370", kWindow, [](Stage& stage) { ShowSizedInspector(stage, 370.0f, "Spawn Point"); } },
        Scenario{ "inspector-numbers-250", kWindow, [](Stage& stage) { ShowSizedInspector(stage, 250.0f, "Spawn Point"); } },
        Scenario{ "inspector-slim", kWindow, ShowSlimInspector },
        Scenario{ "inspector-light", kWindow, [](Stage& stage) { ShowEntity(stage, "Lamp"); } },
        Scenario{ "inspector-narrow", kWindow, ShowNarrowInspector },
        Scenario{ "inspector-list", kWindow, [](Stage& stage) { ShowSizedInspector(stage, 370.0f, "House"); } },
        Scenario{ "inspector-list-narrow", kWindow, [](Stage& stage) { ShowSizedInspector(stage, 270.0f, "House"); } },
        Scenario{ "inspector-missing-reference", kWindow, [](Stage& stage) { ShowEntity(stage, "Missing Mesh"); } },
        Scenario{ "inspector-empty-reference", kWindow, [](Stage& stage) { ShowEntity(stage, "Empty Renderer"); } },
        Scenario{ "inspector-material", kWindow, [](Stage& stage) { ShowMaterial(stage, Sample::Models, "materials/brick.mat"); } },
        Scenario{ "inspector-sub-assets", kWindow, [](Stage& stage) { stage.OpenProject(Sample::Models); stage.SelectAsset("meshes/house.glb"); } },
        Scenario{ "inspector-part", kWindow, [](Stage& stage) { stage.OpenProject(Sample::Models); stage.SelectAsset("meshes/house.glb#Roof"); } },
        Scenario{ "assets-unfolded", kWindow, [](Stage& stage) { stage.OpenProject(Sample::Models); stage.ShowAsset("meshes/house.glb#Walls"); } },
        Scenario{ "assets-selected", kWindow, [](Stage& stage) { ShowAssetParts(stage, "props/house.glb", { 440.0f, 61.0f }); } },
        Scenario{ "assets-part-selected", kWindow, [](Stage& stage) { ShowAssetParts(stage, "props/house.glb#Roof", { 595.0f, 61.0f }); } },
        Scenario{ "assets-large-tiles", kWindow, ShowLargeTiles },
        Scenario{ "assets-smallest-window", kWindow, [](Stage& stage) { ShowStartResized(stage, { 900, 600 }); } },
        Scenario{ "console", kWindow, ShowConsole, {}, "shaders/water.hlsl" },
        Scenario{ "console-narrow", { 900, 600 }, ShowConsole, {}, "shaders/water.hlsl" },
        Scenario{ "game-stats", kWindow, ShowGameStats },
        Scenario{ "game-no-camera", kWindow, ShowGameWithoutCamera },
        Scenario{ "game-stats-more", kWindow, [](Stage& stage) { ShowMoreStats(stage, kWindow); } },
        Scenario{ "game-stats-short", kWindow, [](Stage& stage) { ShowMoreStats(stage, { 900, 600 }); } },
        Scenario{ "game-input", kWindow, [](Stage& stage) { ShowGameInput(stage, kWindow); } },
        Scenario{ "game-input-narrow", kWindow, [](Stage& stage) { ShowGameInput(stage, { 900, 600 }); } },
        Scenario{ "numbers-small", kWindow, ShowSmallNumbers },
        Scenario{ "numbers-long-250", kWindow, [](Stage& stage) { ShowLongNumbers(stage, 250.0f); } },
        Scenario{ "numbers-long-hover", kWindow, [](Stage& stage) { ShowLongNumbers(stage, 250.0f); stage.PointAt({ 1420.0f, 191.0f }); } },
        Scenario{ "numbers-long-370", kWindow, [](Stage& stage) { ShowLongNumbers(stage, 370.0f); } },
        Scenario{ "numbers-long-600", kWindow, [](Stage& stage) { ShowLongNumbers(stage, 600.0f); } },
        Scenario{ "ui-scale-150", kWindow, [](Stage& stage) { ShowScale(stage, 150); } },
        Scenario{ "preferences-tools", kWindow, [](Stage& stage) { ShowPreferences(stage, "External Tools"); } },
        Scenario{ "preferences-smallest", kWindow, [](Stage& stage) { ShowSmallest(stage, "Preferences", "General"); } },
        Scenario{ "preferences-tools-smallest", kWindow, [](Stage& stage) { ShowSmallest(stage, "Preferences", "External Tools"); } },
        Scenario{ "project-settings-game-smallest", kWindow, [](Stage& stage) { ShowSmallest(stage, "Project Settings", "Game"); } },
        Scenario{ "project-settings-input-smallest", kWindow, [](Stage& stage) { ShowSmallest(stage, "Project Settings", "Input"); } },
        Scenario{ "project-settings-input-open-smallest", kWindow, ShowSmallestAction },
        Scenario{ "project-settings-physics-smallest", kWindow, [](Stage& stage) { ShowSmallest(stage, "Project Settings", "Physics"); } },
        Scenario{ "floating-scene-smallest", kWindow, [](Stage& stage) { ShowSmallestFloating(stage, "Scene"); } },
        Scenario{ "floating-game-smallest", kWindow, [](Stage& stage) { ShowSmallestFloating(stage, "Game"); } },
        Scenario{ "floating-inspector-smallest", kWindow, [](Stage& stage) { ShowSmallestFloating(stage, "Inspector"); } },
        Scenario{ "floating-console-smallest", kWindow, [](Stage& stage) { ShowSmallestFloating(stage, "Console"); } },
        Scenario{ "floating-assets-smallest", kWindow, [](Stage& stage) { ShowSmallestFloating(stage, "Assets"); } },
        Scenario{ "docking-right", kWindow, [](Stage& stage) { ShowDocking(stage, "Console", "Scene", { 50.0f, 0.0f }); } },
        Scenario{ "docking-center", kWindow, [](Stage& stage) { ShowDocking(stage, "Console", "Scene", { 0.0f, 0.0f }); } },
        Scenario{ "docking-away", kWindow, [](Stage& stage) { ShowDocking(stage, "Console", "Scene", { 200.0f, 80.0f }); } },
        Scenario{ "notifications", kWindow, ShowNotifications, {}, "shaders/water.hlsl" },
        Scenario{ "shadow-map", kWindow, [](Stage& stage) { ShowPanel(stage, "Shadow Map"); } },
        Scenario{ "scene-settings", kWindow, [](Stage& stage) { ShowPanel(stage, "Scene Settings"); } },
        Scenario{ "preferences", kWindow, [](Stage& stage) { ShowStart(stage); stage.ShowPanel("Preferences"); } },
        Scenario{ "project-settings-game", kWindow, [](Stage& stage) { ShowSettings(stage, "Game"); } },
        Scenario{ "project-settings-input", kWindow, [](Stage& stage) { ShowSettings(stage, "Input"); } },
        Scenario{ "project-settings-physics", kWindow, [](Stage& stage) { ShowSettings(stage, "Physics"); } },
        Scenario{ "project-settings-input-open", kWindow, ShowUnfoldedAction },
        Scenario{ "project-settings-input-listening", kWindow, ShowListening },
        Scenario{ "project-settings-input-key-hovered", kWindow, ShowPointedKey },
        Scenario{ "project-settings-input-closed-key-hovered", kWindow, [](Stage& stage) { ShowSettings(stage, "Input"); stage.PointAt({ 767.0f, 235.0f }); } },
        Scenario{ "project-settings-input-open-key-held", kWindow, ShowHeldKey },
        Scenario{ "numbers-equal-270", kWindow, [](Stage& stage) { ShowEqualNumbers(stage, 270.0f); } },
        Scenario{ "numbers-equal-300", kWindow, [](Stage& stage) { ShowEqualNumbers(stage, 300.0f); } },
        Scenario{ "numbers-equal-370", kWindow, [](Stage& stage) { ShowEqualNumbers(stage, 370.0f); } },
        Scenario{ "project-settings-collisions", kWindow, ShowCollisions },
        Scenario{ "dialog-unsaved", kWindow, ShowUnsavedDialog },
        Scenario{ "dialog-delete", kWindow, ShowDeleteDialog },
        Scenario{ "dialog-new-project", kProjectManager, ShowNewProjectDialog },
        Scenario{ "dialog-rename-problem", kWindow, ShowNameProblem },
        Scenario{ "inspector-texture", kWindow, [](Stage& stage) { ShowStart(stage); stage.SelectAsset("props/textures/bricks.bmp"); } },
        Scenario{ "assets-names", kWindow, [](Stage& stage) { ShowStart(stage); stage.ShowAsset("materials/S_DebugNormals.mat"); } },
        Scenario{ "picker", kWindow, ShowMeshPicker },
        Scenario{ "picker-pictures", kWindow, ShowMaterialPicker },
        Scenario{ "add-component", kWindow, ShowAddComponent },
        Scenario{ "add-component-search", kWindow, ShowAddComponentSearch },
        Scenario{ "floating-panel", kWindow, ShowFloating },
        Scenario{ "filled-panel", kWindow, [](Stage& stage) { ShowFilled(stage, "Inspector", { 1568.0f, 56.0f }); } },
        Scenario{ "tab-menu", kWindow, ShowTabMenu },
        Scenario{ "input-motion", kWindow, [](Stage& stage) { UnfoldAction(stage, 1); } },
        Scenario{ "input-add-action", kWindow, ShowAddAction },
        Scenario{ "project-manager-preview", kProjectManager, ShowProjects }
    };

    const std::array kDocsScenarios{
        Scenario{ "editor-overview", kWindow, ShowDocsOverview },
        Scenario{ "editor-material", kWindow, ShowDocsMaterial },
        Scenario{ "editor-play", kWindow, ShowDocsPlaying },
        Scenario{ "editor-assets", kWindow, ShowDocsModel },
        Scenario{ "project-manager", kProjectManager, ShowDocsProjects }
    };

    std::span<const Scenario> Scenarios() { return kScenarios; }
    std::span<const Scenario> DocsScenarios() { return kDocsScenarios; }
}
