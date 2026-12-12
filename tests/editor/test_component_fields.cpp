#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include <crimson/asset_manager/field_builder.hpp>
#include <crimson/project/project.hpp>

#include "crimson_editor/panels/component_fields.hpp"
#include "crimson_editor/project_session.hpp"
#include "crimson_editor/recent_projects.hpp"
#include "crimson_editor/ui/icons.hpp"
#include "crimson_editor/ui/property_fields.hpp"
#include "crimson_editor/ui/layout.hpp"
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

    // A project to draw fields in, and a frame of ImGui without a GPU
    struct DrawRig
    {
        crimson::tests::ImGuiContextGuard Imgui;
        crimson::tests::TempFolder Temp;
        Project Created = *Project::Create(Temp.Path(), "Game");
        RecentProjects Recents{ Temp.Path() / "recent.json" };
        ProjectSession Session{ Created, Recents, [] { return false; } };
        crimson::tests::FakeGpuResourceManager Gpu;
        AssetThumbnails Thumbnails{ Session.GetAssets(), Gpu };
        EditorContext Context{ .Session = Session, .Thumbnails = Thumbnails };

        std::vector<FieldInfo> Fields;
        Settings Target;

        DrawRig()
        {
            ImGui::GetIO().DisplaySize = ImVec2(400.0f, 300.0f);
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;

            // Text is drawn with the theme's fonts, which belong to the context they were made in
            ui::theme::Apply();

            FieldBuilder<Settings> builder(Fields);
            builder.Field("flag", "Flag", &Settings::Flag, {}, { .Tooltip = "Whether it is on" })
                .Field("count", "Count", &Settings::Count)
                .Field("scale", "Scale", &Settings::Scale, { .Uniform = true })
                .Field("materials", "Materials", &Settings::Materials, { .Entries = [](const Settings&, const AssetManager&)
                {
                    return std::vector<ListEntry<MaterialID>>{ { "First", {} }, { "Second", {} }, { "Third", {} } };
                } });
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
                    changed.push_back(DrawField(field, &Target, widgets));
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

    // The header is told the list's name and size, and the entries are drawn under it
    std::vector<std::string> lists;
    const auto list = widgets.List;
    widgets.List = [&](std::string_view label, size_t count, const std::function<bool()>& drawEntries)
    {
        lists.push_back(std::string(label) + " " + std::to_string(count));
        CHECK(entries.empty());
        return list(label, count, drawEntries);
    };

    Draw(widgets);

    CHECK(lists == std::vector<std::string>{ "Materials 3" });
    CHECK(entries == std::vector<size_t>{ 0, 1, 2 });

    // Looking at it sized nothing but its own copy
    CHECK(Target.Materials.empty());
}

TEST_CASE_METHOD(DrawRig, "A list that is folded draws no entries and changes nothing", "[component fields]")
{
    FieldWidgets widgets = MakeFieldWidgets(Context);

    std::vector<size_t> entries;
    widgets.Entry = [&](size_t index, const std::function<bool()>& draw)
    {
        entries.push_back(index);
        return draw();
    };

    // Whatever an entry would do, nothing is asked of it while the list is folded
    widgets.Asset = [](std::string_view, AssetID&, AssetType, AssetID, AssetID, bool) { return true; };
    widgets.List = [](std::string_view, size_t, const std::function<bool()>&) { return false; };

    const std::vector<bool> changed = Draw(widgets);

    REQUIRE(changed.size() == 4);
    CHECK_FALSE(changed[3]);
    CHECK(entries.empty());
    CHECK(Target.Materials.empty());
}

TEST_CASE_METHOD(DrawRig, "A list's header folds it, and its entries come back when it opens again", "[component fields]")
{
    FieldWidgets widgets = MakeFieldWidgets(Context);

    int drawn = 0;
    const auto entry = widgets.Entry;
    widgets.Entry = [&](size_t index, const std::function<bool()>& draw)
    {
        ++drawn;
        return entry(index, draw);
    };

    Draw(widgets);
    CHECK(drawn == 3);

    // The state is the tree node's, found by its id in the table the list is in
    ImGuiStorage* storage = nullptr;
    ImGuiID node = 0;
    const auto find = widgets.List;
    widgets.List = [&](std::string_view label, size_t count, const std::function<bool()>& drawEntries)
    {
        const bool changed = find(label, count, drawEntries);
        storage = ImGui::GetStateStorage();
        node = ImGui::GetCurrentWindow()->GetID(std::string(label).c_str());
        return changed;
    };

    drawn = 0;
    Draw(widgets);
    REQUIRE(node != 0);
    CHECK(drawn == 3);

    storage->SetInt(node, 0);

    drawn = 0;
    Draw(widgets);
    CHECK(drawn == 0);

    storage->SetInt(node, 1);

    drawn = 0;
    Draw(widgets);
    CHECK(drawn == 3);
}
