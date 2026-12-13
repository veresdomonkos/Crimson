#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

#include <imgui.h>

#include <crimson/asset_manager/assets/material.hpp>
#include <crimson/asset_manager/assets/mesh.hpp>
#include <crimson/asset_manager/assets/scene.hpp>
#include <crimson/asset_manager/assets/shader.hpp>
#include <crimson/asset_manager/assets/texture.hpp>
#include <crimson/project/project.hpp>
#include <crimson/types/type_builder.hpp>

#include "crimson_editor/inspector/inspector_view.hpp"
#include "crimson_editor/inspector/type_plugin.hpp"
#include "crimson_editor/project_session.hpp"
#include "crimson_editor/recent_projects.hpp"
#include "crimson_editor/ui/editor_theme.hpp"

#include "theme_style.hpp"

#include "support/fake_gpu.hpp"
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

    // One pixel
    constexpr std::string_view kPicture(
        "BM\x3A\0\0\0\0\0\0\0\x36\0\0\0\x28\0\0\0\1\0\0\0\1\0\0\0\1\0\x18\0\0\0\0\0\4\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\xFF\0\0\0", 58);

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
        }
    };

    struct Rig : ProjectFiles
    {
        RecentProjects Recents{ Temp.Path() / "recent.json" };
        ProjectSession Session{ Created, Recents, [] { return false; } };
        crimson::tests::FakeGpuResourceManager Gpu;
        AssetThumbnails Thumbnails{ Session.GetAssets(), Gpu };
        TypePlugins Plugins = MakeTypePlugins();
        EditorContext Context{ .Session = Session, .Thumbnails = Thumbnails, .Plugins = Plugins };

        Rig()
        {
            ImGui::GetIO().DisplaySize = ImVec2(400.0f, 600.0f);
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
            ui::theme::Apply();

            Session.GetTypes().Register<Note>("Note", "Note").Asset({ ".note" }).Field("text", "Text", &Note::Text);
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
    REQUIRE(Plugins.For(*Session.GetTypes().Find<Note>()) == nullptr);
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
    const TypeRegistration& type = *Session.GetTypes().Find<Material>();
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

    InspectorDraw draw{ .Editor = Context, .Type = type, .Asset = &info, .Object = &material };
    const FieldInfo& shaderField = type.Fields[*type.FindField("shader")];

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
        Context.Picker.Open(1, AssetType::Of<Shader>(), {}, glm::vec2(0.0f));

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

    // A texture is shown as itself, with the GPU it has
    const AssetInfo& picture = *assets.Database().GetInfo(Id("picture.bmp"));
    CHECK(Plugins.Thumbnail(picture, Context));
    CHECK_FALSE(Plugins.Thumbnail(*assets.Database().GetInfo(Id("mine.mat")), Context));
}
