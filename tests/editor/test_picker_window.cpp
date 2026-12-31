#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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
#include <crimson/bootstrap/engine.hpp>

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

    CHECK(NamesOf(entries) == std::vector<std::string>{ "None", "alpha", "Brick", "wood", "M_Default" });

    // Where each is from, and only the engine's are apart
    CHECK(entries[2].Context.empty());
    CHECK(entries[3].Context == "materials");
    CHECK(entries[4].Context == "Engine");
    CHECK(entries[4].Apart);
    CHECK_FALSE(entries[3].Apart);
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
    CHECK(NamesOf(entries) == std::vector<std::string>{ "None", "Paint", "Paint", "wood" });
    CHECK(entries[1].Context == "boat.glb");
    CHECK(entries[2].Context == "car.glb");
    CHECK(entries[3].Context == "materials");

    // Hovering names the sub-asset, with the model's file after it
    CHECK(entries[2].Tooltip == "Paint (models/car.glb)");
    CHECK(entries[3].Tooltip == "materials/wood.mat");

    SECTION("Searching for the model finds what it made")
    {
        const std::vector<PickerEntry> found = picker_entries::Matching(asset_picker::Entries(types, Pointers(assets)), "CAR");
        CHECK(NamesOf(found) == std::vector<std::string>{ "Paint" });
        CHECK(found[0].Context == "car.glb");
    }
}

TEST_CASE("The picker's search matches names and where they are from, ignoring case, and leaves None out", "[picker window]")
{
    const std::vector<AssetInfo> assets = { MaterialInfo("materials/wood.mat"), MaterialInfo("materials/stone.mat"), MaterialInfo("engine/materials/M_Default.mat", true) };
    const TypeRegistry types;
    const std::vector<PickerEntry> entries = asset_picker::Entries(types, Pointers(assets));
    const auto found = [&](const char* search) { return NamesOf(picker_entries::Matching(entries, search)); };

    CHECK(found("WOOD") == std::vector<std::string>{ "wood" });
    CHECK(found("materials") == std::vector<std::string>{ "stone", "wood" });
    CHECK(found("engine") == std::vector<std::string>{ "M_Default" });
    CHECK(found("none").empty());
    CHECK(found("").size() == 4);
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

TEST_CASE("A field names its asset without the extension, None, or what is missing", "[picker window]")
{
    const TempFolder temp;
    temp.Write("floor.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");

    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const MaterialID floor = assets.Database().Find<Material>("floor.mat");
    REQUIRE(floor);

    CHECK(AssetFieldText(assets.Database(), floor) == "floor");
    CHECK(AssetFieldText(assets.Database(), {}) == "None");

    const AssetID gone = AssetID::Generate();
    assets.Database().RememberMissing(gone, { .Path = "textures/a.png", .Type = &TypeOf<Texture>() });
    CHECK(AssetFieldText(assets.Database(), gone) == "Missing: textures/a.png");

    const AssetID goneSub = AssetID::Generate();
    assets.Database().RememberMissing(goneSub, { .Path = "models/car.glb#Paint", .Type = &TypeOf<Material>() });
    CHECK(AssetFieldText(assets.Database(), goneSub) == "Missing: Paint (models/car.glb)");

    const AssetID goneHashed = AssetID::Generate();
    assets.Database().RememberMissing(goneHashed, { .Path = "models/car.glb#Paint#2", .Type = &TypeOf<Material>() });
    CHECK(AssetFieldText(assets.Database(), goneHashed) == "Missing: Paint#2 (models/car.glb)");
}

TEST_CASE("A field names a sub-asset by its own name, and says so for the one an import made for it", "[picker window]")
{
    const TempFolder temp;
    temp.Write("model.obj", "mtllib model.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl stone\nf 1 2 3\n");
    temp.Write("model.mtl", "newmtl stone\nKd 1 1 1\n");

    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    const AssetDatabase& database = runtime.Assets().Database();

    const AssetID mesh = database.FindId("model.obj");
    const AssetID stone = AssetID::FromName(mesh, "stone");
    REQUIRE(database.GetInfo(stone));

    CHECK(AssetFieldText(database, stone) == "stone");
    CHECK(AssetFieldText(database, stone, stone) == "As imported");
}

namespace
{
    // The picker's window drawn in frames, for the field 1
    struct DrawnPicker
    {
        crimson::tests::ImGuiContextGuard Imgui;
        PickerWindow Picker;

        DrawnPicker()
        {
            crimson::editor::ui::theme::Apply();
            ImGui::GetIO().DisplaySize = ImVec2(800.0f, 600.0f);
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
        }

        void Draw(int frames = 3)
        {
            for (int frame = 0; frame < frames; ++frame)
            {
                (void)Picker.TakeChoice(1); // the field is still there
                ImGui::NewFrame();
                Picker.Draw();
                ImGui::EndFrame();
            }
        }

        void Press(ImGuiKey key)
        {
            ImGui::GetIO().AddKeyEvent(key, true);
            Draw(1);
            ImGui::GetIO().AddKeyEvent(key, false);
            Draw(1);
        }
    };

    // None, and that many things
    std::vector<PickerEntry> Things(int count)
    {
        std::vector<PickerEntry> entries{ PickerEntry{ .Key = EntityID{}, .Name = "None", .Unsearched = true } };
        for (int i = 1; i <= count; ++i)
            entries.push_back({ .Key = EntityID::Generate(), .Name = "Thing " + std::to_string(i), .Icon = "T" });

        return entries;
    }
}

TEST_CASE_METHOD(DrawnPicker, "Content without pictures is a list, and the view chosen for a kind is kept for it", "[picker window]")
{
    int pictures = 0;
    bool askedForNone = false;

    const auto content = [&](const char* kind)
    {
        return crimson::editor::PickerContent{ .Kind = kind, .Entries = Things(1), .Picture = [&](const PickerEntry& entry)
        {
            ++pictures;
            askedForNone |= entry.Name == "None";
            return TextureHandle{};
        } };
    };

    Picker.Open(1, content("Material"), EntityID{}, {});
    CHECK(Picker.GetView() == PickerWindow::View::List);
    Picker.SetView(PickerWindow::View::Grid);
    Draw();

    // Not asked for None, which has none
    CHECK(pictures > 0);
    CHECK_FALSE(askedForNone);

    Picker.Open(1, content("Mesh"), EntityID{}, {});
    CHECK(Picker.GetView() == PickerWindow::View::List);
    Picker.Open(1, content("Material"), EntityID{}, {});
    CHECK(Picker.GetView() == PickerWindow::View::Grid);

    Picker.Open(1, { .Kind = "Entity", .Entries = Things(1), .StartsAsPictures = true }, EntityID{}, {});
    CHECK(Picker.GetView() == PickerWindow::View::Grid);
    pictures = 0;
    Draw();
    CHECK(pictures == 0);
}

TEST_CASE_METHOD(DrawnPicker, "The picker opens at what the field has, and draws only what is on screen", "[picker window]")
{
    std::vector<std::string> drawn;

    const std::vector<PickerEntry> things = Things(1000);
    Picker.Open(1, { .Kind = "Mesh", .Entries = things, .Picture = [&](const PickerEntry& entry)
    {
        drawn.push_back(entry.Name);
        return TextureHandle{};
    }, .StartsAsPictures = true }, things.at(900).Key, {});

    const auto shows = [&](const std::string& name) { return std::ranges::find(drawn, name) != drawn.end(); };

    Draw(5);
    drawn.clear();
    Draw(1);
    CHECK(shows("Thing 900"));
    CHECK_FALSE(shows("Thing 1"));
    CHECK(drawn.size() < 50);

    // The arrow keys scroll along
    for (int i = 0; i < 20; ++i)
        Press(ImGuiKey_DownArrow);

    Draw(2);
    drawn.clear();
    Draw(1);
    CHECK(Picker.Selected() == things.at(980).Key);
    CHECK(shows("Thing 980"));
}

TEST_CASE_METHOD(DrawnPicker, "The arrow keys go through what the search finds, Enter keeps it and Escape puts back what was", "[picker window]")
{
    const std::vector<PickerEntry> things = Things(20);
    Picker.Open(1, { .Kind = "Entity", .Entries = things }, EntityID{}, {});
    Draw();

    // Typed in the box, which has the keyboard
    ImGui::GetIO().AddInputCharactersUTF8("thing 1");
    Draw(1);
    Press(ImGuiKey_DownArrow);
    CHECK(Picker.Selected() == things.at(1).Key);
    Press(ImGuiKey_DownArrow);
    CHECK(Picker.Selected() == things.at(10).Key);

    ImGui::GetIO().AddInputCharacter('9');
    Draw(1);
    Press(ImGuiKey_DownArrow);
    CHECK(Picker.Selected() == things.at(19).Key);

    // Opening it again starts without a search
    Picker.Close();
    Draw();
    Picker.Open(1, { .Kind = "Entity", .Entries = things }, EntityID{}, {});
    Draw();
    Press(ImGuiKey_DownArrow);
    Press(ImGuiKey_DownArrow);
    CHECK(Picker.Selected() == things.at(2).Key);

    Press(ImGuiKey_Enter);
    CHECK_FALSE(Picker.IsOpen());
    CHECK(Picker.Selected() == things.at(2).Key);

    Draw();
    Picker.Open(1, { .Kind = "Entity", .Entries = things }, things.at(2).Key, {});
    Draw();
    Press(ImGuiKey_DownArrow);
    Press(ImGuiKey_Escape);
    CHECK_FALSE(Picker.IsOpen());
    CHECK(Picker.Selected() == things.at(2).Key);
}
