#include <catch2/catch_test_macros.hpp>

#include <vector>

#include <crimson/assets/material.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/editor/panels/asset_field.hpp>
#include <crimson/editor/panels/asset_picker.hpp>
#include <crimson/engine_resources/engine_resources.hpp>

#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::editor::AssetFieldText;
using crimson::editor::AssetPicker;
using crimson::editor::PickerEntry;
using crimson::tests::TempFolder;

namespace asset_picker = crimson::editor::asset_picker;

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

TEST_CASE("The picker lists None first, then the project's assets, then the engine's", "[asset picker]")
{
    const std::vector<AssetInfo> assets = {
        MaterialInfo("materials/wood.mat"),
        MaterialInfo("engine/materials/M_Default.mat", true),
        MaterialInfo("Brick.mat"),
        MaterialInfo("engine/materials/internal/M_Sky.mat", true),
        MaterialInfo("materials/alpha.mat"),
    };

    const std::vector<const AssetInfo*> pointers = Pointers(assets);
    const std::vector<PickerEntry> entries = asset_picker::Entries(pointers, "");

    REQUIRE(entries.size() == 5);
    CHECK_FALSE(entries[0].Id);
    CHECK(entries[0].Name == "None");

    CHECK(NamesOf(entries) == std::vector<std::string>{ "None", "alpha.mat", "Brick.mat", "wood.mat", "M_Default.mat" });

    CHECK_FALSE(entries[1].Engine);
    CHECK_FALSE(entries[3].Engine);
    CHECK(entries[4].Engine);
    CHECK(entries[4].Tooltip == "engine/materials/M_Default.mat");
}

static AssetInfo SubMaterialInfo(AssetID source, const char* sourcePath, const char* name)
{
    return AssetInfo{ .Id = AssetID::FromName(source, name), .Type = &TypeOf<Material>(), .Path = std::string(sourcePath) + "#" + name, .Source = source, .SubName = name };
}

TEST_CASE("A sub-asset is listed by its own name, with its model's file name beside it", "[asset picker]")
{
    const AssetID car = AssetID::Generate();
    const AssetID boat = AssetID::Generate();

    const std::vector<AssetInfo> assets = {
        SubMaterialInfo(car, "models/car.glb", "Paint"),
        SubMaterialInfo(boat, "models/boat.glb", "Paint"),
        MaterialInfo("materials/wood.mat"),
    };

    const std::vector<PickerEntry> entries = asset_picker::Entries(Pointers(assets), "");

    // Same names keep to the order of their sources
    CHECK(NamesOf(entries) == std::vector<std::string>{ "None", "Paint", "Paint", "wood.mat" });
    CHECK(entries[1].Source == "boat.glb");
    CHECK(entries[2].Source == "car.glb");
    CHECK(entries[3].Source.empty());

    // Hovering names the sub-asset, with the model's file after it
    CHECK(entries[2].Tooltip == "Paint (models/car.glb)");
    CHECK(entries[3].Tooltip == "materials/wood.mat");

    SECTION("Searching for the model finds what it made")
    {
        const std::vector<PickerEntry> found = asset_picker::Entries(Pointers(assets), "CAR");
        CHECK(NamesOf(found) == std::vector<std::string>{ "None", "Paint" });
        CHECK(found[1].Source == "car.glb");
    }
}

TEST_CASE("The picker's search matches names, ignoring case", "[asset picker]")
{
    const std::vector<AssetInfo> assets = { MaterialInfo("materials/wood.mat"), MaterialInfo("materials/stone.mat") };
    const std::vector<const AssetInfo*> pointers = Pointers(assets);

    CHECK(NamesOf(asset_picker::Entries(pointers, "WOOD")) == std::vector<std::string>{ "None", "wood.mat" });

    // The folder isn't part of the name
    CHECK(NamesOf(asset_picker::Entries(pointers, "materials")) == std::vector<std::string>{ "None" });

    CHECK(NamesOf(asset_picker::Entries(pointers, "nothing like it")) == std::vector<std::string>{ "None" });
    CHECK(asset_picker::Entries(pointers, "").size() == 3);
}

TEST_CASE("Arrow keys move the selection within the entries", "[asset picker]")
{
    SECTION("A list")
    {
        CHECK(asset_picker::MoveSelection(1, 4, 0, 1, 1) == 2);
        CHECK(asset_picker::MoveSelection(1, 4, 0, -1, 1) == 0);
        CHECK(asset_picker::MoveSelection(0, 4, 0, -1, 1) == 0);
        CHECK(asset_picker::MoveSelection(3, 4, 0, 1, 1) == 3);
    }

    SECTION("A grid")
    {
        CHECK(asset_picker::MoveSelection(1, 10, 1, 0, 4) == 2);
        CHECK(asset_picker::MoveSelection(1, 10, -1, 0, 4) == 0);
        CHECK(asset_picker::MoveSelection(1, 10, 0, 1, 4) == 5);
        CHECK(asset_picker::MoveSelection(5, 10, 0, -1, 4) == 1);

        // Down from the second row goes to the last entry, which is short of the third row's column
        CHECK(asset_picker::MoveSelection(7, 10, 0, 1, 4) == 9);
        CHECK(asset_picker::MoveSelection(9, 10, 1, 0, 4) == 9);
    }

    SECTION("Nothing selected goes to the first, and nothing to select stays that way")
    {
        CHECK(asset_picker::MoveSelection(-1, 5, 0, 1, 1) == 0);
        CHECK(asset_picker::MoveSelection(-1, 5, 1, 0, 4) == 0);
        CHECK(asset_picker::MoveSelection(0, 0, 0, 1, 1) == -1);
        CHECK(asset_picker::MoveSelection(-1, 0, 0, 1, 1) == -1);
    }
}

TEST_CASE("A choice reaches only the field that opened the picker, once", "[asset picker]")
{
    const AssetID chosen = AssetID::Generate();

    AssetPicker picker;
    picker.Open(1, TypeOf<Texture>(), {}, {});
    picker.Choose(chosen);

    CHECK_FALSE(picker.TakeChoice(2));

    const std::optional<AssetID> taken = picker.TakeChoice(1);
    REQUIRE(taken);
    CHECK(*taken == chosen);

    CHECK_FALSE(picker.TakeChoice(1));
}

TEST_CASE("Confirming applies and closes, and closing keeps the choice", "[asset picker]")
{
    const AssetID current = AssetID::Generate();
    const AssetID chosen = AssetID::Generate();

    AssetPicker picker;

    SECTION("Opening highlights the current asset and has nothing to apply")
    {
        picker.Open(1, TypeOf<Material>(), current, {});

        CHECK(picker.IsOpen());
        CHECK(picker.IsOpenFor(1));
        CHECK_FALSE(picker.IsOpenFor(2));
        CHECK(picker.Selected() == current);
        CHECK_FALSE(picker.TakeChoice(1));
    }

    SECTION("Opening forgets a choice nobody took")
    {
        picker.Open(1, TypeOf<Material>(), current, {});
        picker.Choose(chosen);
        picker.Open(1, TypeOf<Material>(), current, {});

        CHECK_FALSE(picker.TakeChoice(1));
    }

    SECTION("Confirm applies the selection and closes")
    {
        picker.Open(1, TypeOf<Material>(), current, {});
        picker.Choose(chosen);
        picker.Confirm();

        CHECK_FALSE(picker.IsOpen());
        CHECK(picker.TakeChoice(1) == chosen);
    }

    SECTION("Close keeps the choice")
    {
        picker.Open(1, TypeOf<Material>(), current, {});
        picker.Choose(chosen);
        picker.Close();

        CHECK_FALSE(picker.IsOpen());
        CHECK(picker.TakeChoice(1) == chosen);
    }

    SECTION("Cancel goes back to what the field had before the picker opened")
    {
        picker.Open(1, TypeOf<Material>(), current, {});
        picker.Choose(chosen);
        picker.Choose(AssetID::Generate());
        picker.Cancel();

        CHECK_FALSE(picker.IsOpen());
        CHECK(picker.Selected() == current);
        CHECK(picker.TakeChoice(1) == current);
    }

    SECTION("Cancel without a choice leaves the field alone")
    {
        picker.Open(1, TypeOf<Material>(), current, {});
        picker.Cancel();

        CHECK_FALSE(picker.IsOpen());
        CHECK_FALSE(picker.TakeChoice(1));
    }

    SECTION("Cancel after the choice was taken still goes back")
    {
        picker.Open(1, TypeOf<Material>(), current, {});
        picker.Choose(chosen);
        REQUIRE(picker.TakeChoice(1));

        picker.Cancel();
        CHECK(picker.TakeChoice(1) == current);
    }
}

TEST_CASE("The picker closes once the field that opened it isn't drawn, and drops what it chose", "[asset picker]")
{
    const AssetID chosen = AssetID::Generate();

    AssetPicker picker;

    SECTION("It stays open while its field asks for a choice every frame")
    {
        picker.Open(1, TypeOf<Material>(), {}, {});

        for (int frame = 0; frame < 3; ++frame)
        {
            picker.EndFrame();
            CHECK(picker.IsOpenFor(1));
            CHECK_FALSE(picker.TakeChoice(1));
        }
    }

    SECTION("It closes once its field is not drawn for a frame")
    {
        picker.Open(1, TypeOf<Material>(), {}, {});
        picker.EndFrame();
        CHECK(picker.IsOpen());

        picker.Choose(chosen);
        picker.EndFrame();

        CHECK_FALSE(picker.IsOpen());
        CHECK_FALSE(picker.TakeChoice(1));
    }

    SECTION("Another field asking doesn't keep it open")
    {
        picker.Open(1, TypeOf<Material>(), {}, {});
        picker.EndFrame();

        CHECK_FALSE(picker.TakeChoice(2));
        picker.EndFrame();

        CHECK_FALSE(picker.IsOpen());
    }

    SECTION("A choice made as it closed is dropped if its field is gone the next frame")
    {
        picker.Open(1, TypeOf<Material>(), {}, {});
        picker.EndFrame();

        picker.Choose(chosen);
        picker.Confirm();
        picker.EndFrame();

        CHECK_FALSE(picker.TakeChoice(1));
    }

    SECTION("A choice made as it closed reaches its field when that is drawn the next frame")
    {
        picker.Open(1, TypeOf<Material>(), {}, {});
        picker.EndFrame();

        picker.Choose(chosen);
        picker.Confirm();

        CHECK(picker.TakeChoice(1) == chosen);
    }
}

TEST_CASE("The picker is in use until the panels have drawn once after it closed", "[asset picker]")
{
    AssetPicker picker;
    CHECK_FALSE(picker.IsInUse());

    picker.Open(1, TypeOf<Shader>(), {}, {});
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

TEST_CASE("A field names its asset, None by type, or what is missing", "[asset picker]")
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

TEST_CASE("A field names a sub-asset by its own name, and marks the imported one among its source's fields", "[asset picker]")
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
