#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>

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
#include <crimson/types/type_builder.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "crimson/editor/inspector/inspector_view.hpp"
#include "crimson/editor/inspector/type_plugin.hpp"
#include "crimson/editor/project_session.hpp"
#include "crimson/editor/recent_projects.hpp"
#include "crimson/editor/ui/editor_theme.hpp"

#include "theme_style.hpp"

#include "support/fake_gpu.hpp"
#include "support/gltf_files.hpp"
#include "support/imgui_context.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using namespace crimson::editor;
using crimson::tests::TempFolder;

namespace
{
    // A kind of asset with no editor code of its own
    struct Note
    {
        std::string Text;

        bool operator==(const Note&) const = default;
    };

}

namespace crimson
{
    template <>
    struct TypeDescription<Note>
    {
        static constexpr std::string_view kId = "test.note";
        static constexpr std::string_view kName = "Note";

        static void Describe(TypeBuilder<Note>& type)
        {
            type.Facet<AssetBuilder<Note>>(std::vector<std::string>{ ".note" }).Field("text", "Text", &Note::Text);
        }
    };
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
            Temp.Write("Game/assets/mine.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl", "properties": { "Glow": 1.0 } })");
            Temp.Write("Game/assets/model/model.obj", "mtllib model.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl stone\nf 1 2 3\n");
            Temp.Write("Game/assets/model/model.mtl", "newmtl stone\nKd 1 0 0\n");
            Temp.Write("Game/assets/thing.note", R"({ "text": "hello" })");
            Temp.Write("Game/assets/models/a.glb", crimson::tests::gltf::Glb(crimson::tests::gltf::Triangle()));
        }
    };

    struct Rig : ProjectFiles
    {
        RecentProjects Recents{ Temp.Path() / "recent.json" };
        ProjectSession Session{ Created, GetEngineResources(), Recents, [] { return false; } };
        crimson::tests::FakeGpuResourceManager Gpu;
        AssetThumbnails Thumbnails{ Session.GetAssets(), Gpu };
        TypePlugins Plugins = MakeTypePlugins();
        EditorContext Context{ .Session = Session, .Thumbnails = Thumbnails, .Plugins = Plugins };

        Rig()
        {
            ImGui::GetIO().DisplaySize = ImVec2(400.0f, 600.0f);
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
            ui::theme::Apply();

            Session.GetTypes().Register<Note>();
            Session.GetAssets().SyncTypes();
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
            Session.GetAssets().Load(asset);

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

    // Drawing is looking, so nothing is unsaved until a setting is changed
    CHECK_FALSE(Session.GetAssets().IsUnsaved(picture));

    const TextureImporter changed{ .FlipY = true };
    Session.GetAssetEdits().Set(picture, &changed);
    CHECK(Session.GetAssets().IsUnsaved(picture));
}

TEST_CASE_METHOD(Rig, "A mesh's materials are only in its import settings", "[inspector view]")
{
    const AssetID mesh = Id("model/model.obj");
    CHECK(Titles(mesh) == std::vector<std::string>{ "Details", "Import Settings" });
    CHECK_FALSE(Session.GetAssets().IsUnsaved(mesh));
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

    CHECK_FALSE(Session.GetAssets().HasUnsaved());
}

TEST_CASE_METHOD(Rig, "A material takes the properties its shader lacks away once the picker is closed, and when it is left", "[inspector view]")
{
    const TypeInfo& type = TypeOf<Material>();
    const AssetInfo& info = *Session.GetAssets().Database().GetInfo(Id("mine.mat"));
    Session.GetAssets().Load(info.Id);

    const auto make = [&]
    {
        std::vector<std::unique_ptr<InspectorAddon>> addons = Plugins.MakeAddons(type);
        REQUIRE(addons.size() == 1);
        return std::move(addons.front());
    };

    Material material = Session.GetAssets().Get(Session.GetAssets().Database().As<Material>(info.Id));
    REQUIRE(material.Properties.contains("Glow"));

    InspectorDraw draw{ .Editor = Context, .Type = type, .Asset = &info, .Target = MutAnyPtr(&material) };
    const FieldInfo& shaderField = *type.FindField("shader");

    SECTION("When the picker is closed")
    {
        const auto addon = make();
        addon->FieldChanged(draw, shaderField);

        SectionList sections;
        addon->Sections(sections, draw);

        CHECK(draw.Changed);
        CHECK_FALSE(material.Properties.contains("Glow"));
    }

    SECTION("Not while it is open")
    {
        const auto addon = make();
        addon->FieldChanged(draw, shaderField);
        Context.Picker.Open(1, TypeOf<Shader>(), {}, glm::vec2(0.0f));

        SectionList sections;
        addon->Sections(sections, draw);

        CHECK_FALSE(draw.Changed);
        CHECK(material.Properties.contains("Glow"));
    }

    SECTION("When the view is left with it pending")
    {
        const auto addon = make();
        addon->FieldChanged(draw, shaderField);
        addon->Leave(draw);

        CHECK(draw.Changed);
        CHECK_FALSE(material.Properties.contains("Glow"));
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

    // A texture is shown as itself, with the GPU it has
    const AssetInfo& picture = *assets.Database().GetInfo(Id("picture.bmp"));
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
    Session.GetAssets().Load(note);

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
    Session.GetAssets().Load(mesh);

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
        REQUIRE(Session.GetAssets().FindStored(mesh));

        view.Leave();
        CHECK(left == 0);
    }
}

TEST_CASE_METHOD(Rig, "A scene dropped in the Scene view becomes an instance where it was dropped", "[inspector view]")
{
    Temp.Write("Game/assets/scenes/prop.scene", R"({ "version": 1, "entities": [ { "id": "00000000-0000-4000-8000-0000000000c1", "name": "Lid" } ] })");
    Session.GetAssets().Refresh();

    const AssetInfo& prop = *Session.GetAssets().Database().GetInfo(Id("scenes/prop.scene"));
    REQUIRE(Plugins.DropsInViewport(*prop.Type, Session.GetTypes()));

    Plugins.DropInViewport(prop, Context, glm::vec3(1.0f, 2.0f, 3.0f));

    const Entity entity = Session.GetSelected();
    REQUIRE(entity);
    REQUIRE(entity.HasComponent<SceneInstanceComponent>());
    CHECK(AssetID(entity.GetComponent<SceneInstanceComponent>().Scene) == prop.Id);
    CHECK(entity.GetComponent<TransformComponent>().Position == glm::vec3(1.0f, 2.0f, 3.0f));

    // One step, which takes it away again
    const EntityID id = entity.GetComponent<IdComponent>().Id;
    REQUIRE(Session.GetHistory().Commit());

    Session.Undo();
    CHECK_FALSE(Session.GetScene().FindEntity(id));
}

TEST_CASE_METHOD(Rig, "The name is drawn in the header with no section, and nothing changes until it is edited", "[inspector view]")
{
    const Entity entity = Session.GetScene().CreateEntity("Guard");
    REQUIRE(HeaderType(Session.GetTypes(), HeaderSlot::Title) == &TypeOf<NameComponent>());

    InspectorView view(Context, TypeOf<NameComponent>(), entity);

    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(380.0f, 580.0f));
    ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    view.DrawInHeader();
    ImGui::End();
    ImGui::EndFrame();

    CHECK(view.SectionTitles().empty());
    CHECK(entity.GetComponent<NameComponent>().Name == "Guard");
    CHECK_FALSE(entity.HasComponent<InactiveComponent>());
}
