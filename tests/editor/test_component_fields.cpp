#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
#include <vector>

#include <imgui.h>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/types/type_builder.hpp>
#include <crimson/scene/project/project.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "crimson/editor/inspector/type_plugin.hpp"
#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/project_session.hpp"
#include "crimson/editor/recent_projects.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "theme_style.hpp"

#include "support/fake_gpu.hpp"
#include "support/imgui_context.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using namespace crimson::editor::ui;
using namespace crimson::editor;

TEST_CASE("Uniform scaling keeps the ratio of the axis that changed", "[component fields]")
{
    const glm::vec3 previous(1.0f, 2.0f, 4.0f);
    const glm::vec3 shape(1.0f);

    SECTION("Each axis sets the ratio for the others")
    {
        CHECK(ScaleUniformly(previous, glm::vec3(2.0f, 2.0f, 4.0f), shape) == glm::vec3(2.0f, 4.0f, 8.0f));
        CHECK(ScaleUniformly(previous, glm::vec3(1.0f, 1.0f, 4.0f), shape) == glm::vec3(0.5f, 1.0f, 2.0f));
        CHECK(ScaleUniformly(previous, glm::vec3(1.0f, 2.0f, 8.0f), shape) == glm::vec3(2.0f, 4.0f, 8.0f));
    }

    SECTION("An axis that was zero has no ratio, so the next one that changed is used")
    {
        const glm::vec3 flat(0.0f, 1.0f, 2.0f);
        CHECK(ScaleUniformly(flat, glm::vec3(5.0f, 3.0f, 2.0f), shape) == glm::vec3(0.0f, 3.0f, 6.0f));
        CHECK(ScaleUniformly(flat, glm::vec3(5.0f, 1.0f, 2.0f), shape) == glm::vec3(5.0f, 1.0f, 2.0f));
    }

    SECTION("Scaled to zero, it grows back with the proportions it had")
    {
        const glm::vec3 zero(0.0f);
        CHECK(ScaleUniformly(previous, glm::vec3(0.0f, 2.0f, 4.0f), shape) == zero);
        CHECK(ScaleUniformly(zero, glm::vec3(2.0f, 0.0f, 0.0f), previous) == glm::vec3(2.0f, 4.0f, 8.0f));
        CHECK(ScaleUniformly(zero, glm::vec3(0.0f, 0.0f, -2.0f), previous) == glm::vec3(-0.5f, -1.0f, -2.0f));
    }

    SECTION("Nothing changed")
    {
        CHECK(ScaleUniformly(previous, previous, shape) == previous);
    }
}

TEST_CASE("Icons are found by their Lucide name", "[component fields]")
{
    CHECK(icons::Named("sun") == icons::kDirectionalLight);
    CHECK(icons::Named("move-3d") == icons::kTransform);
    CHECK(icons::Named("box") == icons::kMesh);
    CHECK_FALSE(icons::Named("no-such-icon"));
    CHECK_FALSE(icons::Named(""));
}

namespace
{
    struct Settings
    {
        bool Flag = true;
        int32_t Count = 3;
        glm::vec3 Scale{ 1.0f };
        std::vector<MaterialID> Materials;
    };
}

namespace crimson
{
    template <>
    struct TypeDescription<Settings>
    {
        static constexpr std::string_view kId = "test.settings";
        static constexpr std::string_view kName = "Settings";

        static void Describe(TypeBuilder<Settings>& type)
        {
            type.Field("flag", "Flag", &Settings::Flag, {}, { .Tooltip = "Whether it is on" })
                .Field("count", "Count", &Settings::Count)
                .Field("scale", "Scale", &Settings::Scale, { .Uniform = true })
                .Field("materials", "Materials", &Settings::Materials, { .Entries = [](const Settings&, ConstAnyPtr)
                {
                    return std::vector<ListEntry<MaterialID>>{ { "First", {} }, { "Second", {} }, { "Third", {} } };
                } });
        }
    };
}

namespace
{
    // A project to draw fields in, and a frame of ImGui without a GPU
    struct DrawRig
    {
        crimson::tests::ImGuiContextGuard Imgui;
        crimson::tests::TempFolder Temp;
        Project Created = *Project::Create(Temp.Path(), "Game");
        RecentProjects Recents{ Temp.Path() / "recent.json" };
        ProjectSession Session{ Created, GetEngineResources(), Recents, [] { return false; } };
        crimson::tests::FakeGpuResourceManager Gpu;
        AssetThumbnails Thumbnails{ Session.GetAssets(), Gpu };
        TypePlugins Plugins = MakeTypePlugins();
        EditorContext Context{ .Session = Session, .Thumbnails = Thumbnails, .Plugins = Plugins };

        const std::vector<FieldInfo>& Fields = TypeOf<Settings>().Fields;
        Settings Target;

        DrawRig()
        {
            ImGui::GetIO().DisplaySize = ImVec2(400.0f, 300.0f);
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;

            // Text is drawn with the theme's fonts, which belong to the context they were made in
            ui::theme::Apply();
        }

        // One frame with every field drawn, which gives which of them changed
        std::vector<bool> Draw() { return Draw(MakeFieldWidgets(Context)); }

        std::vector<bool> Draw(const FieldWidgets& widgets)
        {
            std::vector<bool> changed;

            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

            if (ui::props::BeginTable("##Fields"))
            {
                for (const FieldInfo& field : Fields)
                {
                    changed.push_back(DrawField(field, MutAnyPtr(&Target), widgets));
                }

                ui::props::EndTable();
            }

            ImGui::End();
            ImGui::EndFrame();
            return changed;
        }
    };
}

TEST_CASE_METHOD(DrawRig, "A field with a tooltip draws like any other, and leaves its value alone", "[component fields]")
{
    CHECK(Fields[0].Tooltip == "Whether it is on");
    CHECK(Fields[1].Tooltip.empty());
    CHECK(Fields.size() == 4);

    // Hovering over the row is what shows the tooltip, and none of it changes anything
    ImGui::GetIO().AddMousePosEvent(20.0f, 15.0f);

    for (int frame = 0; frame < 3; ++frame)
    {
        const std::vector<bool> changed = Draw();

        REQUIRE(changed.size() == 4);
        CHECK(std::ranges::none_of(changed, [](bool edited) { return edited; }));
    }

    CHECK(Target.Flag);
    CHECK(Target.Count == 3);
}

TEST_CASE_METHOD(DrawRig, "A uniform scale draws its toggle, and leaves the scale alone until it is edited", "[component fields]")
{
    Target.Scale = glm::vec3(1.0f, 2.0f, 4.0f);

    // The toggle is the one the editor keeps for the window, which can only be read where it is drawn
    FieldWidgets widgets = MakeFieldWidgets(Context);
    std::vector<bool> toggles;
    const auto vec3 = widgets.Vec3;
    widgets.Vec3 = [&](std::string_view label, glm::vec3& value, const Vec3Hints& hints, const glm::vec3& reset)
    {
        toggles.push_back(ui::stored::GetBool("##Uniform"));
        return vec3(label, value, hints, reset);
    };

    for (int frame = 0; frame < 3; ++frame)
        Draw(widgets);

    CHECK(Target.Scale == glm::vec3(1.0f, 2.0f, 4.0f));

    // It starts off
    CHECK(toggles == std::vector<bool>{ false, false, false });
}

TEST_CASE_METHOD(DrawRig, "A list of assets shows an entry for each of its entries, whatever it holds", "[component fields]")
{
    FieldWidgets widgets = MakeFieldWidgets(Context);

    std::vector<size_t> entries;
    const auto entry = widgets.Entry;
    widgets.Entry = [&](size_t index, const std::function<bool()>& draw)
    {
        entries.push_back(index);
        return entry(index, draw);
    };

    Draw(widgets);

    CHECK(entries == std::vector<size_t>{ 0, 1, 2 });

    // Looking at it sized nothing but its own copy
    CHECK(Target.Materials.empty());
}
