#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

#include <crimson/assets/asset_builder.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/shader.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/scene/project/project.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/reflection/type_builder.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/physics/physics_components.hpp>

#include "crimson/editor/component_edits.hpp"
#include "crimson/editor/inspector/inspector_view.hpp"
#include "crimson/editor/inspector/type_plugin.hpp"
#include "crimson/editor/panels/asset_drag.hpp"
#include "crimson/editor/panels/asset_drop.hpp"
#include "crimson/editor/panels/hierarchy_panel.hpp"
#include "crimson/editor/panels/inspector_panel.hpp"
#include "crimson/editor/project_session.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/recent_projects.hpp"
#include "crimson/editor/rotation_angles.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"

#include "drawn_rows.hpp"
#include "theme_style.hpp"

#include "support/fake_gpu.hpp"
#include "support/fake_window.hpp"
#include "support/gltf_files.hpp"
#include "support/health_components.hpp"
#include "support/imgui_context.hpp"
#include "support/imgui_items.hpp"
#include "support/scene_files.hpp"
#include "support/script_types.hpp"
#include "support/temp_folder.hpp"
#include "support/under_root.hpp"

using namespace crimson;
using namespace crimson::editor;
using crimson::tests::TempFolder;
using crimson::tests::UnderRoot;

namespace
{
    // A kind of asset with no editor code of its own
    struct Note
    {
        std::string Text;

        bool operator==(const Note&) const = default;
    };

    void Describe(AssetBuilder<Note>& note) { note.Named("test.note", "Note").File(".note").Export("text", &Note::Text); }

    // A struct that is only a field, which needs no name
    struct WeaponStats
    {
        TextureID Icon;
        float Damage = 1.0f;
    };

    void Describe(TypeBuilder<WeaponStats>& stats) { stats.Export("icon", &WeaponStats::Icon).Export("damage", &WeaponStats::Damage).Range(0.0f, 100.0f); }

    struct Armory
    {
        std::vector<WeaponStats> Spares;
        WeaponStats Main;
    };

    void Describe(ComponentBuilder<Armory>& armory) { armory.Named("armory", "Armory").Export("spares", &Armory::Spares).Export("main", &Armory::Main); }

    // A component that names an entity
    struct Follow
    {
        EntityID Target;
    };

    void Describe(ComponentBuilder<Follow>& follow) { follow.Named("follow", "Follow").Export("target", &Follow::Target); }

    // Components for the slots of the header
    struct Caption
    {
        std::string Text;
    };

    void Describe(ComponentBuilder<Caption>& caption)
    {
        caption.Named("caption", "Caption").InHeader(HeaderSlot::Title).Export("text", &Caption::Text);
    }

    struct Dimmed
    {
        bool operator==(const Dimmed&) const = default;
    };

    void Describe(ComponentBuilder<Dimmed>& dimmed)
    {
        dimmed.Named("dimmed", "Dimmed").InlineFlag("dimmed", true).InHeader(HeaderSlot::Toggle);
    }

}

namespace
{
    // One pixel
    constexpr std::string_view kPicture(
        "BM\x3A\0\0\0\0\0\0\0\x36\0\0\0\x28\0\0\0\1\0\0\0\1\0\0\0\1\0\x18\0\0\0\0\0\4\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\xFF\0\0\0", 58);

    // What a plugin that adds a section of its own to the Notes does
    class ExtraPlugin final : public TypePlugin
    {
    public:
        bool Handles(const TypeInfo& type) const override { return &type == &TypeOf<Note>(); }

        std::unique_ptr<InspectorAddon> MakeAddon() const override
        {
            class Addon final : public InspectorAddon
            {
            public:
                void Sections(SectionList& sections, InspectorDraw&) override { sections.Add("Extra", false, [] {}); }
            };

            return std::make_unique<Addon>();
        }
    };

    struct ProjectFiles
    {
        crimson::tests::ImGuiContextGuard Imgui;
        TempFolder Temp;
        Project Created = *Project::Create(Temp.Path(), "Game");

        ProjectFiles()
        {
            Temp.Write("Game/assets/picture.bmp", kPicture);
            Temp.Write("Game/assets/mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "floats": { "Glow": 1.0 } })");
            Temp.Write("Game/assets/model/model.obj", "mtllib model.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl stone\nf 1 2 3\n");
            Temp.Write("Game/assets/model/model.mtl", "newmtl stone\nKd 1 0 0\n");
            Temp.Write("Game/assets/thing.note", R"({ "text": "hello" })");
            Temp.Write("Game/assets/models/a.glb", crimson::tests::gltf::Glb(crimson::tests::gltf::Triangle()));
        }
    };

    struct Rig : ProjectFiles
    {
        RecentProjects Recents{ Temp.Path() / "recent.json" };
        crimson::tests::FakeWindow Screen;
        ProjectSession Session{ Created, GetEngineResources(), Recents, Screen, [] { return false; } };
        crimson::tests::FakeGpuResourceManager Gpu;
        AssetThumbnails Thumbnails{ Session.GetAssets(), Gpu };
        TypePlugins Plugins = MakeTypePlugins();
        EditorContext Context{ .Session = Session, .Thumbnails = Thumbnails, .Plugins = Plugins };

        Rig()
        {
            ImGui::GetIO().DisplaySize = ImVec2(400.0f, 720.0f);
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
            ui::theme::Apply();

            Session.GetTypes().Register<Note>();
            Session.GetAssetEditor().Refresh();
        }

        // Ends the step, as the editor does on the update after something was done. Returns whether anything was.
        bool Step()
        {
            const uint64_t before = Position();
            Session.Update(0.0f);
            return Position() != before;
        }

        [[nodiscard]] uint64_t Position() const { return Session.GetHistory().Position(); }

        // An entity to be looked at, with the component if there is one, which is a step of its own
        ConstEntity Make(const char* name, AnyValue component = {})
        {
            const ConstEntity entity = Session.GetSceneEditor().Create(name, Session.GetScene().GetRoot());
            Session.GetSceneEditor().Put(entity, std::move(component));
            Step();
            return entity;
        }

        AssetID Id(std::string_view path) { return Session.GetAssets().Database().FindId(path); }

        void Frame(InspectorView& view)
        {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(380.0f, 580.0f));
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
            view.Draw();
            ImGui::End();
            ImGui::EndFrame();
        }

        std::vector<std::string> Titles(AssetID asset)
        {
            Session.GetAssetEditor().Load(asset);

            InspectorView view(Context, asset);
            Frame(view);
            return view.SectionTitles();
        }
    };
}

TEST_CASE_METHOD(Rig, "A material's view is drawn on its own, with its fields and what its shader has", "[inspector view]")
{
    CHECK(Titles(Id("mine.mat")) == std::vector<std::string>{ "Material", "Properties", "Textures" });
}

TEST_CASE_METHOD(Rig, "A texture's view has its preview, its details and its import settings", "[inspector view]")
{
    const AssetID picture = Id("picture.bmp");
    CHECK(Titles(picture) == std::vector<std::string>{ "Details", "Import Settings" });

    // Drawing is looking, and applying settings writes them to the meta, so nothing is ever unsaved
    CHECK_FALSE(Session.IsUnsaved(picture));

    const TextureImporter changed{ .FlipY = true };
    Session.GetAssetEditor().EditSettings(picture, [&](MutAnyPtr settings) { settings.As<TextureImporter>() = changed; });
    CHECK(Session.GetAssets().FindSettings<TextureImporter>(picture)->FlipY);
    CHECK_FALSE(Session.IsUnsaved(picture));
}

TEST_CASE_METHOD(Rig, "A mesh's materials are only in its import settings", "[inspector view]")
{
    const AssetID mesh = Id("model/model.obj");
    CHECK(Titles(mesh) == std::vector<std::string>{ "Details", "Import Settings" });
    CHECK_FALSE(Session.IsUnsaved(mesh));
}

TEST_CASE_METHOD(Rig, "A scene's view has only its hint", "[inspector view]")
{
    CHECK(Titles(Id("scenes/main.scene")) == std::vector<std::string>{ "Scene" });
}

TEST_CASE_METHOD(Rig, "A type with no plugin is drawn from its fields", "[inspector view]")
{
    REQUIRE(Plugins.For(TypeOf<Note>()) == nullptr);
    CHECK(Titles(Id("thing.note")) == std::vector<std::string>{ "Note" });
}

TEST_CASE_METHOD(Rig, "What can't be changed is drawn without changing anything", "[inspector view]")
{
    const AssetID engine = Id("engine/materials/M_Default.mat");
    const MeshID mesh = Session.GetAssets().Database().Find<Mesh>("model/model.obj");
    const AssetID subAsset = Session.GetAssets().Database().Output(mesh, "stone");
    REQUIRE(engine);
    REQUIRE(subAsset);

    CHECK(Titles(engine).front() == "Material");
    CHECK(Titles(subAsset).front() == "Material");

    CHECK_FALSE(Session.GetHistory().HasUnsaved());
}

TEST_CASE_METHOD(Rig, "A material takes the properties its shader lacks away once the picker is closed, and when it is left", "[inspector view]")
{
    const TypeInfo& type = TypeOf<Material>();
    const AssetInfo& info = *Session.GetAssets().Database().GetInfo(Id("mine.mat"));
    Session.GetAssetEditor().Load(info.Id);

    const auto make = [&]
    {
        std::vector<std::unique_ptr<InspectorAddon>> addons = Plugins.MakeAddons(type);
        REQUIRE(addons.size() == 1);
        return std::move(addons.front());
    };

    Material material = Session.GetAssets().Get(Session.GetAssets().Database().As<Material>(info.Id));
    REQUIRE(material.Floats.contains("Glow"));

    InspectorDraw draw{ .Editor = Context, .Type = type, .Asset = &info, .Target = MutAnyPtr(&material) };
    const FieldInfo& shaderField = *type.FindField("shader");

    SECTION("When the picker is closed")
    {
        const auto addon = make();
        addon->FieldChanged(draw, shaderField);

        SectionList sections;
        addon->Sections(sections, draw);

        CHECK(draw.Changed);
        CHECK_FALSE(material.Floats.contains("Glow"));
    }

    SECTION("Not while it is open")
    {
        const auto addon = make();
        addon->FieldChanged(draw, shaderField);
        Context.Picker.Open(1, {}, AssetID{}, {});

        SectionList sections;
        addon->Sections(sections, draw);

        CHECK_FALSE(draw.Changed);
        CHECK(material.Floats.contains("Glow"));
    }

    SECTION("When the view is left with it pending")
    {
        const auto addon = make();
        addon->FieldChanged(draw, shaderField);
        addon->Leave(draw);

        CHECK(draw.Changed);
        CHECK_FALSE(material.Floats.contains("Glow"));
    }
}

TEST_CASE_METHOD(Rig, "What the plugins say about an asset goes by its type and where it is", "[inspector view]")
{
    const AssetManager& assets = Session.GetAssets();

    // An engine scene can only be used
    CHECK_FALSE(Plugins.CanOpen(*assets.Database().GetInfo(Id("engine/scenes/internal/SC_NewScene.scene")), Context));
    CHECK(Plugins.CanOpen(*assets.Database().GetInfo(Id("scenes/main.scene")), Context));

    // The scene of a model is made again from its file, so there is nothing to open and save
    CHECK_FALSE(Plugins.CanOpen(*assets.Database().GetInfo(Id("models/a.glb")), Context));

    // A texture is shown as itself, with the GPU it has, from the Sync after it was asked for
    const AssetInfo& picture = *assets.Database().GetInfo(Id("picture.bmp"));
    CHECK_FALSE(Plugins.Thumbnail(picture, Context));
    Thumbnails.Sync();
    CHECK(Plugins.Thumbnail(picture, Context));
    CHECK_FALSE(Plugins.Thumbnail(*assets.Database().GetInfo(Id("mine.mat")), Context));
}

TEST_CASE_METHOD(Rig, "A plugin's section comes after the fields of the type it handles", "[inspector view]")
{
    std::vector<std::unique_ptr<TypePlugin>> list;
    list.push_back(std::make_unique<ExtraPlugin>());
    const TypePlugins extra(std::move(list));

    EditorContext context{ .Session = Session, .Thumbnails = Thumbnails, .Plugins = extra };

    const AssetID note = Id("thing.note");
    Session.GetAssetEditor().Load(note);

    InspectorView view(context, note);
    Frame(view);

    CHECK(view.SectionTitles() == std::vector<std::string>{ "Note", "Extra" });
}

TEST_CASE_METHOD(Rig, "Leaving an asset whose type was taken back doesn't need its type", "[inspector view]")
{
    int left = 0;

    // Handles meshes, and counts the times it is told the view is left
    class CountingPlugin final : public TypePlugin
    {
    public:
        explicit CountingPlugin(int& left) : m_left(left) {}

        bool Handles(const TypeInfo& type) const override { return &type == &TypeOf<Mesh>(); }

        std::unique_ptr<InspectorAddon> MakeAddon() const override
        {
            class Addon final : public InspectorAddon
            {
            public:
                explicit Addon(int& left) : m_left(left) {}
                void Leave(InspectorDraw&) override { ++m_left; }
            private:
                int& m_left;
            };

            return std::make_unique<Addon>(m_left);
        }
    private:
        int& m_left;
    };

    std::vector<std::unique_ptr<TypePlugin>> list;
    list.push_back(std::make_unique<CountingPlugin>(left));
    const TypePlugins counting(std::move(list));

    EditorContext context{ .Session = Session, .Thumbnails = Thumbnails, .Plugins = counting };

    const AssetID mesh = Id("model/model.obj");
    Session.GetAssetEditor().Load(mesh);

    InspectorView view(context, mesh);
    Frame(view);

    SECTION("With its type, the plugins are told")
    {
        view.Leave();
        CHECK(left == 1);
    }

    SECTION("Without it, there is nothing to tell them about")
    {
        // The settings it is imported with are still there, and what it is imported as isn't
        REQUIRE(Session.GetTypes().Retire(TypeOf<Mesh>()));
        REQUIRE(Session.GetAssets().FindSettings(mesh));

        view.Leave();
        CHECK(left == 0);
    }
}

TEST_CASE_METHOD(Rig, "A scene dropped in the Scene view becomes an instance where it was dropped", "[inspector view]")
{
    Temp.Write("Game/assets/scenes/prop.scene", R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-0000000000c1", "name": "Lid" } ] })");
    Session.GetAssetEditor().Refresh();

    const AssetInfo& prop = *Session.GetAssets().Database().GetInfo(Id("scenes/prop.scene"));
    REQUIRE(Plugins.MakesFromDrop(*prop.Type, Session.GetTypes()));

    // The mouse is somewhere in the world, whatever the root's transform is
    Session.GetSceneEditor().Edit<TransformComponent>(Session.GetScene().GetRoot(), [](TransformComponent& c) { c.Position.x = 10.0f; });
    Step();

    asset_drop::MakeAt(Context, prop.Id, glm::vec3(1.0f, 2.0f, 3.0f));

    const ConstEntity entity = Session.GetSelected();
    REQUIRE(entity);
    REQUIRE(entity.Has<SceneInstanceComponent>());
    CHECK(AssetID(entity.Get<SceneInstanceComponent>().Scene) == prop.Id);
    CHECK(glm::vec3(entity.Get<WorldTransformComponent>().Matrix[3]) == glm::vec3(1.0f, 2.0f, 3.0f));

    // One step, which takes it away again
    const EntityID id = entity.Get<IdComponent>().Id;
    REQUIRE(Step());

    Session.Undo();
    CHECK_FALSE(Session.GetScene().FindEntity(id));
}

TEST_CASE("Each slot of the header has its own type, whatever order the types were registered in", "[inspector view]")
{
    TypeRegistry types;

    // The title first, though its slot is after the toggle's
    REQUIRE(types.Register<Caption>());
    CHECK(HeaderType(types, HeaderSlot::Title));
    CHECK_FALSE(HeaderType(types, HeaderSlot::Toggle));

    REQUIRE(types.Register<Dimmed>());
    CHECK(HeaderType(types, HeaderSlot::Title) == types.Find("caption"));
    CHECK(HeaderType(types, HeaderSlot::Toggle) == types.Find("dimmed"));
}

TEST_CASE_METHOD(Rig, "The name is drawn in the header with no section, and nothing changes until it is edited", "[inspector view]")
{
    const ConstEntity entity = Make("Guard");
    REQUIRE(HeaderType(Session.GetTypes(), HeaderSlot::Title) == &TypeOf<NameComponent>());

    InspectorView view(Context, TypeOf<NameComponent>(), entity);

    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(380.0f, 580.0f));
    ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    view.DrawInHeader(AnyValue::Of(NameComponent{ "Shown" }));
    ImGui::End();
    ImGui::EndFrame();

    CHECK(view.SectionTitles().empty());
    CHECK(entity.Get<NameComponent>().Name == "Guard");
    CHECK_FALSE(entity.Has<InactiveComponent>());
}

namespace
{
    // The workspace is what draws a panel in the editor, so these let a test draw one in the rig's window
    class DrawnInspector final : public InspectorPanel
    {
    public:
        using InspectorPanel::InspectorPanel;
        using InspectorPanel::Draw;
    };

    class DrawnHierarchy final : public HierarchyPanel
    {
    public:
        using HierarchyPanel::HierarchyPanel;
        using HierarchyPanel::Draw;

        // Runs what the Edit menu and the key for it do
        void Rename()
        {
            std::vector<ui::Command> commands = EntityCommands();
            const auto rename = std::ranges::find(commands, "Edit/Rename", &ui::Command::MenuPath);
            REQUIRE(rename != commands.end());
            rename->Run();
        }
    };

    struct PanelRig : Rig
    {
        DrawnInspector Inspector{ Context };

        // Where the first item of the window is, which is the header's toggle
        ImVec2 First;

        // Of the window, which a view with a preview needs taller to have room for what is under it
        ImVec2 Size{ 380.0f, 700.0f };

        // Draws in the rig's window and then runs what was deferred, as the editor does after each frame. Gives the text
        // that was drawn, a line for each row.
        std::string Frame(const std::function<void()>& draw)
        {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(Size);
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

            First = ImGui::GetCursorScreenPos();

            ImGui::LogToBuffer();
            draw();
            std::string text = ImGui::GetCurrentContext()->LogBuffer.c_str();
            ImGui::LogFinish();

            ImGui::End();
            ImGui::EndFrame();

            for (const std::function<void()>& action : std::exchange(Context.Deferred, {}))
                action();

            return text;
        }

        std::string DrawInspector() { return Frame([this] { Inspector.Draw(); }); }

        void Click(const ImVec2& at, const std::function<void()>& draw)
        {
            ImGui::GetIO().AddMousePosEvent(at.x, at.y);
            Frame(draw);
            ImGui::GetIO().AddMouseButtonEvent(0, true);
            Frame(draw);
            ImGui::GetIO().AddMouseButtonEvent(0, false);
            Frame(draw);
        }

        void Key(ImGuiKey key, const std::function<void()>& draw)
        {
            ImGui::GetIO().AddKeyEvent(key, true);
            Frame(draw);
            ImGui::GetIO().AddKeyEvent(key, false);
            Frame(draw);
        }

        // Replaces what the focused field holds with the text, and presses Enter
        void Type(const char* text, const std::function<void()>& draw)
        {
            ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
            Key(ImGuiKey_A, draw);
            ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);

            ImGui::GetIO().AddInputCharactersUTF8(text);
            Frame(draw);
            Key(ImGuiKey_Enter, draw);
        }

        // The middle of the header's toggle, once the panel was drawn
        [[nodiscard]] ImVec2 ToggleCentre() const
        {
            const float half = ImGui::GetFrameHeight() * 0.5f;
            return ImVec2(First.x + half, First.y + half);
        }
    };

    size_t Count(std::string_view text, std::string_view part)
    {
        size_t count = 0;
        for (size_t at = text.find(part); at != std::string_view::npos; at = text.find(part, at + part.size()))
            ++count;

        return count;
    }

    // The entries of the Add Component list, which the panel draws after its button
    std::vector<std::string> AddComponentEntries(const std::string& text)
    {
        constexpr std::string_view kButton = "Add Component";
        const size_t button = text.find(kButton);
        if (button == std::string::npos)
            return {};

        std::vector<std::string> entries;
        std::istringstream stream(text.substr(button + kButton.size()));

        for (std::string line; std::getline(stream, line);)
        {
            line.erase(0, line.find_first_not_of(" \t"));
            line.erase(line.find_last_not_of(" \t\r") + 1);

            if (!line.empty())
                entries.push_back(line);
        }

        return entries;
    }
}

TEST_CASE_METHOD(PanelRig, "Drawing an entity's components for many frames writes nothing to the scene", "[inspector view]")
{
    const ConstEntity entity = Make("Guard", AnyValue::Of(LightComponent{}));
    Session.GetSceneEditor().Put(entity, AnyValue::Of(CameraComponent{}));
    Session.GetSceneEditor().Put(entity, AnyValue::Of(MeshRendererComponent{}));
    Session.SelectEntity(entity);

    // What was made isn't what is drawn
    Step();
    const uint64_t before = Position();

    DrawnHierarchy hierarchy(Context);

    for (int frame = 0; frame < 5; ++frame)
    {
        DrawInspector();
        Frame([&] { hierarchy.Draw(); });
    }

    CHECK_FALSE(Step());
    CHECK(entity.Get<NameComponent>().Name == "Guard");
    CHECK(entity.Get<LightComponent>() == LightComponent{});
    CHECK(entity.Get<CameraComponent>() == CameraComponent{});
}

TEST_CASE_METHOD(PanelRig, "Clean angles show clean after an undo, after saving and opening, and when selected again", "[inspector view]")
{
    const ConstEntity other = Make("Other");

    for (const glm::vec3& degrees : { glm::vec3(0.0f, 0.0f, 90.0f), glm::vec3(30.0f, 90.0f, 0.0f), glm::vec3(-45.0f, 89.9f, 15.0f), glm::vec3(0.0f, 120.0f, 0.0f) })
    {
        // As a field shows it
        const auto shown = [](float value)
        {
            return " " + ui::props::NumberText(value);
        };

        const std::string x = shown(degrees.x);
        const std::string y = shown(degrees.y);
        const std::string z = shown(degrees.z);

        const auto checkShown = [&](const std::string& text)
        {
            INFO(text);
            const size_t row = text.find("Rotation");
            REQUIRE(row != std::string::npos);

            const size_t atX = text.find(x, row);
            REQUIRE(atX != std::string::npos);
            const size_t atY = text.find(y, atX + 1);
            REQUIRE(atY != std::string::npos);
            CHECK(text.find(z, atY + 1) < text.find("Scale", row));
            CHECK_FALSE(text.contains(" -0 "));
        };

        const ConstEntity entity = Make("Turned");
        const EntityID id = entity.Get<IdComponent>().Id;
        const auto turn = [&](const glm::vec3& to)
        {
            Session.GetSceneEditor().Edit<TransformComponent>(entity, [&](TransformComponent& c) { c.Rotation = rotation_angles::FromDegrees(to); });
            REQUIRE(Step());
        };

        turn(degrees);
        Session.SelectEntity(entity);
        checkShown(DrawInspector());

        turn({ 11.0f, 22.0f, 33.0f });
        DrawInspector();
        Session.Undo();
        checkShown(DrawInspector());

        Session.SelectEntity(other);
        DrawInspector();
        Session.SelectEntity(entity);
        checkShown(DrawInspector());

        REQUIRE(Session.SaveAll());
        ProjectSession reopened(Created, GetEngineResources(), Recents, Screen, [] { return false; });
        AssetThumbnails thumbnails(reopened.GetAssets(), Gpu);
        EditorContext context{ .Session = reopened, .Thumbnails = thumbnails, .Plugins = Plugins };
        DrawnInspector inspector(context);

        const ConstEntity loaded = reopened.GetScene().FindEntity(id);
        REQUIRE(loaded);
        CHECK(loaded.Get<TransformComponent>() == entity.Get<TransformComponent>());
        reopened.SelectEntity(loaded);
        checkShown(Frame([&] { inspector.Draw(); }));
    }
}

TEST_CASE_METHOD(PanelRig, "The header's checkbox switches the entity off, and a second click on again", "[inspector view]")
{
    const ConstEntity entity = Make("Guard");
    Session.SelectEntity(entity);
    Step();
    const uint64_t before = Position();

    DrawInspector();
    DrawInspector();

    const auto draw = [this] { Inspector.Draw(); };

    Click(ToggleCentre(), draw);
    CHECK(entity.Has<InactiveComponent>());

    // Each is a step of the tag, and undone as one
    REQUIRE(Step());

    Click(ToggleCentre(), draw);
    CHECK_FALSE(entity.Has<InactiveComponent>());
    REQUIRE(Step());

    Session.Undo();
    CHECK(entity.Has<InactiveComponent>());

    // The toggle is all that was clicked
    CHECK(entity.Get<NameComponent>().Name == "Guard");
}

TEST_CASE_METHOD(PanelRig, "Typing in the header's name field renames the entity", "[inspector view]")
{
    const ConstEntity entity = Make("Guard");
    Session.SelectEntity(entity);
    Step();
    const uint64_t before = Position();

    DrawInspector();
    DrawInspector();

    const auto draw = [this] { Inspector.Draw(); };

    // The field fills the header after the toggle
    Click(ImVec2(First.x + 200.0f, ToggleCentre().y), draw);
    Type("Captain", draw);

    CHECK(entity.Get<NameComponent>().Name == "Captain");
    CHECK_FALSE(entity.Has<InactiveComponent>());

    // Which is one step, that takes the name back
    REQUIRE(Step());
    CHECK(Session.GetHistory().UndoLabel() == "Edit " + TypeOf<NameComponent>().Name);
    Session.Undo();
    CHECK(entity.Get<NameComponent>().Name == "Guard");
    CHECK(Position() == before);
}

TEST_CASE_METHOD(PanelRig, "A number is dragged as one step, Escape during it leaves none, and Tab goes on to the next", "[inspector view]")
{
    const ConstEntity entity = Make("Guard");
    Session.SelectEntity(entity);

    const auto draw = [this] { Inspector.Draw(); };

    // What the editor does with a frame's edits, as each frame ends: they are a step once nothing is being edited
    const auto frame = [&]
    {
        Frame(draw);

        if (!ui::input::IsEditingItem())
            Step();
    };

    frame();
    frame();
    const uint64_t before = Position();

    // Position is the first row, and X its first field
    REQUIRE_FALSE(ui::props::DrawnRows().empty());
    const ImRect row = ui::props::DrawnRows().front().Value;
    const ImVec2 x(row.Min.x + row.GetWidth() / 6.0f, row.GetCenter().y);

    const auto move = [&](float distance)
    {
        ImGui::GetIO().AddMousePosEvent(x.x + distance, x.y + distance * 0.05f);
        frame();
    };

    const auto button = [&](bool down)
    {
        ImGui::GetIO().AddMouseButtonEvent(0, down);
        frame();
    };

    const auto key = [&](ImGuiKey pressed)
    {
        ImGui::GetIO().AddKeyEvent(pressed, true);
        frame();
        ImGui::GetIO().AddKeyEvent(pressed, false);
        frame();
    };

    const auto drag = [&]
    {
        move(0.0f);
        frame();
        button(true);

        for (int step = 1; step <= 10; ++step)
            move(static_cast<float>(step) * 6.0f);
    };

    drag();
    button(false);
    frame();

    const float dragged = entity.Get<TransformComponent>().Position.x;
    REQUIRE(dragged > 0.0f);
    CHECK(Position() != before);

    Session.Undo();
    CHECK(entity.Get<TransformComponent>().Position.x == 0.0f);
    CHECK(Position() == before);

    drag();
    key(ImGuiKey_Escape);
    button(false);
    frame();

    CHECK(entity.Get<TransformComponent>().Position.x == 0.0f);
    CHECK(Position() == before);
    CHECK(Session.GetSelected() == entity);

    // A click types, and Tab moves to Y
    move(0.0f);
    button(true);
    button(false);
    frame();
    ImGui::GetIO().AddInputCharactersUTF8("2");
    frame();
    key(ImGuiKey_Tab);
    frame();
    ImGui::GetIO().AddInputCharactersUTF8("3");
    frame();
    key(ImGuiKey_Enter);

    CHECK(entity.Get<TransformComponent>().Position == glm::vec3(2.0f, 3.0f, 0.0f));
}

TEST_CASE_METHOD(PanelRig, "The Inspector has no section for the name or the off switch, and Add Component doesn't offer them", "[inspector view]")
{
    const ConstEntity entity = Make("Guard", AnyValue::Of(InactiveComponent{}));
    Session.SelectEntity(entity);

    const std::string panel = DrawInspector();

    // A section is a framed node, which logs as a pair of ###, so the Transform's is the only one
    CHECK(Count(panel, "###") == 2);
    CHECK(Count(panel, "Position") == 1);

    // The name is only in the header, with no field of a section of its own
    CHECK(Count(panel, "Guard") == 1);
    CHECK(Count(panel, "Name") == 0);
    CHECK(AddComponentEntries(panel).empty());

    // The popup's id is in the entity's scope, where the panel opens it
    const std::string scope = entity.Get<IdComponent>().Id.ToString();

    Frame([&]
    {
        {
            const ui::IdScope id(scope);
            ImGui::OpenPopup("AddComponent");
        }

        Inspector.Draw();
    });

    const std::vector<std::string> entries = AddComponentEntries(DrawInspector());

    CHECK(std::ranges::find(entries, "Camera") != entries.end());
    CHECK(std::ranges::find(entries, "Name") == entries.end());
    CHECK(std::ranges::find(entries, "Inactive") == entries.end());
}

TEST_CASE_METHOD(PanelRig, "Add Component adds by keyboard what the arrows or the search light, as one step, and Escape adds nothing", "[inspector view]")
{
    const ConstEntity entity = Make("Guard");
    Session.SelectEntity(entity);
    Step();

    ImGui::GetIO().DisplaySize = ImVec2(400.0f, 900.0f);
    const std::string scope = entity.Get<IdComponent>().Id.ToString();
    const auto draw = [this] { Inspector.Draw(); };

    // What the editor does between frames
    const auto frame = [&]
    {
        Frame(draw);

        for (const std::function<void()>& deferred : std::exchange(Context.Deferred, {}))
            deferred();
    };

    const auto open = [&]
    {
        Frame([&]
        {
            {
                const ui::IdScope id(scope);
                ImGui::OpenPopup("AddComponent");
            }

            Inspector.Draw();
        });

        frame();
    };

    const auto key = [&](ImGuiKey pressed)
    {
        ImGui::GetIO().AddKeyEvent(pressed, true);
        frame();
        ImGui::GetIO().AddKeyEvent(pressed, false);
        frame();
    };

    open();
    key(ImGuiKey_DownArrow);
    key(ImGuiKey_Enter);
    CHECK(entity.Has<CameraComponent>());
    REQUIRE(Step());
    CHECK_FALSE(Step());

    // The camera is there now, so the arrows start at the one after it
    open();
    key(ImGuiKey_DownArrow);
    key(ImGuiKey_Enter);
    CHECK(entity.Has<ColliderComponent>());
    REQUIRE(Step());

    open();
    key(ImGuiKey_DownArrow);
    key(ImGuiKey_Escape);
    key(ImGuiKey_Enter);
    CHECK_FALSE(entity.Has<LightComponent>());
    CHECK_FALSE(Step());

    open();
    ImGui::GetIO().AddInputCharactersUTF8("ligh");
    frame();
    key(ImGuiKey_Enter);
    CHECK(entity.Has<LightComponent>());
    REQUIRE(Step());
    Session.Undo();
    CHECK_FALSE(entity.Has<LightComponent>());
    CHECK(entity.Has<ColliderComponent>());
}

namespace
{
    class Winch : public CodeComponent
    {
    public:
        ComponentID<LightComponent> Lamp;
        ComponentID<CameraComponent> Eye;
    };

    void Describe(BehaviourBuilder<Winch>& winch) { winch.Named("winch", "Winch").Require(&Winch::Lamp).Require(&Winch::Eye); }
}

TEST_CASE_METHOD(PanelRig, "Add Component adds what is required with it, which one undo takes back", "[inspector view]")
{
    REQUIRE(Session.GetTypes().Register<Winch>());

    const ConstEntity entity = Make("Guard");
    Session.SelectEntity(entity);
    Step();

    ImGui::GetIO().DisplaySize = ImVec2(400.0f, 900.0f);
    const std::string scope = entity.Get<IdComponent>().Id.ToString();

    Frame([&]
    {
        {
            const ui::IdScope id(scope);
            ImGui::OpenPopup("AddComponent");
        }

        Inspector.Draw();
    });
    DrawInspector();

    ImGui::GetIO().AddInputCharactersUTF8("winch");
    DrawInspector();
    Key(ImGuiKey_Enter, [this] { Inspector.Draw(); });

    REQUIRE(entity.Has<Winch>());
    CHECK(entity.Has<LightComponent>());
    CHECK(entity.Has<CameraComponent>());
    REQUIRE(Step());

    Session.Undo();
    CHECK_FALSE(entity.Has<Winch>());
    CHECK_FALSE(entity.Has<LightComponent>());
    CHECK_FALSE(entity.Has<CameraComponent>());
}

TEST_CASE_METHOD(PanelRig, "Renaming an entity without a name in the Hierarchy gives it one", "[inspector view]")
{
    const ConstEntity entity = Make("Guard");
    Session.GetSceneEditor().Remove(entity, TypeOf<NameComponent>());
    Step();
    Session.SelectEntity(entity);

    DrawnHierarchy hierarchy(Context);
    const auto draw = [&] { hierarchy.Draw(); };

    Frame(draw);

    hierarchy.Rename();

    Frame(draw);
    Type("Scout", draw);

    REQUIRE(entity.Has<NameComponent>());
    CHECK(entity.Get<NameComponent>().Name == "Scout");

    REQUIRE(Step());
    CHECK(Session.GetHistory().UndoLabel() == "Rename");
}

TEST_CASE_METHOD(PanelRig, "Confirming the rename of an entity without a name as it was shown gives it no name", "[inspector view]")
{
    const ConstEntity entity = Make("Guard");
    Session.GetSceneEditor().Remove(entity, TypeOf<NameComponent>());
    Session.SelectEntity(entity);
    Step();
    const uint64_t before = Position();

    DrawnHierarchy hierarchy(Context);
    const auto draw = [&] { hierarchy.Draw(); };

    Frame(draw);

    hierarchy.Rename();

    Frame(draw);
    Key(ImGuiKey_Enter, draw);

    // Not written, as the fallback it started from isn't a name
    CHECK_FALSE(entity.Has<NameComponent>());
    CHECK_FALSE(Step());
}

TEST_CASE_METHOD(PanelRig, "The root's name starts as the scene's file, and is only saved once it is another", "[inspector view]")
{
    const ConstEntity root = Session.GetScene().GetRoot();
    REQUIRE_FALSE(root.Has<NameComponent>());

    Session.SelectEntity(root);
    Step();

    const std::string file = std::filesystem::path(Session.GetAssets().Database().GetInfo(Session.GetSceneAsset())->Path).stem().string();
    CHECK(DrawInspector().contains(file));

    SECTION("In the Inspector")
    {
        const auto draw = [this] { Inspector.Draw(); };
        const ImVec2 field(First.x + 200.0f, ToggleCentre().y);

        // Left as it was
        Click(field, draw);
        Key(ImGuiKey_Enter, draw);
        CHECK_FALSE(Step());
        CHECK_FALSE(root.Has<NameComponent>());

        // Typed in and taken back, or typed as it was shown
        Click(field, draw);
        ImGui::GetIO().AddInputCharactersUTF8("x");
        Frame(draw);
        CHECK(root.Has<NameComponent>());
        Key(ImGuiKey_Escape, draw);
        CHECK_FALSE(root.Has<NameComponent>());
        CHECK_FALSE(Step());

        Click(field, draw);
        Type(file.c_str(), draw);
        CHECK_FALSE(root.Has<NameComponent>());
        CHECK_FALSE(Step());

        Click(field, draw);
        Type("Everything", draw);
        REQUIRE(root.Has<NameComponent>());
        CHECK(root.Get<NameComponent>().Name == "Everything");

        // One step, which leaves it without a name again
        REQUIRE(Step());
        Session.Undo();
        CHECK_FALSE(root.Has<NameComponent>());
        Session.Redo();

        // The file's name means that it follows the file, also once it had another
        Click(field, draw);
        Type(file.c_str(), draw);
        CHECK_FALSE(root.Has<NameComponent>());
    }

    SECTION("In the Hierarchy")
    {
        DrawnHierarchy hierarchy(Context);
        const auto draw = [&] { hierarchy.Draw(); };
        Frame(draw);

        hierarchy.Rename();
        Frame(draw);
        Key(ImGuiKey_Enter, draw);
        CHECK_FALSE(Step());
        CHECK_FALSE(root.Has<NameComponent>());

        hierarchy.Rename();
        Frame(draw);
        Type("Everything", draw);
        REQUIRE(root.Has<NameComponent>());
        CHECK(root.Get<NameComponent>().Name == "Everything");
        CHECK(Step());

        hierarchy.Rename();
        Frame(draw);
        Type(file.c_str(), draw);
        CHECK_FALSE(root.Has<NameComponent>());
        CHECK(Step());
    }
}

TEST_CASE_METHOD(PanelRig, "On an instance only its own values can be changed in the Inspector", "[inspector view]")
{
    Temp.Write("Game/assets/lamp.scene", crimson::tests::SceneOf(R"({ "id": "00000000-0000-4000-8000-0000000000c1", "light": { "intensity": 4.0 }, "meshRenderer": {} })"));
    Session.GetAssetEditor().Refresh();

    const ConstEntity instance = Session.GetSceneEditor().CreateInstance(Session.GetAssets().Database().Find<SceneAsset>("lamp.scene"), Session.GetScene().GetRoot());
    REQUIRE(instance);
    REQUIRE(instance.Has<LightComponent>());
    Step();

    CHECK(IsOwn(instance, TypeOf<TransformComponent>()));
    CHECK(IsOwn(instance, TypeOf<NameComponent>()));
    CHECK_FALSE(IsOwn(instance, TypeOf<LightComponent>()));

    Session.SelectEntity(instance);
    const std::string text = DrawInspector();
    CHECK(text.contains("Intensity"));
    CHECK(text.contains("Instance of"));
    CHECK_FALSE(text.contains("Add Component"));

    // Nor by a material that is dropped on it, which an entity with the same component takes
    const ConstEntity ordinary = Make("Ordinary", AnyValue::Of(MeshRendererComponent{}));
    CHECK(FindDropField(Session.GetTypes(), ordinary, TypeOf<Material>()));
    CHECK_FALSE(FindDropField(Session.GetTypes(), instance, TypeOf<Material>()));

    const auto draw = [this] { Inspector.Draw(); };

    // Clicking anywhere never changes what comes from the lamp's scene, while its name can be typed
    Click(ImVec2(First.x + 200.0f, ToggleCentre().y), draw);
    Type("Porch", draw);
    CHECK(instance.Get<NameComponent>().Name == "Porch");

    for (float y = First.y + ImGui::GetFrameHeight() * 2.0f; y < Size.y; y += 6.0f)
        Click(ImVec2(First.x + 250.0f, y), draw);

    CHECK(instance.Get<LightComponent>() == LightComponent{ .Intensity = 4.0f });
}

namespace
{
    ui::props::DrawnRow LastRow()
    {
        REQUIRE_FALSE(ui::props::DrawnRows().empty());
        return ui::props::DrawnRows().back();
    }

    // The middle of the value of the row drawn last, which is where the last field's checkbox is
    ImVec2 LastFieldValue()
    {
        const ImRect value = LastRow().Value;
        return ImVec2(value.Min.x + ImGui::GetFontSize() * 0.5f, value.GetCenter().y);
    }

    // The picker button at the right end of the last row
    ImVec2 LastPicker()
    {
        const ImRect value = LastRow().Value;
        return ImVec2(value.Max.x - ImGui::GetFrameHeight() * 0.5f, value.GetCenter().y);
    }

    // An asset's view, drawn in a window tall enough for its import settings and their buttons
    struct ImportRig : PanelRig
    {
        std::optional<InspectorView> View;

        // Of the last item the view draws, which is Apply, with Revert before it
        ImRect Apply;

        std::function<void()> Draw = [this]
        {
            View->Draw();
            Apply = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        };

        void Open(AssetID asset)
        {
            ImGui::GetIO().DisplaySize = ImVec2(400.0f, 900.0f);
            Size = ImVec2(380.0f, 880.0f);

            REQUIRE(Session.GetAssetEditor().Load(asset));
            View.emplace(Context, asset);

            // Once to lay the table out, and again for where it is
            Frame(Draw);
            Frame(Draw);
        }

        void ClickApply() { Click(Apply.GetCenter(), Draw); }
        void ClickRevert() { Click(ImVec2(Apply.Min.x - ImGui::GetStyle().ItemSpacing.x - 4.0f, Apply.GetCenter().y), Draw); }
    };

    struct SettingsRig : ImportRig
    {
        TextureID Picture = Session.GetAssets().Database().Find<Texture>("picture.bmp");

        SettingsRig() { Open(Picture); }

        TextureImporter Applied() { return *Session.GetAssets().FindSettings<TextureImporter>(Picture); }

        // Flip Y is the last field of a texture's settings
        void ClickFlipY() { Click(LastFieldValue(), Draw); }
    };

    // The view of a material whose shader has only a float2 Tiling, which starts at 1 1, so its row is the last one
    struct TilingRig : PanelRig
    {
        const AssetManager& Assets = Session.GetAssets();
        MaterialID Tiled;
        std::optional<InspectorView> View;
        std::function<void()> Draw = [this] { View->Draw(); };

        // Gives the text of the view
        std::string Open(std::string_view material)
        {
            Temp.Write("Game/assets/tiled.hlsl", R"(
#include "crimson/bindings.hlsli"
cbuffer MaterialBlock : register(b0, space1)
{
    float2 Tiling; // @default 1 1
};
float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }
float4 PSMain() : SV_Target { return float4(Tiling, 0.0, 1.0); }
)");
            Temp.Write("Game/assets/tiled.mat", material);
            Session.GetAssetEditor().Refresh();

            Tiled = Assets.Database().Find<Material>("tiled.mat");
            REQUIRE(Session.GetAssetEditor().Load(Tiled));

            ImGui::GetIO().DisplaySize = ImVec2(400.0f, 900.0f);
            Size = ImVec2(380.0f, 880.0f);
            View.emplace(Context, Tiled);

            // Once to lay the table out, and again for where it is
            Frame(Draw);
            return Frame(Draw);
        }

        // With Ctrl held, a click types into the number that is there
        void TypeAt(const ImVec2& at, const char* text)
        {
            ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
            Click(at, Draw);
            ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
            Type(text, Draw);
        }
    };
}

TEST_CASE_METHOD(TilingRig, "An edited property of a material is kept in one place, with zeros for the numbers it hasn't", "[inspector view]")
{
    Open(R"({ "shader": "tiled.hlsl", "floats": { "Tiling": 3 }, "vectors": { "Tiling": [0.5, 0.25, 7, 7] } })");
    TypeAt(LastFieldValue(), "2");

    CHECK(Assets.Get(Tiled).Vectors == std::map<std::string, glm::vec4>{ { "Tiling", glm::vec4(2.0f, 0.25f, 0.0f, 0.0f) } });
    CHECK(Assets.Get(Tiled).Floats.empty());
}

TEST_CASE_METHOD(TilingRig, "A property that a material only has among the wrong values is shown as it is drawn", "[inspector view]")
{
    CHECK(Open(R"({ "shader": "tiled.hlsl", "floats": { "Tiling": 3 } })").contains("Tiling 3"));

    // The second number, which leaves the first as it was shown
    TypeAt(ImVec2(Size.x * 0.85f, LastFieldValue().y), "2");

    CHECK(Assets.Get(Tiled).Vectors == std::map<std::string, glm::vec4>{ { "Tiling", glm::vec4(3.0f, 2.0f, 0.0f, 0.0f) } });
    CHECK(Assets.Get(Tiled).Floats.empty());
}

TEST_CASE_METHOD(SettingsRig, "Import settings changed in the Inspector change nothing until applied, and Revert drops them", "[inspector view]")
{
    ClickFlipY();

    CHECK(Applied() == TextureImporter{});
    CHECK_FALSE(Step());

    ClickRevert();
    ClickApply();
    CHECK(Applied() == TextureImporter{});

    // The checkbox shows what is applied again, so a click turns it on rather than off
    ClickFlipY();
    ClickApply();
    CHECK(Applied() == TextureImporter{ .FlipY = true });
}

TEST_CASE_METHOD(SettingsRig, "Applying import settings in the Inspector is one step, which undo takes back", "[inspector view]")
{
    const uint64_t before = Position();

    ClickFlipY();
    ClickApply();

    CHECK(Applied() == TextureImporter{ .FlipY = true });
    CHECK_FALSE(Session.IsUnsaved(Picture));

    REQUIRE(Step());
    CHECK(Session.GetHistory().UndoLabel() == "Apply Import Settings");

    Session.Undo();
    CHECK(Applied() == TextureImporter{});
    CHECK(Position() == before);
}

TEST_CASE_METHOD(SettingsRig, "A draft of import settings is dropped when the settings change under it", "[inspector view]")
{
    ClickFlipY();

    const TextureImporter changed{ .Srgb = false };
    REQUIRE(Session.GetAssetEditor().EditSettings(Picture, [&](MutAnyPtr settings) { settings.As<TextureImporter>() = changed; }));
    Frame(Draw);

    // What was drawn is what was applied, so there is nothing to apply
    ClickApply();
    CHECK(Applied() == changed);

    ClickFlipY();
    ClickApply();
    CHECK(Applied() == TextureImporter{ .Srgb = false, .FlipY = true });
}

namespace
{
    // Which of the sections that were drawn
    enum class Section { First, Last };

    // The picker button of the first field of a section, at the right end of the first row of the section's rows
    ImVec2 FirstFieldPicker(Section section = Section::Last)
    {
        const std::span<const ui::props::DrawnRow> rows = ui::props::DrawnRows();
        REQUIRE_FALSE(rows.empty());

        const ui::props::DrawnRow& first = section == Section::First ? rows.front()
            : *std::ranges::find(rows, rows.back().Rows, &ui::props::DrawnRow::Rows);

        return ImVec2(first.Value.Max.x - ImGui::GetFrameHeight() * 0.5f, first.Value.GetCenter().y);
    }
}

TEST_CASE_METHOD(ImportRig, "A model's settings have a row for each material its import made, which is the material until another is picked", "[inspector view]")
{
    const AssetDatabase& database = Session.GetAssets().Database();
    const MeshID mesh = database.Find<Mesh>("model/model.obj");
    const MaterialID other = database.Find<Material>("engine/materials/M_Default.mat");
    const AssetID stone = AssetID::FromName(mesh, "stone");
    REQUIRE(other);

    Open(mesh);
    CHECK(Frame(Draw).contains("stone"));

    const auto pick = [&](AssetID asset, AssetID shown)
    {
        Click(LastPicker(), Draw);
        REQUIRE(Context.Picker.IsOpen());
        CHECK(Context.Picker.Selected() == PickerKey(shown));

        Context.Picker.Choose(AssetID(asset));
        Frame(Draw);
        Frame(Draw);
        ClickApply();
        return Session.GetAssets().FindSettings<ObjImporter>(mesh)->Materials;
    };

    // Another material is a row, none is an empty one, and the sub-asset itself is none at all
    CHECK(pick(other, stone) == std::map<std::string, MaterialID>{ { "stone", other } });
    CHECK(pick({}, other) == std::map<std::string, MaterialID>{ { "stone", {} } });
    CHECK(pick(stone, {}).empty());
}

TEST_CASE_METHOD(PanelRig, "Picking a mesh in a Mesh Renderer fills its materials, as one step", "[inspector view]")
{
    const AssetDatabase& database = Session.GetAssets().Database();
    const MeshID mesh = database.Find<Mesh>("model/model.obj");
    REQUIRE(Session.GetAssetEditor().Load(mesh));
    const MaterialID stone = database.As<Material>(database.Output(mesh, "stone"));
    REQUIRE(stone);

    const ConstEntity entity = Make("Rock", AnyValue::Of(MeshRendererComponent{}));
    Session.SelectEntity(entity);
    Step();
    const uint64_t before = Position();

    const auto draw = [this] { Inspector.Draw(); };
    DrawInspector();
    DrawInspector();

    Click(FirstFieldPicker(), draw);
    REQUIRE(Context.Picker.IsOpen());
    Context.Picker.Choose(AssetID(mesh));
    DrawInspector();

    // The slots were filled on the copy before it was written, so the mesh and its materials are one change
    CHECK(entity.Get<MeshRendererComponent>().MeshAsset == mesh);
    CHECK(entity.Get<MeshRendererComponent>().MaterialAssets == std::vector{ stone });

    // One step, which takes both back
    REQUIRE(Step());
    Session.Undo();
    CHECK_FALSE(entity.Get<MeshRendererComponent>().MeshAsset);
    CHECK(entity.Get<MeshRendererComponent>().MaterialAssets.empty());
    CHECK(Position() == before);
}

TEST_CASE_METHOD(PanelRig, "A struct in a component, and in a list of it, is saved, drawn, undone and followed", "[inspector view]")
{
    const AssetManager& assets = Session.GetAssets();
    REQUIRE(Session.GetTypes().Register<Armory>());

    Temp.Write("Game/assets/armed.scene", R"({ "version": 1, "entities": [ { "name": "Guard" } ] })");
    Session.GetAssetEditor().Refresh();
    Session.OpenScene(assets.Database().Find<SceneAsset>("armed.scene"));
    Session.Update(0.0f);

    const ConstEntity guard = Session.GetScene().GetEntity(UnderRoot(Session.GetScene())[0]);
    const TextureID picture = assets.Database().Find<Texture>("picture.bmp");
    Session.GetSceneEditor().Put(guard, AnyValue::Of(Armory{ .Spares = { { .Damage = 2.0f }, { .Icon = picture } }, .Main = { .Damage = 5.0f } }));
    REQUIRE(Session.SaveAll());

    const auto saved = [&]
    {
        std::ifstream file(Temp.Path() / "Game/assets/armed.scene");
        return nlohmann::ordered_json::parse(file).at("root").at("children").at(0).at("armory").dump();
    };

    const std::string guid = picture.ToString();
    CHECK(saved() == R"({"spares":[{"icon":null,"damage":2.0},{"icon":{"guid":")" + guid + R"(","path":"picture.bmp"},"damage":1.0}],"main":{"icon":null,"damage":5.0}})");

    // A moved file is followed without the scene being saved
    REQUIRE(Session.GetAssetEditor().Rename(picture, "icons/sword.bmp"));
    CHECK(saved().contains("icons/sword.bmp"));

    std::vector<AssetID> found;
    assets.ForEachReference(guard.Find(TypeOf<Armory>()), [&](AssetID id) { found.push_back(id); });
    CHECK(found == std::vector{ AssetID(picture) });

    ImGui::GetIO().DisplaySize = ImVec2(400.0f, 900.0f);
    Size = ImVec2(380.0f, 880.0f);

    InspectorView view(Context, TypeOf<Armory>(), guard);
    const auto draw = [&] { view.Draw(); };
    Frame(draw);
    const std::string text = Frame(draw);
    CHECK(text.contains("Spares"));
    CHECK(text.contains("Main"));
    CHECK(Count(text, "Damage") == 3);
    CHECK(Count(text, "Icon") == 3);

    // Its last field, the main one's damage, has the space that ends a group under it
    Step();
    const uint64_t before = Position();
    const float bottom = LastRow().Value.GetCenter().y + ImGui::GetFrameHeight() * 0.5f;
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    Click(ImVec2(LastFieldValue().x, bottom - ImGui::GetFrameHeight() * 0.5f), draw);
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
    Type("7", draw);

    CHECK(guard.Get<Armory>().Main.Damage == 7.0f);
    CHECK(guard.Get<Armory>().Spares[0].Damage == 2.0f);

    REQUIRE(Step());
    Session.Undo();
    CHECK(guard.Get<Armory>().Main.Damage == 5.0f);
    CHECK(guard.Get<Armory>().Spares[1].Icon == picture);
}

namespace
{
    // What has a list of its own to be edited
    struct Route
    {
        std::vector<float> Stops;
    };

    void Describe(ComponentBuilder<Route>& route) { route.Named("route", "Route").Export("stops", &Route::Stops); }
}

TEST_CASE_METHOD(PanelRig, "A list takes an entry, loses one and is reordered by its grips, each as one undo step", "[inspector view]")
{
    REQUIRE(Session.GetTypes().Register<Route>());
    const ConstEntity guard = Make("Guard", AnyValue::Of(Route{ .Stops = { 1.0f, 2.0f, 3.0f } }));
    Step();

    ImGui::GetIO().DisplaySize = ImVec2(400.0f, 900.0f);
    Size = ImVec2(380.0f, 880.0f);

    InspectorView view(Context, TypeOf<Route>(), guard);
    const auto draw = [&] { view.Draw(); };
    Frame(draw);
    Frame(draw);

    // The list's line, and under it its entries
    const auto rowAt = [](size_t row) { return ui::props::DrawnRows()[row].Value; };
    const float half = ImGui::GetFrameHeight() * 0.5f;
    const auto add = [&] { return ImVec2(rowAt(0).Max.x - half, rowAt(0).GetCenter().y); };
    const auto remove = [&](size_t entry) { return ImVec2(rowAt(entry + 1).Max.x - half, rowAt(entry + 1).GetCenter().y); };
    const auto grip = [&](size_t entry) { return ImVec2(rowAt(0).Min.x + 16.0f, rowAt(entry + 1).GetCenter().y); };

    const auto stops = [&] { return guard.Get<Route>().Stops; };
    const std::vector<float> before{ 1.0f, 2.0f, 3.0f };

    const auto oneStep = [&](const std::vector<float>& expected)
    {
        CHECK(stops() == expected);
        REQUIRE(Step());
        CHECK_FALSE(Step());
        Session.Undo();
        CHECK(stops() == before);
        Frame(draw);
    };

    const auto drag = [&](size_t entry, float toY, bool cancel = false)
    {
        const ImVec2 from = grip(entry);
        ImGui::GetIO().AddMousePosEvent(from.x, from.y);
        Frame(draw);
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        Frame(draw);
        ImGui::GetIO().AddMousePosEvent(from.x, toY);
        Frame(draw);

        if (cancel)
            Key(ImGuiKey_Escape, draw);

        ImGui::GetIO().AddMouseButtonEvent(0, false);
        Frame(draw);
        Frame(draw);
    };

    Click(add(), draw);
    oneStep({ 1.0f, 2.0f, 3.0f, 0.0f });

    Click(remove(0), draw);
    oneStep({ 2.0f, 3.0f });
    Click(remove(1), draw);
    oneStep({ 1.0f, 3.0f });
    Click(remove(2), draw);
    oneStep({ 1.0f, 2.0f });

    // Under the last one, and above the first
    drag(0, rowAt(3).Max.y + 4.0f);
    oneStep({ 2.0f, 3.0f, 1.0f });
    drag(2, rowAt(1).Min.y + 2.0f);
    oneStep({ 3.0f, 1.0f, 2.0f });

    // Escape lets go of the entry, and where it was dropped changes nothing
    drag(0, rowAt(3).Max.y + 4.0f, true);
    CHECK(stops() == before);
    CHECK_FALSE(Step());
}

namespace
{
    // The view of a mesh renderer, whose slots are the rows before the last one, its Cast Shadows
    struct SlotsRig : PanelRig
    {
        const AssetManager& Assets = Session.GetAssets();
        ConstEntity Rock = Make("Rock");
        std::optional<InspectorView> View;
        std::function<void()> Draw = [this] { View->Draw(); };

        // Gives the text of the view
        std::string Open(const MeshRendererComponent& renderer)
        {
            Session.GetSceneEditor().Put(Rock, AnyValue::Of(renderer));
            View.emplace(Context, TypeOf<MeshRendererComponent>(), Rock);

            Frame(Draw);
            return Frame(Draw);
        }

        void OpenLastSlot()
        {
            const float half = ImGui::GetFrameHeight() * 0.5f;
            const std::span<const ui::props::DrawnRow> rows = ui::props::DrawnRows();
            REQUIRE(rows.size() > 1);

            const ImRect slot = rows[rows.size() - 2].Value;
            Click(ImVec2(slot.Max.x - half, slot.GetCenter().y), Draw);
            REQUIRE(Context.Picker.IsOpen());
        }

        void PickInLastSlot(AssetID asset)
        {
            OpenLastSlot();
            Context.Picker.Choose(AssetID(asset));
            Frame(Draw);
        }

        const std::vector<MaterialID>& Materials() { return Rock.Get<MeshRendererComponent>().MaterialAssets; }
    };
}

TEST_CASE_METHOD(SlotsRig, "A mesh renderer without a mesh has a row for each material it holds", "[inspector view]")
{
    const std::string text = Open({ .MaterialAssets = std::vector<MaterialID>(2) });
    CHECK(text.contains("Material 0"));
    CHECK(text.contains("Material 1"));

    // An empty one shows what it draws, so its picker starts there
    OpenLastSlot();
    CHECK(Context.Picker.Selected() == PickerKey(Id("engine/materials/M_Default.mat")));
    CHECK(Materials() == std::vector<MaterialID>(2));
}

TEST_CASE_METHOD(SlotsRig, "A mesh renderer without slots has no list of materials", "[inspector view]")
{
    CHECK_FALSE(Open({}).contains("Materials"));
    CHECK(View->SectionTitles() == std::vector<std::string>{ "Mesh Renderer" });
}

TEST_CASE_METHOD(SlotsRig, "A mesh renderer has a row for each slot of its mesh, and only a pick sizes its list to them", "[inspector view]")
{
    Temp.Write("Game/assets/model/two.obj", "mtllib two.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl stone\nf 1 2 3\nusemtl wood\nf 1 2 3\n");
    Temp.Write("Game/assets/model/two.mtl", "newmtl stone\nKd 1 1 1\n\nnewmtl wood\nKd 1 0 0\n");
    Session.GetAssetEditor().Refresh();

    const MeshID mesh = Assets.Database().Find<Mesh>("model/two.obj");
    REQUIRE(Session.GetAssetEditor().Load(mesh));

    const std::string text = Open({ .MeshAsset = mesh });
    CHECK(text.contains("stone"));
    CHECK(text.contains("wood"));
    CHECK(Materials().empty());

    const MaterialID material = Assets.Database().Find<Material>("mine.mat");
    REQUIRE_FALSE(Assets.Find(material));

    PickInLastSlot(material);
    CHECK(Materials() == std::vector<MaterialID>{ {}, material });
    CHECK(Assets.Find(material));

    // None empties the slot, and keeps it
    PickInLastSlot({});
    CHECK(Materials() == std::vector<MaterialID>(2));
}

TEST_CASE_METHOD(SlotsRig, "A field that a plugin draws itself is shown once, and the others still are", "[inspector view]")
{
    SECTION("The materials of a mesh renderer")
    {
        const std::string text = Open({ .MaterialAssets = std::vector<MaterialID>(1) });

        // Its list stands at its place in the component, between the mesh and what follows it
        CHECK(Count(text, "Materials") == 1);
        CHECK(Count(text, "Material 0") == 1);
        CHECK(text.find("Mesh") < text.find("Materials"));
        CHECK(text.find("Materials") < text.find("Cast Shadows"));
        CHECK(View->SectionTitles() == std::vector<std::string>{ "Mesh Renderer" });
    }

    SECTION("The values of a material")
    {
        const AssetID material = Id("mine.mat");
        REQUIRE(Session.GetAssetEditor().Load(material));
        View.emplace(Context, material);

        const std::string text = Frame(Draw);
        CHECK_FALSE(text.contains("Textures"));
        CHECK_FALSE(text.contains("Floats"));
        CHECK_FALSE(text.contains("Vectors"));
        CHECK(text.contains("Render Mode"));
        CHECK(text.contains("Cull"));
        CHECK(View->SectionTitles() == std::vector<std::string>{ "Material", "Properties", "Textures" });
    }
}

TEST_CASE_METHOD(PanelRig, "A runtime component draws and edits through its AnyValue copy", "[inspector view]")
{
    const TypeInfo* health = crimson::tests::RegisterScriptComponent(Session.GetTypes(), "health", "Health", { { "max", "Max", int32_t{ 3 } } });
    REQUIRE(health);

    const ConstEntity entity = Make("Guard", AnyValue::New(*health));
    Session.SelectEntity(entity);
    Step();
    const uint64_t before = Position();

    const auto draw = [this] { Inspector.Draw(); };
    DrawInspector();
    DrawInspector();

    // A drag field takes typing once it is clicked with Ctrl held
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    Click(LastFieldValue(), draw);
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
    Type("7", draw);

    CHECK(crimson::tests::ScriptValue<int32_t>(entity, *health, "max") == 7);

    REQUIRE(Step());

    // Drawing it again changes nothing more
    DrawInspector();
    DrawInspector();
    CHECK_FALSE(Step());

    Session.Undo();
    CHECK(crimson::tests::ScriptValue<int32_t>(entity, *health, "max") == 3);
    CHECK(Position() == before);
}

TEST_CASE_METHOD(TilingRig, "Another shader picked for a material, and the properties it takes away, are one step", "[inspector view]")
{
    Open(R"({ "shader": "tiled.hlsl", "floats": { "Glow": 1 } })");
    const uint64_t before = Position();
    const Material original = Assets.Get(Tiled);

    // The first field of a material is its shader
    Click(FirstFieldPicker(Section::First), Draw);
    REQUIRE(Context.Picker.IsOpen());

    const AssetID lit = Id("engine/shaders/S_Lit.hlsl");
    Context.Picker.Choose(AssetID(lit));

    // As the editor does, where a step doesn't end while something is still being picked
    const auto update = [&]
    {
        Frame(Draw);
        Context.Picker.EndFrame();

        if (!Context.Picker.IsInUse())
            Step();
    };

    // It draws with the new shader while the picker is open, and lets go of what that lacks once it is closed
    update();
    CHECK(AssetID(Assets.Get(Tiled).Shader) == lit);
    CHECK(Assets.Get(Tiled).Floats.contains("Glow"));

    Context.Picker.Confirm();
    update();
    update();
    CHECK_FALSE(Assets.Get(Tiled).Floats.contains("Glow"));

    REQUIRE(Position() != before);
    Session.Undo();
    CHECK(Assets.Get(Tiled) == original);
    CHECK(Position() == before);
}

namespace
{
    // An entity that follows another, and an instance of a scene to pick or drag from
    struct FollowRig : PanelRig
    {
        ConstEntity Instance;
        ConstEntity Inside;   // directly under the instance
        ConstEntity Follower;
        DrawnHierarchy Hierarchy{ Context };
        std::vector<ConstEntity> Shown;

        FollowRig()
        {
            ImGui::GetIO().MouseDoubleClickTime = 0.0f; // the clicks of a test are close together
            ImGui::GetCurrentContext()->LogDepthToExpandDefault = 0; // logging the text of a frame opens trees otherwise
            Session.GetTypes().Register<Follow>();
            Temp.Write("Game/assets/crate.scene", R"({ "version": 1, "entities": [ { "name": "Lid" } ] })");
            Session.GetAssetEditor().Refresh();

            Instance = Session.GetSceneEditor().CreateInstance(Session.GetAssets().Database().Find<SceneAsset>("crate.scene"), Session.GetScene().GetRoot());
            Inside = Session.GetScene().GetEntity(Instance.Get<RelationshipComponent>().Children.at(0));
            Step();

            Follower = Make("Follower", AnyValue::Of(Follow{}));
            Context.ShowEntity = [this](ConstEntity entity) { Shown.push_back(entity); };
        }

        [[nodiscard]] EntityID Target() const { return Follower.Get<Follow>().Target; }

        // The Hierarchy over the Inspector, in one window
        void DrawBoth()
        {
            if (ImGui::BeginChild("Hierarchy", ImVec2(0.0f, 200.0f)))
                Hierarchy.Draw();
            ImGui::EndChild();
            Inspector.Draw();
        }

        // The middle of the row of the entity, or nothing if it isn't shown. Rows draw their names themselves, which isn't in
        // the text of the frame, so it is found by what clicking selects.
        std::optional<ImVec2> FindRow(ConstEntity entity, const std::function<void()>& draw)
        {
            constexpr float kStep = 4.0f;
            const ConstEntity selected = Session.GetSelected();
            std::optional<float> top;
            float bottom = 0.0f;

            for (float y = First.y; y < First.y + 195.0f; y += kStep)
            {
                Session.SelectEntity({});
                Click(ImVec2(150.0f, y), draw);

                if (Session.GetSelected() == entity)
                {
                    top = top.value_or(y);
                    bottom = y;
                }
            }

            Session.SelectEntity(selected);
            Frame(draw);
            Frame(draw);
            return top ? std::optional(ImVec2(150.0f, (*top + bottom) * 0.5f)) : std::nullopt;
        }

        // On the name in the field, left of its button
        [[nodiscard]] ImVec2 FieldName() const
        {
            const ImVec2 button = FirstFieldPicker();
            return ImVec2(button.x - 60.0f, button.y);
        }

        void Drag(const ImVec2& from, const ImVec2& to, const std::function<void()>& draw)
        {
            ImGui::GetIO().AddMousePosEvent(from.x, from.y);
            Frame(draw);
            ImGui::GetIO().AddMouseButtonEvent(0, true);
            Frame(draw);

            for (int step = 1; step <= 8; ++step)
            {
                const float t = static_cast<float>(step) / 8.0f;
                ImGui::GetIO().AddMousePosEvent(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t);
                Frame(draw);
            }

            ImGui::GetIO().AddMouseButtonEvent(0, false);
            Frame(draw);
            Frame(draw);
        }
    };
}

TEST_CASE_METHOD(FollowRig, "An entity in an instance is picked for a component, as one step", "[inspector view]")
{
    Session.SelectEntity(Follower);
    Step();
    const auto draw = [this] { Inspector.Draw(); };
    DrawInspector();
    DrawInspector();

    Click(FirstFieldPicker(), draw);
    REQUIRE(Context.Picker.IsOpen());
    Context.Picker.Choose(Inside.Get<IdComponent>().Id);
    DrawInspector();

    CHECK(Target() == Inside.Get<IdComponent>().Id);

    REQUIRE(Step());
    Session.Undo();
    CHECK_FALSE(Target());

    Session.Redo();
    CHECK(Target() == Inside.Get<IdComponent>().Id);
}

TEST_CASE_METHOD(FollowRig, "Clicking the name in an entity field shows the entity, and an empty one shows nothing", "[inspector view]")
{
    Session.SelectEntity(Follower);
    const auto draw = [this] { Inspector.Draw(); };
    DrawInspector();
    DrawInspector();

    const ImVec2 name = FieldName();
    Click(name, draw);
    CHECK(Shown.empty());

    Session.GetSceneEditor().Put(Follower, AnyValue::Of(Follow{ Inside.Get<IdComponent>().Id }));
    Click(name, draw);

    REQUIRE(Shown.size() == 1);
    CHECK(Shown[0].GetRaw() == Inside.GetRaw());
    CHECK(Session.GetSelected() == Follower);
}

TEST_CASE_METHOD(FollowRig, "An entity of an instance is dragged from the Hierarchy into a field, and stays where it is", "[inspector view]")
{
    Session.SelectEntity(Follower);
    Step();

    const auto draw = [this] { DrawBoth(); };
    Frame(draw);
    const std::optional<ImVec2> inside = FindRow(Inside, draw);
    const std::optional<ImVec2> follower = FindRow(Follower, draw);
    REQUIRE(inside);
    REQUIRE(follower);

    SECTION("Into the field")
    {
        Drag(*inside, FieldName(), draw);

        CHECK(Target() == Inside.Get<IdComponent>().Id);
        CHECK(Session.GetSelected() == Follower);
        CHECK(Step());
    }

    SECTION("Onto another row, which would move one of the scene's own")
    {
        const ConstEntity other = Make("Other");
        Frame(draw);
        const std::optional<ImVec2> row = FindRow(other, draw);
        REQUIRE(row);

        Drag(*inside, *follower, draw);
        CHECK(Inside.Get<RelationshipComponent>().Parent == Instance.GetRaw());
        CHECK_FALSE(Step());

        Drag(*row, *follower, draw);
        CHECK(other.Get<RelationshipComponent>().Parent == Follower.GetRaw());
        CHECK(Step());
    }
}

namespace
{
    // A bar that shows a health, which a placed player has itself
    struct HealthRig : FollowRig
    {
        ConstEntity Player;
        ConstEntity Bar;

        HealthRig()
        {
            Session.GetTypes().Register<crimson::tests::HealthComponent>();
            Session.GetTypes().Register<crimson::tests::HealthBarComponent>();
            Temp.Write("Game/assets/player.scene", R"({ "version": 3, "root": { "health": { "max": 5 } } })");
            Session.GetAssetEditor().Refresh();

            Player = Session.GetSceneEditor().CreateInstance(Session.GetAssets().Database().Find<SceneAsset>("player.scene"), Session.GetScene().GetRoot());
            Step();

            Bar = Make("Bar", AnyValue::Of(crimson::tests::HealthBarComponent{}));
            Session.SelectEntity(Bar);
            Step();
        }

        [[nodiscard]] EntityID Shows() const { return Bar.Get<crimson::tests::HealthBarComponent>().Shows; }

        // Right-clicks there and takes the menu's only entry
        void Reset(const ImVec2& at, const std::function<void()>& draw)
        {
            ImGui::GetIO().AddMousePosEvent(at.x, at.y);
            Frame(draw);
            ImGui::GetIO().AddMouseButtonEvent(1, true);
            Frame(draw);
            ImGui::GetIO().AddMouseButtonEvent(1, false);
            Frame(draw);
            Frame(draw);

            const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
            REQUIRE(popups.Size == 1);
            Click(popups.back().Window->Rect().GetCenter(), draw);
        }
    };
}

TEST_CASE_METHOD(HealthRig, "A placed scene is picked for its component, and reset, each as one step", "[inspector view]")
{
    const auto draw = [this] { Inspector.Draw(); };
    DrawInspector();
    DrawInspector();

    Click(FirstFieldPicker(), draw);
    REQUIRE(Context.Picker.IsOpen());
    Context.Picker.Choose(Player.Get<IdComponent>().Id);
    Context.Picker.Confirm();
    DrawInspector();

    CHECK(Shows() == Player.Get<IdComponent>().Id);
    REQUIRE(Step());

    Reset(FirstFieldPicker(), draw);
    CHECK_FALSE(Shows());
    REQUIRE(Step());

    // On its name too
    Session.Undo();
    DrawInspector();
    Reset(FieldName(), draw);
    CHECK_FALSE(Shows());
    REQUIRE(Step());

    Session.Undo();
    CHECK(Shows() == Player.Get<IdComponent>().Id);
    Session.Undo();
    CHECK_FALSE(Shows());
    Session.Redo();
    CHECK(Shows() == Player.Get<IdComponent>().Id);
}

TEST_CASE_METHOD(HealthRig, "Only an entity with the component is dragged into its field", "[inspector view]")
{
    const auto draw = [this] { DrawBoth(); };
    Frame(draw);
    const std::optional<ImVec2> player = FindRow(Player, draw);
    const std::optional<ImVec2> follower = FindRow(Follower, draw);
    REQUIRE(player);
    REQUIRE(follower);

    Drag(*follower, FieldName(), draw);
    CHECK_FALSE(Shows());

    Drag(*player, FieldName(), draw);
    CHECK(Shows() == Player.Get<IdComponent>().Id);
    CHECK(Step());
}

namespace
{
    // A component that names an asset
    struct Banner
    {
        TextureID Picture;
    };

    void Describe(ComponentBuilder<Banner>& banner) { banner.Named("banner", "Banner").Export("picture", &Banner::Picture); }
}

TEST_CASE_METHOD(HealthRig, "A field of a placed scene can't be changed, but clicking its name still shows what it names", "[inspector view]")
{
    Session.GetTypes().Register<Banner>();
    std::vector<AssetID> shownAssets;
    Context.ShowAsset = [&](AssetID asset) { shownAssets.push_back(asset); };

    const auto place = [&](const std::string& component)
    {
        Temp.Write("Game/assets/sign.scene", crimson::tests::SceneOf(R"({ "id": "00000000-0000-4000-8000-0000000000c1", "health": {}, )" + component + " }"));
        Session.GetAssetEditor().Refresh();
        const ConstEntity sign = Session.GetSceneEditor().CreateInstance(Session.GetAssets().Database().Find<SceneAsset>("sign.scene"), Session.GetScene().GetRoot());
        REQUIRE(sign);
        Session.SelectEntity(sign);
        Step();
        return sign;
    };

    const auto draw = [this] { DrawBoth(); };

    SECTION("An entity")
    {
        const ConstEntity sign = place(R"("healthBar": { "shows": "00000000-0000-4000-8000-0000000000c1" })");
        const std::optional<ImVec2> player = FindRow(Player, draw);
        REQUIRE(player);

        // Neither a drop, which is no click, nor the picker
        Drag(*player, FieldName(), draw);
        CHECK(Shown.empty());
        Drag(ImVec2(First.x + 10.0f, FieldName().y), FieldName(), draw);
        CHECK(Shown.empty());
        Click(FirstFieldPicker(), draw);
        CHECK_FALSE(Context.Picker.IsOpen());
        CHECK(Shown.empty());

        Click(FieldName(), draw);
        REQUIRE(Shown.size() == 1);
        CHECK(Shown[0] == sign);
        CHECK(sign.Get<crimson::tests::HealthBarComponent>().Shows == sign.Get<IdComponent>().Id);
    }

    SECTION("An asset")
    {
        place(R"("banner": { "picture": "picture.bmp" })");
        Frame(draw);
        Frame(draw);

        Click(FirstFieldPicker(), draw);
        CHECK_FALSE(Context.Picker.IsOpen());
        CHECK(shownAssets.empty());

        Click(FieldName(), draw);
        CHECK(shownAssets == std::vector{ Id("picture.bmp") });
    }

    CHECK_FALSE(Step());
}

TEST_CASE_METHOD(FollowRig, "Pinging an entity opens what it is under and leaves the selection alone", "[inspector view]")
{
    Session.SelectEntity(Follower);
    const auto draw = [this] { Hierarchy.Draw(); };
    Frame(draw);

    const std::optional<ImVec2> instance = FindRow(Instance, draw);
    REQUIRE(instance);
    const ImVec2 arrow(First.x + ImGui::GetStyle().IndentSpacing + ImGui::GetFontSize() * 0.5f, instance->y);

    Click(arrow, draw);
    REQUIRE_FALSE(FindRow(Inside, draw));

    Hierarchy.Ping(Inside);
    Frame(draw);
    CHECK(Session.GetSelected() == Follower);
    CHECK(FindRow(Inside, draw));

    // Opened once, so it can be closed again
    Click(arrow, draw);
    CHECK_FALSE(FindRow(Inside, draw));
}

namespace
{
    // The Hierarchy, with what a hand does in it: it grabs a name, moves over several frames, a little unsteadily, and lets go
    struct HierarchyRig : PanelRig
    {
        DrawnHierarchy Hierarchy{ Context };
        std::function<void()> Draw = [this] { Hierarchy.Draw(); };
        ConstEntity Focused;

        HierarchyRig()
        {
            Context.FocusEntity = [this](ConstEntity entity) { Focused = entity; };
        }

        [[nodiscard]] ImGuiID RowId(ConstEntity entity) const
        {
            const ConstEntity parent = Session.GetScene().GetEntity(entity.Get<RelationshipComponent>().Parent);
            const ImGuiID under = parent ? RowId(parent) : ImGui::FindWindowByName("Rig")->ID;
            const int scope = static_cast<int>(std::hash<EntityID>{}(entity.Get<IdComponent>().Id));

            return crimson::tests::In(crimson::tests::In(under, scope), "##Entity");
        }

        void Move(ImVec2 to)
        {
            ImGui::GetIO().AddMousePosEvent(to.x, to.y);
            Frame(Draw);
        }

        // The middle of the entity's row, at the name, as the pointer finds it going down the panel
        ImVec2 Row(ConstEntity entity)
        {
            Frame(Draw);

            for (float y = 0.0f; y < 560.0f; y += 2.0f)
            {
                Move(ImVec2(120.0f, y));
                Frame(Draw);

                if (ImGui::GetCurrentContext()->HoveredId == RowId(entity))
                    return ImVec2(120.0f, y + 11.0f);
            }

            FAIL("The entity has no row");
            return {};
        }

        void Press(ImVec2 at)
        {
            Move(at);
            Frame(Draw);
            ImGui::GetIO().AddMouseButtonEvent(0, true);
            Frame(Draw);
        }

        void Glide(ImVec2 from, ImVec2 to)
        {
            constexpr int kSteps = 20;
            for (int step = 1; step <= kSteps; ++step)
            {
                const float t = static_cast<float>(step) / kSteps;
                const float wobble = step < kSteps ? static_cast<float>(step % 3) - 1.0f : 0.0f;
                Move(ImVec2(from.x + (to.x - from.x) * t + wobble, from.y + (to.y - from.y) * t));
            }
        }

        void Release()
        {
            ImGui::GetIO().AddMouseButtonEvent(0, false);
            Frame(Draw);
            Frame(Draw);
        }

        void Drag(ImVec2 from, ImVec2 to)
        {
            Press(from);
            Glide(from, to);
            Release();
        }

        [[nodiscard]] std::vector<std::string> Children(ConstEntity of) const
        {
            std::vector<std::string> names;
            for (const entt::entity child : of.Get<RelationshipComponent>().Children)
                names.push_back(Session.GetScene().GetEntity(child).Get<NameComponent>().Name);

            return names;
        }

        ConstEntity Under(const char* name, ConstEntity parent)
        {
            const ConstEntity entity = Session.GetSceneEditor().Create(name, parent);
            Step();
            return entity;
        }
    };

    using Names = std::vector<std::string>;
}

TEST_CASE_METHOD(HierarchyRig, "Entities are dragged about the Hierarchy by their names", "[inspector view][hierarchy]")
{
    const ConstEntity root = Session.GetScene().GetRoot();
    const ConstEntity floor = Make("Floor");
    const ConstEntity lights = Make("Lights");
    const ConstEntity sun = Under("Sun", lights);
    const ConstEntity spot = Under("Spot", lights);
    const ConstEntity camera = Make("Camera");

    // The new project's scene has entities of its own, so the order is checked among those made here
    const auto made = [this](ConstEntity of)
    {
        Names names = Children(of);
        std::erase_if(names, [](const std::string& name) { return name != "Floor" && name != "Lights" && name != "Spot" && name != "Camera" && name != "model"; });
        return names;
    };

    SECTION("Between two rows, as one step, and it ends up selected")
    {
        const ImVec2 to = Row(sun);
        const ImVec2 from = Row(camera);
        Drag(from, ImVec2(to.x + 2.0f, to.y + 10.0f));
        CHECK(Step());

        CHECK(Children(lights) == Names{ "Sun", "Camera", "Spot" });
        CHECK(Session.GetSelected() == camera);

        Session.Undo();
        CHECK(Children(lights) == Names{ "Sun", "Spot" });
        CHECK(made(root) == Names{ "Floor", "Lights", "Camera" });
    }

    SECTION("Onto a row, as its child")
    {
        const ImVec2 to = Row(floor);
        Drag(Row(camera), to);
        CHECK(Step());

        CHECK(Children(floor) == Names{ "Camera" });
    }

    SECTION("The last of a group is moved left on its own row to leave it")
    {
        const ImVec2 at = Row(spot);
        Drag(at, ImVec2(at.x - 16.0f, at.y + 3.0f));
        CHECK(Step());

        CHECK(Children(lights) == Names{ "Sun" });
        CHECK(made(root) == Names{ "Floor", "Lights", "Spot", "Camera" });
    }

    SECTION("And moved right it goes into the one above")
    {
        const ImVec2 at = Row(camera);
        Drag(at, ImVec2(at.x + 16.0f, at.y - 3.0f));
        CHECK(Step());

        CHECK(Children(lights) == Names{ "Sun", "Spot", "Camera" });
    }

    SECTION("Moved sideways by less than it takes, it stays")
    {
        const ImVec2 at = Row(spot);
        Drag(at, ImVec2(at.x - 8.0f, at.y + 2.0f));
        CHECK_FALSE(Step());
    }

    SECTION("Below all rows, sideways says how deep")
    {
        const ImVec2 at = Row(floor);
        const ImVec2 last = Row(camera);

        Drag(at, ImVec2(at.x + 16.0f, last.y + 100.0f));
        CHECK(Step());

        CHECK(made(root) == Names{ "Lights", "Camera", "Floor" });
    }

    SECTION("Onto itself or what is under it, nothing is done")
    {
        const ImVec2 to = Row(sun);
        Drag(Row(lights), to);
        CHECK_FALSE(Step());
    }

    SECTION("A closed row opens when something is held onto it for a moment")
    {
        // Closed by its arrow, which is left of its icon
        const ImVec2 row = Row(lights);
        const float arrow = First.x + ImGui::GetStyle().IndentSpacing + 16.0f;
        Press(ImVec2(arrow, row.y));
        Release();

        const ImVec2 from = Row(camera);
        const ImVec2 to = Row(lights);
        Press(from);
        Glide(from, to);

        // The rows of what is closed aren't drawn until then
        const float below = to.y + 24.0f;
        for (int frame = 0; frame < 10; ++frame)
            Frame(Draw);
        Move(ImVec2(to.x, below));
        CHECK(ImGui::GetCurrentContext()->HoveredId != RowId(sun));

        Move(to);
        for (int frame = 0; frame < 40; ++frame)
            Frame(Draw);
        Release();
        CHECK(Step());

        CHECK(Children(lights) == Names{ "Sun", "Spot", "Camera" });
    }

    SECTION("A double click looks at it, and doesn't rename it")
    {
        const ImVec2 at = Row(sun);
        for (int click = 0; click < 2; ++click)
        {
            Press(at);
            Release();
        }

        CHECK(Focused == sun);
        CHECK(Session.GetSelected() == sun);
    }
}

TEST_CASE_METHOD(HierarchyRig, "An asset is dropped into the Hierarchy where the line is", "[inspector view][hierarchy]")
{
    const ConstEntity root = Session.GetScene().GetRoot();
    const ConstEntity floor = Make("Floor", AnyValue::Of(MeshRendererComponent{}));
    const ConstEntity camera = Make("Camera");

    // What the Assets panel drags, from a button in place of its tile
    AssetID dragged;
    const auto source = [&]
    {
        ImGui::SetCursorPos(ImVec2(8.0f, 500.0f));
        ImGui::Button("Asset", ImVec2(100.0f, 24.0f));
        ui::drag_drop::Source(asset_drag::kPayload, dragged, "asset");
        ImGui::SetCursorPos(ImVec2(8.0f, 8.0f));
        Hierarchy.Draw();
    };

    const ImVec2 first = Row(floor);
    const ImVec2 second = Row(camera);
    Draw = source;
    const ImVec2 asset(60.0f, 512.0f);

    SECTION("A mesh between two rows makes an entity there")
    {
        dragged = Id("model/model.obj");
        const Names before = Children(root);

        Drag(asset, ImVec2(first.x, first.y + 10.0f));
        CHECK(Step());

        Names expected = before;
        expected.insert(std::ranges::find(expected, "Camera"), "model");
        CHECK(Children(root) == expected);
        CHECK(Session.GetSelected().Get<NameComponent>().Name == "model");

        Session.Undo();
        CHECK(Children(root) == before);
    }

    SECTION("A material onto a row is given to it")
    {
        dragged = Id("mine.mat");

        Drag(asset, first);
        CHECK(Step());

        const auto& materials = floor.Get<MeshRendererComponent>().MaterialAssets;
        REQUIRE(materials.size() >= 1);
        CHECK(AssetID(materials[0]) == dragged);
    }

    SECTION("A material between rows, or onto what takes none, does nothing")
    {
        dragged = Id("mine.mat");

        Drag(asset, second);
        CHECK_FALSE(Step());

        Drag(asset, ImVec2(second.x, second.y + 100.0f));
        CHECK_FALSE(Step());
    }
}
