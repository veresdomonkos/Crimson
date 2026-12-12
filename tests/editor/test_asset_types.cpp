#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>

#include <crimson/project/project.hpp>

#include "crimson_editor/panels/asset_field.hpp"
#include "crimson_editor/panels/asset_type_registry.hpp"
#include "crimson_editor/panels/asset_view.hpp"
#include "crimson_editor/panels/material_sections.hpp"
#include "crimson_editor/project_session.hpp"
#include "crimson_editor/recent_projects.hpp"
#include "crimson_editor/ui/icons.hpp"
#include "crimson_editor/ui/layout.hpp"
#include "theme_style.hpp"

#include "support/fake_gpu.hpp"
#include "support/imgui_context.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using namespace crimson::editor;

namespace
{
    // A 1 x 1 image, which is a texture that imports
    constexpr std::string_view kBitmap("BM\x3A\0\0\0\0\0\0\0\x36\0\0\0\x28\0\0\0\1\0\0\0\1\0\0\0\1\0\x18\0\0\0\0\0\4\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\xFF\0\0\0", 58);

    // A project with one of each kind of asset, and frames of ImGui without a GPU to draw their views in
    struct ViewRig
    {
        crimson::tests::ImGuiContextGuard Imgui;
        crimson::tests::TempFolder Temp;
        Project Created = *Project::Create(Temp.Path(), "Game");
        RecentProjects Recents{ Temp.Path() / "recent.json" };
        ProjectSession Session{ Created, Recents, [] { return false; } };
        crimson::tests::FakeGpuResourceManager Gpu;
        AssetThumbnails Thumbnails{ Session.GetAssets(), Gpu };
        EditorContext Context{ .Session = Session, .Thumbnails = Thumbnails };

        MaterialID FloorMaterial;
        AssetID OwnShader;
        AssetID Picture;
        AssetID MainScene;

        ViewRig()
        {
            ImGui::GetIO().DisplaySize = ImVec2(400.0f, 600.0f);
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;

            // Text is drawn with the theme's fonts, which belong to the context they were made in
            ui::theme::Apply();

            Temp.Write("Game/assets/textures/picture.bmp", kBitmap);
            Temp.Write("Game/assets/shaders/own.hlsl", "#include \"crimson/bindings.hlsli\"\n"
                "float4 VSMain(float3 position : POSITION) : SV_Position { return float4(position, 1.0); }\n"
                "float4 PSMain() : SV_Target { return float4(1.0, 1.0, 1.0, 1.0); }\n");
            Assets().Refresh();

            FloorMaterial = Assets().Create<Material>("materials/floor.mat", materials::New(Assets().Database()));
            OwnShader = Assets().Database().FindId("shaders/own.hlsl");
            Picture = Assets().Database().FindId("textures/picture.bmp");

            const SceneID scene = Session.GetSceneAsset();
            MainScene = scene;

            REQUIRE(FloorMaterial);
            REQUIRE(OwnShader);
            REQUIRE(Picture);
            REQUIRE(MainScene);
        }

        AssetManager& Assets() { return Session.GetAssets(); }

        [[nodiscard]] AssetID Find(const char* path) { return Assets().Database().FindId(path); }

        // One frame with what draw draws in a window
        template <typename Draw>
        void FrameOf(Draw&& draw)
        {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(400.0f, 600.0f));
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

            draw();

            ImGui::End();
            ImGui::EndFrame();
        }

        // One frame with the view drawn in a window
        void Frame(AssetView& view)
        {
            FrameOf([&] { view.Draw(Context); });
        }

        // Moves the mouse to the point and clicks there, a frame of draw for each step
        template <typename Draw>
        void ClickAt(ImVec2 point, Draw&& draw)
        {
            ImGuiIO& io = ImGui::GetIO();

            io.AddMousePosEvent(point.x, point.y);
            FrameOf(draw);

            io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
            FrameOf(draw);

            io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
            FrameOf(draw);
        }

        // The edits made since the last step, which is none if nothing was changed
        [[nodiscard]] size_t PendingEdits()
        {
            std::vector<std::unique_ptr<EditChange>> changes;
            Session.GetAssetEdits().Collect(changes);
            return changes.size();
        }
    };

    std::vector<std::string_view> TitlesOf(ViewRig& rig, AssetID id)
    {
        const std::unique_ptr<AssetView> view = rig.Context.AssetTypes.MakeView(rig.Assets().Database(), id);
        REQUIRE(view);
        return view->SectionTitles();
    }
}

TEST_CASE("Every kind of asset is registered with an icon and a color", "[asset types]")
{
    const AssetTypeRegistry& registry = EditorAssetTypes();

    int kinds = 0;
    const crimson::tests::TempFolder temp;
    AssetManager assets(temp.Path());

    assets.ForEachKind([&]<typename T>(std::type_identity<T>)
    {
        const EditorAssetType* type = registry.Find(AssetType::Of<T>());
        INFO(AssetType::Of<T>().Name());
        REQUIRE(type);
        CHECK(type->Icon);
        CHECK(type->MakeView);
        ++kinds;
    });

    CHECK(kinds == static_cast<int>(registry.Types().size()));

    // What isn't registered is a plain file
    CHECK(std::string_view(registry.IconOf(AssetType())) == std::string_view(ui::icons::kFile));
    CHECK(registry.Find(AssetType()) == nullptr);
    CHECK(std::string_view(registry.IconOf(AssetType::Of<Texture>())) == std::string_view(ui::icons::kTexture));
}

TEST_CASE_METHOD(ViewRig, "Material, scene and shader can be made, the others are imported", "[asset types]")
{
    std::vector<std::string> names;

    for (const EditorAssetType& type : EditorAssetTypes().Types())
    {
        if (!type.Create)
            continue;

        names.push_back(type.Create->Name);

        const std::string path = "made/New" + type.Create->Name + type.Create->Extension;
        const AssetID made = type.Create->Make(Assets(), path);

        INFO(path);
        REQUIRE(made);

        const AssetInfo* info = Assets().Database().GetInfo(made);
        REQUIRE(info);
        CHECK(info->Type == type.Type);
        CHECK(info->Path == path);
    }

    CHECK(names == std::vector<std::string>{ "Material", "Shader", "Scene" });
}

TEST_CASE_METHOD(ViewRig, "Each kind's view has the sections its traits and its registration give it", "[asset types]")
{
    using Titles = std::vector<std::string_view>;

    CHECK(TitlesOf(*this, FloorMaterial) == Titles{ "Material", "Properties", "Textures" });
    CHECK(TitlesOf(*this, OwnShader) == Titles{ "Properties", "Textures", "Import Settings" });
    CHECK(TitlesOf(*this, Picture) == Titles{ "Preview", "Import Settings" });
    CHECK(TitlesOf(*this, Find("engine/meshes/SM_Cube.obj")) == Titles{ "Details", "Import Settings" });

    // A scene is edited where it is open, so it has no fields to edit here
    CHECK(TitlesOf(*this, MainScene) == Titles{ "Scene" });
}

TEST_CASE_METHOD(ViewRig, "Drawing the view of an asset changes nothing", "[asset types]")
{
    const crimson::tests::LogCounter errors(LogLevel::Error, "");

    for (const AssetID id : { AssetID(FloorMaterial), OwnShader, Picture, MainScene, Find("engine/meshes/SM_Cube.obj"), Find("engine/materials/M_Default.mat") })
    {
        REQUIRE(id);
        INFO(Assets().Database().GetInfo(id)->Path);

        // What is selected is loaded, to be shown
        Assets().Load(id);

        const std::unique_ptr<AssetView> view = Context.AssetTypes.MakeView(Assets().Database(), id);
        REQUIRE(view);
        CHECK(view->Asset() == id);

        for (int frame = 0; frame < 3; ++frame)
            Frame(*view);

        view->Leave(Context);

        CHECK_FALSE(Assets().IsUnsaved(id));
        CHECK(PendingEdits() == 0);
    }

    CHECK(errors.Count() == 0);
}

namespace
{
    // A section that gives the material a property its shader doesn't have, once
    class AddsStrayProperty final : public AssetSection<Material>
    {
    public:
        [[nodiscard]] std::string_view Title() const override { return "Stray"; }

        bool Draw(AssetDraw<Material>& draw) override
        {
            if (m_done)
                return false;

            m_done = true;
            draw.Document->Properties["Stray"] = 1.0f;
            draw.Document->Settings.RenderMode = MaterialRenderMode::Transparent;
            return true;
        }
    private:
        bool m_done = false;
    };

    std::shared_ptr<AssetViewSpec<Material>> StraySpec()
    {
        auto spec = std::make_shared<AssetViewSpec<Material>>();
        spec->Sections.push_back([] { return std::make_unique<AddsStrayProperty>(); });
        spec->Constrain = [](Material& material, const AssetManager& assets) { return PruneToShader(material, assets); };
        return spec;
    }
}

TEST_CASE_METHOD(ViewRig, "An edit constrains the document right away when no picker is open", "[asset types]")
{
    Assets().Load(AssetID(FloorMaterial));
    TypedAssetView<Material> view(StraySpec(), FloorMaterial);

    Frame(view);

    // The property is dropped as it is set, as the material's shader doesn't have it, and the rest of the edit stays
    CHECK_FALSE(Assets().Find(FloorMaterial)->Properties.contains("Stray"));
    CHECK(Assets().Find(FloorMaterial)->Settings.RenderMode == MaterialRenderMode::Transparent);
}

TEST_CASE_METHOD(ViewRig, "An edit waits for the picker to close before it is constrained", "[asset types]")
{
    Assets().Load(AssetID(FloorMaterial));

    constexpr ui::WidgetId kOwner = 7;
    Context.Picker.Open(kOwner, AssetType::Of<Shader>(), {}, {});

    TypedAssetView<Material> view(StraySpec(), FloorMaterial);
    Frame(view);

    // Kept as it is while the picker is open, so Escape can put back everything the field had
    CHECK(Assets().Find(FloorMaterial)->Properties.contains("Stray"));

    SECTION("It is constrained on the next frame once the picker is closed")
    {
        Frame(view);
        CHECK(Assets().Find(FloorMaterial)->Properties.contains("Stray"));

        Context.Picker.Close();
        Frame(view);
        CHECK_FALSE(Assets().Find(FloorMaterial)->Properties.contains("Stray"));
    }

    SECTION("It is constrained when the asset is left, even with the picker open")
    {
        view.Leave(Context);
        CHECK_FALSE(Assets().Find(FloorMaterial)->Properties.contains("Stray"));
    }
}

TEST_CASE_METHOD(ViewRig, "A read-only asset field shows its asset when clicked, as an editable one does", "[asset types]")
{
    ImVec2 field{};

    AssetID shown;
    Context.ShowAsset = [&](AssetID asset) { shown = asset; };

    SECTION("A companion's")
    {
        const auto draw = [&]
        {
            ReadOnlyAssetField("##Asset", Context, AssetType::Of<Texture>(), Picture);
            field = ImGui::GetItemRectMin();
        };

        FrameOf(draw);
        ClickAt(ImVec2(field.x + 4.0f, field.y + 4.0f), draw);

        CHECK(shown == Picture);
    }

    SECTION("One in a Disabled scope, which still can't be changed")
    {
        AssetID current = Picture;
        bool changed = false;

        const auto draw = [&]
        {
            const ui::Disabled disabled(true);
            changed = AssetField("##Asset", Context, AssetType::Of<Texture>(), current) || changed;
            field = ImGui::GetItemRectMin();
        };

        FrameOf(draw);
        ClickAt(ImVec2(field.x + 4.0f, field.y + 4.0f), draw);

        CHECK(shown == Picture);
        CHECK_FALSE(changed);
        CHECK(current == Picture);
    }
}
