#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <charconv>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include <glm/gtc/quaternion.hpp>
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
#include <crimson/reflection/type_builder.hpp>
#include <crimson/scene/project/project.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "crimson/editor/inspector/type_plugin.hpp"
#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/project_session.hpp"
#include "crimson/editor/recent_projects.hpp"
#include "crimson/editor/rotation_angles.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "drawn_rows.hpp"
#include "theme_style.hpp"

#include "support/fake_gpu.hpp"
#include "support/fake_window.hpp"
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
        glm::quat Turn{ 1.0f, 0.0f, 0.0f, 0.0f };
        std::string Title = "hello";
        crimson::Color Tint{ glm::vec3(0.0f) };
        LightType Kind = LightType::Point;
        TextureID Image;
        std::vector<MaterialID> Materials;
        EntityID Owner;
        std::map<std::string, TextureID> Textures;
        std::map<std::string, glm::vec4> Values;
        InputButton Fire;
        CollisionLayerID Layer = default_layers::kDefault;
    };

    void Describe(ComponentBuilder<Settings>& settings)
    {
        settings.Named("test.settings", "Settings")
            .Export("flag", &Settings::Flag).Tooltip("Whether it is on")
            .Export("count", &Settings::Count)
            .Export("amount", &Settings::Amount).VisibleIf([](const Settings& settings) { return settings.Flag; })
            .Export("scale", &Settings::Scale).Uniform()
            .Export("turn", &Settings::Turn).Speed(0.5f)
            .Export("title", &Settings::Title)
            .Export("tint", &Settings::Tint)
            .Export("kind", &Settings::Kind)
            .Export("image", &Settings::Image)
            .Export("materials", &Settings::Materials)
            .Export("owner", &Settings::Owner)
            .Export("textures", &Settings::Textures)
            .Export("values", &Settings::Values)
            .Export("fire", &Settings::Fire)
            .Export("layer", &Settings::Layer);
    }

    // Two rotations beside each other
    struct Joint
    {
        glm::quat First;
        glm::quat Second;
    };

    void Describe(ComponentBuilder<Joint>& joint)
    {
        joint.Named("test.joint", "Joint").Export("first", &Joint::First).Export("second", &Joint::Second);
    }

    // The numbers in the text that was drawn, in order
    std::vector<float> NumbersIn(const std::string& text)
    {
        std::vector<float> numbers;
        std::istringstream stream(text);

        for (std::string word; stream >> word;)
        {
            float number = 0.0f;
            const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), number);

            if (error == std::errc() && end == word.data() + word.size())
                numbers.push_back(number);
        }

        return numbers;
    }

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
            Session.emplace(Created, GetEngineResources(), Recents, Screen, [] { return false; });
            Thumbnails.emplace(Session->GetAssets(), Gpu);
            Context.emplace(EditorContext{ .Session = *Session, .Thumbnails = *Thumbnails, .Plugins = Plugins });
        }

        RecentProjects Recents{ Temp.Path() / "recent.json" };
        crimson::tests::FakeWindow Screen;
        std::optional<ProjectSession> Session;
        crimson::tests::FakeGpuResourceManager Gpu;
        std::optional<AssetThumbnails> Thumbnails;
        TypePlugins Plugins = MakeTypePlugins();
        std::optional<EditorContext> Context;

        Settings Target;

        // Of the frame drawn last: which fields changed, where the rows are and where their values start and end
        std::vector<bool> Changed;
        ImRect Table;
        float ValueLeft = 0.0f;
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

            if (ui::props::BeginRows("##Fields"))
            {
                drawRows();

                ui::props::EndRows();

                const std::span<const ui::props::DrawnRow> rows = ui::props::DrawnRows();
                if (!rows.empty())
                {
                    ValueLeft = rows.front().Value.Min.x;
                    ValueRight = rows.front().Value.Max.x;
                    Table = ImRect(ImVec2(rows.front().Value.Min.x, rows.front().Value.Min.y), rows.back().Value.Max);
                }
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

        // The middle of an axis's field, in a table where each row has one for each axis
        [[nodiscard]] ImVec2 AxisField(int axis, int row = 0, int rows = 1) const
        {
            return ImVec2(ValueLeft + (ValueRight - ValueLeft) * (static_cast<float>(axis) + 0.5f) / 3.0f,
                          Table.Min.y + Table.GetHeight() * (static_cast<float>(row) + 0.5f) / static_cast<float>(rows));
        }

        // Types the number in the field at the point
        void Type(const ImVec2& at, const char* number, const std::function<void()>& draw)
        {
            // Ctrl and a click make it take text
            ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
            Click(at, draw);
            ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
            draw();

            ImGui::GetIO().AddInputCharactersUTF8(number);
            draw();
            ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
            draw();
            ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
            draw();
            draw();
        }

        // Picks the asset in the last entry of a list, whose x is right of its field
        bool PickInLastEntry(AssetID asset, const std::function<void()>& draw)
        {
            draw();
            draw();

            const ImRect last = ui::props::DrawnRows().back().Value;
            constexpr float kRemoveColumn = 26.0f;
            Click(ImVec2(last.Max.x - kRemoveColumn - ImGui::GetFrameHeight() * 0.5f, last.GetCenter().y), draw);
            REQUIRE(Context->Picker.IsOpen());
            Context->Picker.Choose(AssetID(asset));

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
    for (const std::string_view part : { "Flag", "Count", "3", "Amount", "Scale", "Uniform Scale", "Turn", "0", "Title", "hello", "Tint",
                                         "Kind", "Point", "Image", "Materials", "2", "0", "None", "1", "None", "Owner",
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

    // The third of the three choices in the list that opened, which has its size from the second frame on
    draw();
    draw();
    REQUIRE(ImGui::GetCurrentContext()->OpenPopupStack.Size == 1);
    const ImGuiWindow* list = ImGui::GetCurrentContext()->OpenPopupStack.back().Window;
    const float third = list->DC.CursorStartPos.y + list->ContentSize.y * 5.0f / 6.0f;
    CHECK(Click(ImVec2(list->Rect().GetCenter().x, third), draw));
    CHECK(Target.Kind == LightType::Spot);
}

TEST_CASE_METHOD(DrawRig, "An action field offers the actions of its kind, and keeps its action when that is renamed or gone", "[component fields]")
{
    Open();
    const std::span<const FieldInfo> fire = Only(TypeOf<Settings>(), "fire");
    std::string text;
    const auto draw = [&] { text = Draw(fire, &Target); };
    draw();
    draw();
    CHECK(text.contains("None"));

    // The second in the list under it: None, Jump and Grab, as Move and Look are of other kinds
    const ImVec2 combo(ValueRight - ImGui::GetFrameHeight() * 0.5f, Table.GetCenter().y);
    Click(combo, draw);
    const float row = ImGui::GetFontSize() + ImGui::GetStyle().ItemSpacing.y;
    // The first line of the list that opens under the field
    const float first = Table.Max.y + ImGui::GetStyle().WindowPadding.y;
    CHECK(Click(ImVec2(combo.x - ImGui::GetFontSize() * 3.0f, first + row * 1.5f), draw));
    CHECK(Target.Fire == default_actions::kJump);

    draw();
    CHECK(text.contains("Gameplay / Jump"));

    ProjectSettings settings = Session->GetProjectSettings();
    settings.Input->Maps[0].Actions[2].Name = "Hop";
    Session->SetProjectSettings(settings);
    draw();
    CHECK(text.contains("Gameplay / Hop"));

    settings.Input->Maps[0].Actions.clear();
    Session->SetProjectSettings(settings);
    draw();
    CHECK(text.contains("Missing action"));
    CHECK(Target.Fire == default_actions::kJump);
}

TEST_CASE_METHOD(DrawRig, "A layer field offers the layers, and keeps its layer when that is renamed or gone", "[component fields]")
{
    Open();
    const std::span<const FieldInfo> layer = Only(TypeOf<Settings>(), "layer");
    std::string text;
    const auto draw = [&] { text = Draw(layer, &Target); };
    draw();
    draw();
    CHECK(text.contains("Default"));

    // The second of Default and Player, as a collider is always in one
    const ImVec2 combo(ValueRight - ImGui::GetFrameHeight() * 0.5f, Table.GetCenter().y);
    Click(combo, draw);
    const float row = ImGui::GetFontSize() + ImGui::GetStyle().ItemSpacing.y;
    // The first line of the list that opens under the field
    const float first = Table.Max.y + ImGui::GetStyle().WindowPadding.y;
    CHECK(Click(ImVec2(combo.x - ImGui::GetFontSize() * 3.0f, first + row * 1.5f), draw));
    CHECK(Target.Layer == default_layers::kPlayer);

    ProjectSettings settings = Session->GetProjectSettings();
    settings.Physics->Layers[1].Name = "Hero";
    Session->SetProjectSettings(settings);
    draw();
    CHECK(text.contains("Hero"));

    physics_settings::Remove(*settings.Physics, default_layers::kPlayer);
    Session->SetProjectSettings(settings);
    draw();
    CHECK(text.contains("Missing layer"));
    CHECK(Target.Layer == default_layers::kPlayer);
}

TEST_CASE_METHOD(DrawRig, "An action that was picked for a component is undone", "[component fields]")
{
    Open();
    SceneEditor& editor = Session->GetSceneEditor();
    const ConstEntity entity = editor.Create("Player", Session->GetTop());
    editor.Put(entity, AnyValue::Of(Settings{}));
    Session->Update(0.0f);

    editor.Edit<Settings>(entity, [](Settings& target) { target.Fire = default_actions::kGrab; });
    Session->Update(0.0f);
    CHECK(entity.Get<Settings>().Fire == default_actions::kGrab);

    Session->Undo();
    CHECK_FALSE(entity.Get<Settings>().Fire);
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

TEST_CASE_METHOD(DrawRig, "A rotation is drawn as its angles, and drawing it changes nothing", "[component fields]")
{
    Open();
    const glm::quat turn = rotation_angles::FromDegrees({ 30.0f, 90.0f, 0.0f });
    Target.Turn = turn;

    const std::string text = Draw(Only(TypeOf<Settings>(), "turn"), &Target);
    INFO(text);
    CHECK(NumbersIn(text) == std::vector{ 30.0f, 90.0f, 0.0f });

    CHECK_FALSE(std::ranges::contains(Changed, true));
    CHECK(Target.Turn == turn);
}

TEST_CASE_METHOD(DrawRig, "A typed angle stays as it was typed, until the rotation is another", "[component fields]")
{
    Open();
    const std::span<const FieldInfo> turn = Only(TypeOf<Settings>(), "turn");

    std::string text;
    const auto draw = [&] { text = Draw(turn, &Target); };
    draw();
    draw();

    Type(AxisField(0), "270", draw);
    CHECK(NumbersIn(text) == std::vector{ 270.0f, 0.0f, 0.0f });
    CHECK(Target.Turn == rotation_angles::FromDegrees({ 270.0f, 0.0f, 0.0f }));

    Target.Turn = rotation_angles::FromDegrees({ 0.0f, 45.0f, 0.0f });
    draw();
    CHECK(NumbersIn(text) == std::vector{ 0.0f, 45.0f, 0.0f });

    // The same turn as none, and an undo back to none still shows
    Target.Turn = glm::identity<glm::quat>();
    draw();
    Type(AxisField(0), "360", draw);
    CHECK(NumbersIn(text) == std::vector{ 360.0f, 0.0f, 0.0f });
    Target.Turn = glm::identity<glm::quat>();
    draw();
    CHECK(NumbersIn(text) == std::vector{ 0.0f, 0.0f, 0.0f });

    Type(AxisField(0), "-0.0001", draw);
    INFO(text);
    CHECK_FALSE(text.contains("-0"));
}

TEST_CASE_METHOD(DrawRig, "Two rotations of a component each keep what was typed", "[component fields]")
{
    Open();
    Joint joint;

    std::string text;
    const auto draw = [&] { text = Draw(TypeOf<Joint>().Fields, &joint); };
    draw();
    draw();

    Type(AxisField(0, 0, 2), "270", draw);
    Type(AxisField(2, 1, 2), "400", draw);

    CHECK(NumbersIn(text) == std::vector{ 270.0f, 0.0f, 0.0f, 0.0f, 0.0f, 400.0f });

    // What was typed in the one isn't shown for the other
    joint.Second = joint.First;
    draw();
    CHECK(NumbersIn(text) == std::vector{ 270.0f, 0.0f, 0.0f, -90.0f, 0.0f, 0.0f });
}

TEST_CASE_METHOD(DrawRig, "Dragging Y goes on past the point where other angles of the rotation are smaller", "[component fields]")
{
    Open();
    const std::span<const FieldInfo> turn = Only(TypeOf<Settings>(), "turn");
    Target.Turn = rotation_angles::FromDegrees({ 80.0f, 85.0f, 80.0f });

    std::string text;
    const auto draw = [&] { text = Draw(turn, &Target); };
    draw();
    draw();

    ImVec2 mouse = AxisField(1);
    ImGui::GetIO().AddMousePosEvent(mouse.x, mouse.y);
    draw();
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    draw();

    float y = 85.0f;

    for (int frame = 0; frame < 20; ++frame)
    {
        mouse.x += 5.0f;
        ImGui::GetIO().AddMousePosEvent(mouse.x, mouse.y);
        draw();

        INFO("frame " << frame << ": " << text);
        const std::vector<float> shown = NumbersIn(text);
        REQUIRE(shown.size() == 3);
        CHECK(shown[0] == 80.0f);
        CHECK(shown[1] >= y);
        CHECK(shown[2] == 80.0f);
        y = shown[1];
    }

    ImGui::GetIO().AddMouseButtonEvent(0, false);
    draw();

    // The rotation alone would show the others by now
    CHECK(y > 115.0f);
    CHECK(rotation_angles::ToDegrees(Target.Turn).y < 70.0f);
}
