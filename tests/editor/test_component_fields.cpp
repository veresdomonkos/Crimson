#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/renderer/light.hpp>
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
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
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
    // One member of every value type
    struct Settings
    {
        bool Flag = true;
        int32_t Count = 3;
        float Amount = 0.25f;
        glm::vec3 Scale{ 1.0f };
        std::string Title = "hello";
        crimson::Color Tint{ glm::vec3(0.0f) };
        LightType Kind = LightType::Point;
        TextureID Image;
        std::vector<MaterialID> Materials;
        EntityID Owner;
        std::map<std::string, TextureID> Textures;
        std::map<std::string, glm::vec4> Values;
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
            type.Facet<ComponentBuilder<Settings>>()
                .Field("flag", "Flag", &Settings::Flag).Tooltip("Whether it is on")
                .Field("count", "Count", &Settings::Count)
                .Field("amount", "Amount", &Settings::Amount).VisibleIf([](const Settings& settings) { return settings.Flag; })
                .Field("scale", "Scale", &Settings::Scale, { .Uniform = true })
                .Field("title", "Title", &Settings::Title)
                .Field("tint", "Tint", &Settings::Tint)
                .Field("kind", "Kind", &Settings::Kind)
                .Field("image", "Image", &Settings::Image)
                .Field("materials", "Materials", &Settings::Materials)
                .Field("owner", "Owner", &Settings::Owner)
                .Field("textures", "Textures", &Settings::Textures)
                .Field("values", "Values", &Settings::Values);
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

        DrawRig()
        {
            ImGui::GetIO().DisplaySize = ImVec2(400.0f, 900.0f);
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;

            // Text is drawn with the theme's fonts, which belong to the context they were made in
            ui::theme::Apply();
        }

        // Made after the files are there, for the asset manager to find them
        void Open()
        {
            Session.emplace(Created, GetEngineResources(), Recents, [] { return false; });
            Thumbnails.emplace(Session->GetAssets(), Gpu);
            Context.emplace(EditorContext{ .Session = *Session, .Thumbnails = *Thumbnails, .Plugins = Plugins });
        }

        RecentProjects Recents{ Temp.Path() / "recent.json" };
        std::optional<ProjectSession> Session;
        crimson::tests::FakeGpuResourceManager Gpu;
        std::optional<AssetThumbnails> Thumbnails;
        TypePlugins Plugins = MakeTypePlugins();
        std::optional<EditorContext> Context;

        Settings Target;

        // Of the frame drawn last: which fields changed, where the table of rows is and where its values end
        std::vector<bool> Changed;
        ImRect Table;
        float ValueRight = 0.0f;

        // One frame with the fields of the object drawn, which gives the text that was drawn
        std::string Draw(std::span<const FieldInfo> fields, MutAnyPtr target)
        {
            const AnyValue defaults = AnyValue::New(*target.Type());

            return Frame([&]
            {
                for (const FieldInfo& field : fields)
                    Changed.push_back(DrawField(*Context, field, target, defaults.View()));
            });
        }

        std::string Frame(const std::function<void()>& drawRows)
        {
            std::string text;
            Changed.clear();

            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
            ImGui::SetNextWindowSize(ImVec2(380.0f, 880.0f));
            ImGui::Begin("Rig", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
            ImGui::LogToBuffer();

            if (ui::props::BeginTable("##Fields"))
            {
                drawRows();

                ValueRight = ImGui::GetCurrentTable()->Columns[1].WorkMaxX;
                ui::props::EndTable();
                Table = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            }

            text = ImGui::GetCurrentContext()->LogBuffer.c_str();
            ImGui::LogFinish();
            ImGui::End();
            ImGui::EndFrame();
            return text;
        }

        // Clicks at the point, and says whether a field changed on any of its frames
        bool Click(const ImVec2& at, const std::function<void()>& draw)
        {
            bool changed = false;

            const auto frame = [&]
            {
                draw();
                changed = changed || std::ranges::contains(Changed, true);
            };

            ImGui::GetIO().AddMousePosEvent(at.x, at.y);
            frame();
            ImGui::GetIO().AddMouseButtonEvent(0, true);
            frame();
            ImGui::GetIO().AddMouseButtonEvent(0, false);
            frame();
            return changed;
        }

        // Picks the asset in the last row of a list, which has its space under it
        bool PickInLastEntry(AssetID asset, const std::function<void()>& draw)
        {
            draw();
            draw();

            const float height = ImGui::GetFrameHeight();
            const float padding = ImGui::GetStyle().CellPadding.y;

            Click(ImVec2(ValueRight - height * 0.5f, Table.Max.y - padding * 3.0f - height * 0.5f), draw);
            REQUIRE(Context->Picker.IsOpen());
            Context->Picker.Choose(asset);

            draw();
            return std::ranges::contains(Changed, true);
        }
    };

    std::span<const FieldInfo> Only(const TypeInfo& type, std::string_view key)
    {
        const FieldInfo* field = type.FindField(key);
        REQUIRE(field);
        return { field, 1 };
    }
}

TEST_CASE_METHOD(DrawRig, "Each value is drawn with the widget of its type, and a map with a row for each of its entries", "[component fields]")
{
    Open();
    Target.Materials.resize(2);
    Target.Textures = { { "ColorMap", {} } };
    Target.Values = { { "Edge", glm::vec4(7.0f) }, { "Glow", glm::vec4(0.0f) } };
    Draw(TypeOf<Settings>().Fields, &Target);
    const std::string text = Draw(TypeOf<Settings>().Fields, &Target);

    CHECK(std::ranges::none_of(Changed, [](bool edited) { return edited; }));

    // In the order they are declared in, each label with what its widget shows
    size_t at = 0;
    for (const std::string_view part : { "Flag", "Count", "3", "Amount", "Scale", "Uniform Scale", "Title", "hello", "Tint",
                                         "Kind", "Point", "Image", "Materials", "Materials 0", "Materials 1", "Owner", "None",
                                         "Textures", "ColorMap", "Values", "Edge", "7", "Glow" })
    {
        INFO(part << " in:\n" << text);
        at = text.find(part, at);
        REQUIRE(at != std::string::npos);
    }
}

TEST_CASE_METHOD(DrawRig, "A field that means nothing with the other values isn't drawn", "[component fields]")
{
    Open();
    Target.Flag = false;

    const std::string text = Draw(TypeOf<Settings>().Fields, &Target);

    CHECK(text.find("Count") != std::string::npos);
    CHECK(text.find("Amount") == std::string::npos);
}

TEST_CASE_METHOD(DrawRig, "A field with a tooltip draws like any other, and leaves its value alone", "[component fields]")
{
    Open();

    // Hovering over the row is what shows the tooltip, and none of it changes anything
    ImGui::GetIO().AddMousePosEvent(20.0f, 15.0f);

    for (int frame = 0; frame < 3; ++frame)
    {
        Draw(TypeOf<Settings>().Fields, &Target);
        CHECK(std::ranges::none_of(Changed, [](bool edited) { return edited; }));
    }

    CHECK(Target.Flag);
    CHECK(Target.Count == 3);
}

TEST_CASE_METHOD(DrawRig, "An enum is drawn at its value, and a new choice sets it", "[component fields]")
{
    Open();
    const std::span<const FieldInfo> kind = Only(TypeOf<Settings>(), "kind");

    const auto draw = [&] { Draw(kind, &Target); };
    draw();
    draw();

    const ImVec2 combo(ValueRight - ImGui::GetFrameHeight() * 0.5f, Table.GetCenter().y);
    CHECK_FALSE(Click(combo, draw));
    CHECK(Target.Kind == LightType::Point);

    // The third of the choices in the list that opened under it
    const float row = ImGui::GetFontSize() + ImGui::GetStyle().ItemSpacing.y;
    const float first = Table.Min.y + ImGui::GetStyle().CellPadding.y + ImGui::GetFrameHeight() + ImGui::GetStyle().WindowPadding.y;
    CHECK(Click(ImVec2(combo.x - ImGui::GetFontSize() * 3.0f, first + row * 2.5f), draw));
    CHECK(Target.Kind == LightType::Spot);
}

TEST_CASE_METHOD(DrawRig, "A pick in a row of a list sets its element", "[component fields]")
{
    Open();
    Target.Materials.resize(3);
    const std::span<const FieldInfo> materials = Only(TypeOf<Settings>(), "materials");
    const MaterialID material = Session->GetAssets().Database().Find<Material>("engine/materials/M_Default.mat");

    CHECK(PickInLastEntry(material, [&] { Draw(materials, &Target); }));
    CHECK(Target.Materials == std::vector<MaterialID>{ {}, {}, material });
}

TEST_CASE_METHOD(DrawRig, "A uniform scale draws its toggle, and leaves the scale alone until it is edited", "[component fields]")
{
    Open();
    Target.Scale = glm::vec3(1.0f, 2.0f, 4.0f);

    for (int frame = 0; frame < 3; ++frame)
        CHECK(Draw(Only(TypeOf<Settings>(), "scale"), &Target).find("Uniform Scale") != std::string::npos);

    CHECK(Target.Scale == glm::vec3(1.0f, 2.0f, 4.0f));
}
