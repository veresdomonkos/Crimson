#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include <crimson/assets/material.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/editor/panels/asset_field.hpp>
#include <crimson/editor/panels/asset_picker.hpp>
#include <crimson/editor/panels/picker_window.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "theme_style.hpp"

#include "support/imgui_context.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::editor::AssetFieldText;
using crimson::editor::PickerEntry;
using crimson::editor::PickerKey;
using crimson::editor::PickerWindow;
using crimson::tests::TempFolder;

namespace asset_picker = crimson::editor::asset_picker;
namespace picker_entries = crimson::editor::picker_entries;

static std::vector<const AssetInfo*> Pointers(const std::vector<AssetInfo>& assets)
{
    std::vector<const AssetInfo*> pointers;
    for (const AssetInfo& info : assets)
        pointers.push_back(&info);

    return pointers;
}

static std::vector<std::string> NamesOf(const std::vector<PickerEntry>& entries)
{
    std::vector<std::string> names;
    for (const PickerEntry& entry : entries)
        names.push_back(entry.Name);

    return names;
}

static AssetInfo MaterialInfo(const char* path, bool engine = false)
{
    return AssetInfo{ .Id = AssetID::Generate(), .Type = &TypeOf<Material>(), .Path = path, .ReadOnly = engine };
}

TEST_CASE("The picker lists None first, then the project's assets, then the engine's", "[picker window]")
{
    const std::vector<AssetInfo> assets = {
        MaterialInfo("materials/wood.mat"),
        MaterialInfo("engine/materials/M_Default.mat", true),
        MaterialInfo("Brick.mat"),
        MaterialInfo("engine/materials/internal/M_Sky.mat", true),
        MaterialInfo("materials/alpha.mat"),
    };

    const TypeRegistry types;
    const std::vector<const AssetInfo*> pointers = Pointers(assets);
    const std::vector<PickerEntry> entries = asset_picker::Entries(types, pointers);

    REQUIRE(entries.size() == 5);
    CHECK(entries[0].Key == PickerKey(AssetID{}));
    CHECK(entries[0].Name == "None");

    CHECK(NamesOf(entries) == std::vector<std::string>{ "None", "alpha.mat", "Brick.mat", "wood.mat", "M_Default.mat" });

    CHECK(entries[3].Context.empty());
    CHECK(entries[4].Context == "Engine");
    CHECK(entries[4].Tooltip == "engine/materials/M_Default.mat");
}

static AssetInfo SubMaterialInfo(AssetID source, const char* sourcePath, const char* name)
{
    return AssetInfo{ .Id = AssetID::FromName(source, name), .Type = &TypeOf<Material>(), .Path = std::string(sourcePath) + "#" + name, .Source = source, .SubName = name };
}

TEST_CASE("A sub-asset is listed by its own name, with its model's file name beside it", "[picker window]")
{
    const AssetID car = AssetID::Generate();
    const AssetID boat = AssetID::Generate();

    const std::vector<AssetInfo> assets = {
        SubMaterialInfo(car, "models/car.glb", "Paint"),
        SubMaterialInfo(boat, "models/boat.glb", "Paint"),
        MaterialInfo("materials/wood.mat"),
    };

    const TypeRegistry types;
    const std::vector<PickerEntry> entries = asset_picker::Entries(types, Pointers(assets));

    // Same names keep to the order of their sources
    CHECK(NamesOf(entries) == std::vector<std::string>{ "None", "Paint", "Paint", "wood.mat" });
    CHECK(entries[1].Context == "boat.glb");
    CHECK(entries[2].Context == "car.glb");
    CHECK(entries[3].Context.empty());

    // Hovering names the sub-asset, with the model's file after it
    CHECK(entries[2].Tooltip == "Paint (models/car.glb)");
    CHECK(entries[3].Tooltip == "materials/wood.mat");

    SECTION("Searching for the model finds what it made")
    {
        const std::vector<PickerEntry> found = picker_entries::Matching(asset_picker::Entries(types, Pointers(assets)), "CAR");
        CHECK(NamesOf(found) == std::vector<std::string>{ "None", "Paint" });
        CHECK(found[1].Context == "car.glb");
    }
}

TEST_CASE("The picker's search matches names, ignoring case", "[picker window]")
{
    const std::vector<AssetInfo> assets = { MaterialInfo("materials/wood.mat"), MaterialInfo("materials/stone.mat"), MaterialInfo("engine/materials/M_Default.mat", true) };
    const TypeRegistry types;
    const std::vector<const AssetInfo*> pointers = Pointers(assets);

    CHECK(NamesOf(picker_entries::Matching(asset_picker::Entries(types, pointers), "WOOD")) == std::vector<std::string>{ "None", "wood.mat" });

    // The folder isn't part of the name
    CHECK(NamesOf(picker_entries::Matching(asset_picker::Entries(types, pointers), "materials")) == std::vector<std::string>{ "None" });

    // The label of the engine's own is only shown
    CHECK(NamesOf(picker_entries::Matching(asset_picker::Entries(types, pointers), "engine")) == std::vector<std::string>{ "None" });
    CHECK(NamesOf(picker_entries::Matching(asset_picker::Entries(types, pointers), "nothing like it")) == std::vector<std::string>{ "None" });
    CHECK(asset_picker::Entries(types, pointers).size() == 4);
}

TEST_CASE("Arrow keys move the selection within the entries", "[picker window]")
{
    SECTION("A list")
    {
        CHECK(picker_entries::MoveSelection(1, 4, 0, 1, 1) == 2);
        CHECK(picker_entries::MoveSelection(1, 4, 0, -1, 1) == 0);
        CHECK(picker_entries::MoveSelection(0, 4, 0, -1, 1) == 0);
        CHECK(picker_entries::MoveSelection(3, 4, 0, 1, 1) == 3);
    }

    SECTION("A grid")
    {
        CHECK(picker_entries::MoveSelection(1, 10, 1, 0, 4) == 2);
        CHECK(picker_entries::MoveSelection(1, 10, -1, 0, 4) == 0);
        CHECK(picker_entries::MoveSelection(1, 10, 0, 1, 4) == 5);
        CHECK(picker_entries::MoveSelection(5, 10, 0, -1, 4) == 1);

        // Down from the second row goes to the last entry, which is short of the third row's column
        CHECK(picker_entries::MoveSelection(7, 10, 0, 1, 4) == 9);
        CHECK(picker_entries::MoveSelection(9, 10, 1, 0, 4) == 9);
    }

    SECTION("Nothing selected goes to the first, and nothing to select stays that way")
    {
        CHECK(picker_entries::MoveSelection(-1, 5, 0, 1, 1) == 0);
        CHECK(picker_entries::MoveSelection(-1, 5, 1, 0, 4) == 0);
        CHECK(picker_entries::MoveSelection(0, 0, 0, 1, 1) == -1);
        CHECK(picker_entries::MoveSelection(-1, 0, 0, 1, 1) == -1);
    }
}

TEST_CASE("A choice reaches only the field that opened the picker, once", "[picker window]")
{
    const AssetID chosen = AssetID::Generate();

    PickerWindow picker;
    picker.Open(1, {}, AssetID{}, {});
    picker.Choose(chosen);

    CHECK_FALSE(picker.TakeChoice(2));

    const std::optional<PickerKey> taken = picker.TakeChoice(1);
    REQUIRE(taken);
    CHECK(*taken == PickerKey(chosen));

    CHECK_FALSE(picker.TakeChoice(1));
}

TEST_CASE("Confirming applies and closes, and closing keeps the choice", "[picker window]")
{
    const AssetID current = AssetID::Generate();
    const AssetID chosen = AssetID::Generate();

    PickerWindow picker;

    SECTION("Opening highlights the current asset and has nothing to apply")
    {
        picker.Open(1, {}, current, {});

        CHECK(picker.IsOpen());
        CHECK(picker.IsOpenFor(1));
        CHECK_FALSE(picker.IsOpenFor(2));
        CHECK(picker.Selected() == PickerKey(current));
        CHECK_FALSE(picker.TakeChoice(1));
    }

    SECTION("Opening forgets a choice nobody took")
    {
        picker.Open(1, {}, current, {});
        picker.Choose(chosen);
        picker.Open(1, {}, current, {});

        CHECK_FALSE(picker.TakeChoice(1));
    }

    SECTION("Confirm applies the selection and closes")
    {
        picker.Open(1, {}, current, {});
        picker.Choose(chosen);
        picker.Confirm();

        CHECK_FALSE(picker.IsOpen());
        CHECK(picker.TakeChoice(1) == PickerKey(chosen));
    }

    SECTION("Close keeps the choice")
    {
        picker.Open(1, {}, current, {});
        picker.Choose(chosen);
        picker.Close();

        CHECK_FALSE(picker.IsOpen());
        CHECK(picker.TakeChoice(1) == PickerKey(chosen));
    }

    SECTION("Cancel goes back to what the field had before the picker opened")
    {
        picker.Open(1, {}, current, {});
        picker.Choose(chosen);
        picker.Choose(AssetID::Generate());
        picker.Cancel();

        CHECK_FALSE(picker.IsOpen());
        CHECK(picker.Selected() == PickerKey(current));
        CHECK(picker.TakeChoice(1) == PickerKey(current));
    }

    SECTION("Cancel without a choice leaves the field alone")
    {
        picker.Open(1, {}, current, {});
        picker.Cancel();

        CHECK_FALSE(picker.IsOpen());
        CHECK_FALSE(picker.TakeChoice(1));
    }

    SECTION("Cancel after the choice was taken still goes back")
    {
        picker.Open(1, {}, current, {});
        picker.Choose(chosen);
        REQUIRE(picker.TakeChoice(1));

        picker.Cancel();
        CHECK(picker.TakeChoice(1) == PickerKey(current));
    }
}

TEST_CASE("The picker closes once the field that opened it isn't drawn, and drops what it chose", "[picker window]")
{
    const AssetID chosen = AssetID::Generate();

    PickerWindow picker;

    SECTION("It stays open while its field asks for a choice every frame")
    {
        picker.Open(1, {}, AssetID{}, {});

        for (int frame = 0; frame < 3; ++frame)
        {
            picker.EndFrame();
            CHECK(picker.IsOpenFor(1));
            CHECK_FALSE(picker.TakeChoice(1));
        }
    }

    SECTION("It closes once its field is not drawn for a frame")
    {
        picker.Open(1, {}, AssetID{}, {});
        picker.EndFrame();
        CHECK(picker.IsOpen());

        picker.Choose(chosen);
        picker.EndFrame();

        CHECK_FALSE(picker.IsOpen());
        CHECK_FALSE(picker.TakeChoice(1));
    }

    SECTION("Another field asking doesn't keep it open")
    {
        picker.Open(1, {}, AssetID{}, {});
        picker.EndFrame();

        CHECK_FALSE(picker.TakeChoice(2));
        picker.EndFrame();

        CHECK_FALSE(picker.IsOpen());
    }

    SECTION("A choice made as it closed is dropped if its field is gone the next frame")
    {
        picker.Open(1, {}, AssetID{}, {});
        picker.EndFrame();

        picker.Choose(chosen);
        picker.Confirm();
        picker.EndFrame();

        CHECK_FALSE(picker.TakeChoice(1));
    }

    SECTION("A choice made as it closed reaches its field when that is drawn the next frame")
    {
        picker.Open(1, {}, AssetID{}, {});
        picker.EndFrame();

        picker.Choose(chosen);
        picker.Confirm();

        CHECK(picker.TakeChoice(1) == PickerKey(chosen));
    }
}

TEST_CASE("The picker is in use until the panels have drawn once after it closed", "[picker window]")
{
    PickerWindow picker;
    CHECK_FALSE(picker.IsInUse());

    picker.Open(1, {}, AssetID{}, {});
    CHECK(picker.IsInUse());

    // Drawing the picker comes after the panels, and is what closes it
    picker.EndFrame();
    picker.Choose(AssetID::Generate());
    picker.Confirm();

    CHECK_FALSE(picker.IsOpen());
    CHECK(picker.IsInUse());

    // The panels draw, and its field takes the choice
    CHECK(picker.TakeChoice(1));
    CHECK(picker.IsInUse());

    picker.EndFrame();
    CHECK_FALSE(picker.IsInUse());
}

TEST_CASE("A field names its asset, None by type, or what is missing", "[picker window]")
{
    const TempFolder temp;
    temp.Write("floor.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");

    ProjectRuntime assetsRuntime(GetEngineResources(), temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const MaterialID floor = assets.Database().Find<Material>("floor.mat");
    REQUIRE(floor);

    CHECK(AssetFieldText(assets.Database(), floor, TypeOf<Material>()) == "floor.mat");
    CHECK(AssetFieldText(assets.Database(), {}, TypeOf<Material>()) == "None (Material)");
    CHECK(AssetFieldText(assets.Database(), {}, TypeOf<Texture>()) == "None (Texture)");

    const AssetID gone = AssetID::Generate();
    assets.Database().RememberMissing(gone, { .Path = "textures/a.png", .Type = &TypeOf<Texture>() });
    CHECK(AssetFieldText(assets.Database(), gone, TypeOf<Texture>()) == "Missing: textures/a.png");

    const AssetID goneSub = AssetID::Generate();
    assets.Database().RememberMissing(goneSub, { .Path = "models/car.glb#Paint", .Type = &TypeOf<Material>() });
    CHECK(AssetFieldText(assets.Database(), goneSub, TypeOf<Material>()) == "Missing: Paint (models/car.glb)");

    const AssetID goneHashed = AssetID::Generate();
    assets.Database().RememberMissing(goneHashed, { .Path = "models/car.glb#Paint#2", .Type = &TypeOf<Material>() });
    CHECK(AssetFieldText(assets.Database(), goneHashed, TypeOf<Material>()) == "Missing: Paint#2 (models/car.glb)");
}

TEST_CASE("A field names a sub-asset by its own name, and marks the imported one among its source's fields", "[picker window]")
{
    const TempFolder temp;
    temp.Write("model.obj", "mtllib model.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl stone\nf 1 2 3\n");
    temp.Write("model.mtl", "newmtl stone\nKd 1 1 1\n");

    ProjectRuntime runtime(GetEngineResources(), temp.Path());
    const AssetDatabase& database = runtime.Assets().Database();

    const AssetID mesh = database.FindId("model.obj");
    const AssetID stone = AssetID::FromName(mesh, "stone");
    REQUIRE(database.GetInfo(stone));

    CHECK(AssetFieldText(database, stone, TypeOf<Material>()) == "stone");
    CHECK(AssetFieldText(database, stone, TypeOf<Material>(), mesh) == "stone (imported)");
}

TEST_CASE("Content without pictures is a list, and the view chosen for the rest is kept", "[picker window]")
{
    crimson::tests::ImGuiContextGuard imgui;
    crimson::editor::ui::theme::Apply();
    ImGui::GetIO().DisplaySize = ImVec2(800.0f, 600.0f);
    ImGui::GetIO().DeltaTime = 1.0f / 60.0f;

    PickerWindow picker;
    picker.SetView(PickerWindow::View::Grid);

    const auto entries = [] { return std::vector<PickerEntry>{ { .Key = EntityID{}, .Name = "None" }, { .Key = EntityID::Generate(), .Name = "Rock", .Icon = "R" } }; };
    int pictures = 0;
    bool askedForNone = false;

    const auto draw = [&]
    {
        std::string text;
        for (int frame = 0; frame < 3; ++frame)
        {
            (void)picker.TakeChoice(1); // the field is still there
            ImGui::NewFrame();
            ImGui::LogToBuffer();
            picker.Draw();
            text = ImGui::GetCurrentContext()->LogBuffer.c_str();
            ImGui::LogFinish();
            ImGui::EndFrame();
        }
        return text;
    };

    picker.Open(1, { .Title = "Select Entity", .Entries = entries }, EntityID{}, {});
    CHECK_FALSE(draw().contains("Grid"));

    picker.Open(1, { .Title = "Select Mesh", .Entries = entries, .Picture = [&](const PickerEntry& entry)
    {
        ++pictures;
        askedForNone |= entry.Name == "None";
        return TextureHandle{};
    } }, EntityID{}, {});
    CHECK(draw().contains("Grid"));
    CHECK(picker.GetView() == PickerWindow::View::Grid);

    // Not asked for None, which has none
    CHECK(pictures > 0);
    CHECK_FALSE(askedForNone);
}
