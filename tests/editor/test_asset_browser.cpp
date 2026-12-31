#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include <crimson/assets/asset_builder.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/reflection/type_builder.hpp>
#include <crimson/editor/panels/asset_browser_panel.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>

#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::TempFolder;
using crimson::editor::IsEngineFolder;
using crimson::editor::ListsAsset;

namespace
{
    // A kind of asset of the test's own, which new files can be made of
    struct Memo
    {
        std::string Text;
        bool operator==(const Memo&) const = default;
    };

    void Describe(AssetBuilder<Memo>& memo)
    {
        memo.Named("test.memo", "Memo").File(".memo")
            .Export("text", &Memo::Text)
            .Creatable([](const AssetManager&) { return std::optional(Memo{}); });
    }
}

TEST_CASE("The Assets panel lists every asset but the renderer's own", "[asset browser]")
{
    const AssetInfo project{ .Type = &TypeOf<Material>(), .Path = "materials/wood.mat" };
    const AssetInfo engine{ .Type = &TypeOf<Shader>(), .Path = "engine/shaders/S_Lit.hlsl", .ReadOnly = true };
    const AssetInfo internal{ .Type = &TypeOf<Shader>(), .Path = "engine/shaders/internal/S_ToneMap.hlsl", .ReadOnly = true };

    CHECK(ListsAsset(project));
    CHECK(ListsAsset(engine));

    // Only the renderer can use those
    CHECK_FALSE(ListsAsset(internal));
}

TEST_CASE("The engine's folder is told apart by its whole name", "[asset browser]")
{
    CHECK(IsEngineFolder("engine"));
    CHECK(IsEngineFolder("engine/meshes"));

    CHECK_FALSE(IsEngineFolder(""));
    CHECK_FALSE(IsEngineFolder("engines"));
    CHECK_FALSE(IsEngineFolder("engine_parts/meshes"));
    CHECK_FALSE(IsEngineFolder("my/engine"));
}

namespace
{
    using crimson::editor::asset_tiles::InGrid;
    using crimson::editor::asset_tiles::Tile;
    using crimson::editor::asset_tiles::TileKind;

    // A model whose .mtl has two materials, in a folder of its own
    struct ModelProject
    {
        TempFolder Temp;
        ProjectRuntime Runtime{ GetEngineResources(), RegisterEngineTypes, (Write(Temp), Temp.Path()) };
        AssetManager& Assets = Runtime.Assets();
        AssetID Mesh = Assets.Database().FindId("model/model.obj");

        static int Write(const TempFolder& temp)
        {
            temp.Write("model/model.obj", "mtllib model.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl stone\nf 1 2 3\nusemtl wood\nf 1 2 3\n");
            temp.Write("model/model.mtl", "newmtl stone\nKd 1 1 1\n\nnewmtl wood\nKd 1 0 0\n");
            return 0;
        }

        // The tiles of the model's folder that are of the model, which leaves out the files extracted next to it
        [[nodiscard]] std::vector<Tile> ModelTiles(const std::unordered_set<AssetID>& unfolded) const
        {
            std::vector<Tile> tiles = InGrid(crimson::editor::asset_tiles::Build(Assets.Database()), "model", {}, unfolded);
            std::erase_if(tiles, [this](const Tile& tile) { return tile.Id != Mesh && tile.Source != Mesh; });
            return tiles;
        }
    };

    std::vector<std::string> Names(const std::vector<Tile>& tiles)
    {
        std::vector<std::string> names;
        for (const Tile& tile : tiles)
            names.push_back(tile.Name);
        return names;
    }
}

TEST_CASE_METHOD(ModelProject, "A source folds out to its sub-assets, without being loaded", "[asset browser]")
{
    REQUIRE(Mesh);
    REQUIRE_FALSE(Assets.Find(Assets.As<crimson::Mesh>(Mesh)));

    const std::vector<Tile> folded = ModelTiles({});
    REQUIRE(folded.size() == 1);
    CHECK(folded[0].Kind == TileKind::File);
    CHECK(folded[0].Foldable);

    const std::vector<Tile> unfolded = ModelTiles({ Mesh });
    REQUIRE(unfolded.size() == 3);
    CHECK(unfolded[1].Kind == TileKind::Sub);
    CHECK(Names(unfolded) == std::vector<std::string>{ "model.obj", "stone", "wood" });
}

TEST_CASE_METHOD(ModelProject, "Searching finds a sub-asset by its name, after its source", "[asset browser]")
{
    const auto matches = [](std::string_view text) { return text.find("wood") != std::string_view::npos; };
    const std::vector<Tile> found = InGrid(crimson::editor::asset_tiles::Build(Assets.Database()), "", matches, {});

    CHECK(Names(found) == std::vector<std::string>{ "model.obj", "wood" });
}

TEST_CASE_METHOD(ModelProject, "Searching looks through the engine's assets only from its folders", "[asset browser]")
{
    const auto anything = [](std::string_view) { return true; };
    const auto index = crimson::editor::asset_tiles::Build(Assets.Database());

    const auto engines = [&](std::string_view folder)
    {
        const std::vector<Tile> found = InGrid(index, folder, anything, {});
        return std::ranges::count_if(found, [](const Tile& tile) { return IsEngineFolder(tile.Path); });
    };

    CHECK(engines("model") == 0);
    CHECK(engines("engine/meshes") > 0);
}

TEST_CASE_METHOD(ModelProject, "An extracted sub-asset is a copy in a file next to its source, and stays in the fold-out", "[asset browser]")
{
    const AssetID stone = AssetID::FromName(Mesh, "stone");
    const std::string path = crimson::editor::asset_tiles::ExtractPath(Assets.Database(), Assets.Types(), stone, "Stone");
    CHECK(path == "model/Stone.mat");

    CHECK_FALSE(Assets.Database().Replacement(Mesh, "stone"));

    const AssetID made = Assets.Extract(stone, path);
    REQUIRE(made);
    CHECK(std::filesystem::exists(Temp.Path() / "model/Stone.mat"));

    // The row is what Extract All looks at to leave it be
    CHECK(Assets.Database().Replacement(Mesh, "stone") == made);
    CHECK_FALSE(Assets.Database().Replacement(Mesh, "wood"));
    CHECK(Names(ModelTiles({ Mesh })) == std::vector<std::string>{ "model.obj", "stone", "wood" });

    // With every one extracted, the model keeps its sub-assets
    REQUIRE(Assets.Extract(AssetID::FromName(Mesh, "wood"), "model/Wood.mat"));
    const std::vector<Tile> tiles = ModelTiles({ Mesh });
    CHECK(tiles[0].Foldable);
    CHECK(Names(tiles) == std::vector<std::string>{ "model.obj", "stone", "wood" });
}

TEST_CASE_METHOD(ModelProject, "Extract All names each file after its material, and numbers one that is taken", "[asset browser]")
{
    using crimson::editor::asset_tiles::ExtractPaths;

    const AssetID stone = AssetID::FromName(Mesh, "stone");
    const AssetID wood = AssetID::FromName(Mesh, "wood");
    const std::array both = { stone, wood };

    const auto pathsOf = [](const std::vector<SubAssetExtraction>& extractions)
    {
        std::vector<std::string> paths;
        for (const SubAssetExtraction& extraction : extractions)
            paths.push_back(extraction.Path);
        return paths;
    };

    SECTION("Each is named after its material, next to its source")
    {
        const std::vector<SubAssetExtraction> extractions = ExtractPaths(Assets.Database(), Assets.Types(), both);

        REQUIRE(extractions.size() == 2);
        CHECK(extractions[0].SubAsset == stone);
        CHECK(pathsOf(extractions) == std::vector<std::string>{ "model/stone.mat", "model/wood.mat" });
    }

    SECTION("One that is a file already is numbered")
    {
        Temp.Write("model/stone.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");

        CHECK(pathsOf(ExtractPaths(Assets.Database(), Assets.Types(), both)) == std::vector<std::string>{ "model/stone_2.mat", "model/wood.mat" });
    }

    SECTION("An id that isn't known is left out")
    {
        const std::array ids = { AssetID::FromName(Mesh, "marble"), wood };
        CHECK(pathsOf(ExtractPaths(Assets.Database(), Assets.Types(), ids)) == std::vector<std::string>{ "model/wood.mat" });
    }

    SECTION("What it makes can be extracted in one call, and the sub-assets stay")
    {
        const std::vector<AssetID> made = Assets.Extract(ExtractPaths(Assets.Database(), Assets.Types(), both));

        REQUIRE(made.size() == 2);
        CHECK((made[0] && made[1]));
        CHECK(std::filesystem::exists(Temp.Path() / "model/stone.mat"));
        CHECK(Names(ModelTiles({ Mesh })) == std::vector<std::string>{ "model.obj", "stone", "wood" });
        CHECK(Assets.Database().Replacement(Mesh, "stone") == made[0]);
        CHECK(Assets.Database().Replacement(Mesh, "wood") == made[1]);
    }
}

TEST_CASE_METHOD(ModelProject, "A sub-asset is named by its own name, with its source apart", "[asset browser]")
{
    using crimson::editor::AssetDisplayName;
    using crimson::editor::AssetSourceName;
    using crimson::editor::AssetSourcePath;
    using crimson::editor::AssetTooltip;

    const AssetInfo* stone = Assets.Database().GetInfo(AssetID::FromName(Mesh, "stone"));
    const AssetInfo* model = Assets.Database().GetInfo(Mesh);
    REQUIRE(stone);
    REQUIRE(model);

    CHECK(AssetDisplayName(*stone) == "stone");
    CHECK(AssetSourceName(*stone) == "model.obj");
    CHECK(AssetDisplayName(*model) == "model.obj");
    CHECK(AssetSourceName(*model).empty());

    CHECK(AssetTooltip(*stone) == "stone (model/model.obj)");
    CHECK(AssetTooltip(*model) == "model/model.obj");

    SECTION("A '#' in a name or a file name stays part of it")
    {
        const AssetID car = AssetID::Generate();
        const AssetInfo paint{ .Id = AssetID::FromName(car, "Paint#2"), .Type = &TypeOf<Material>(), .Path = "models/car#1.glb#Paint#2", .Source = car, .SubName = "Paint#2" };
        const AssetInfo brick{ .Id = AssetID::Generate(), .Type = &TypeOf<Material>(), .Path = "materials/brick#2.mat" };

        CHECK(AssetSourcePath(paint) == "models/car#1.glb");
        CHECK(AssetSourceName(paint) == "car#1.glb");
        CHECK(AssetTooltip(paint) == "Paint#2 (models/car#1.glb)");
        CHECK(AssetSourcePath(brick) == "materials/brick#2.mat");
        CHECK(AssetTooltip(brick) == "materials/brick#2.mat");
    }
}

TEST_CASE("Extract All gives names that are all different, taken by a file or by another of them", "[asset browser]")
{
    using crimson::editor::asset_tiles::ExtractPaths;

    // A material that is called what another is numbered to
    const TempFolder temp;
    temp.Write("model/model.obj", "mtllib model.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl stone\nf 1 2 3\nusemtl stone_2\nf 1 2 3\n");
    temp.Write("model/model.mtl", "newmtl stone\nKd 1 1 1\n\nnewmtl stone_2\nKd 1 0 0\n");
    temp.Write("model/stone.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");

    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = runtime.Assets();
    const AssetID mesh = assets.Database().FindId("model/model.obj");
    const std::array subs = { AssetID::FromName(mesh, "stone"), AssetID::FromName(mesh, "stone_2") };

    const std::vector<SubAssetExtraction> extractions = ExtractPaths(assets.Database(), assets.Types(), subs);
    REQUIRE(extractions.size() == 2);

    // The first one's number is the second one's name, and the file that is there is neither
    CHECK(extractions[0].Path != extractions[1].Path);

    for (const SubAssetExtraction& extraction : extractions)
        CHECK_FALSE(std::filesystem::exists(temp.Path() / extraction.Path));

    const std::vector<AssetID> made = assets.Extract(extractions);
    REQUIRE(made.size() == 2);
    CHECK((made[0] && made[1]));
    CHECK(assets.Database().SubAssetsOf(mesh).size() == 2);
}

TEST_CASE("The new asset menu has every type that can be made new, in the order they were registered", "[asset browser]")
{
    const TempFolder temp;
    ProjectRuntime runtime(GetEngineResources(), [](TypeRegistry& types)
    {
        RegisterEngineTypes(types);
        types.Register<Memo>();
    }, temp.Path());

    std::vector<std::string> labels;
    for (const crimson::editor::asset_tiles::NewEntry& entry : crimson::editor::asset_tiles::NewMenu(runtime.Assets()))
        labels.push_back(entry.Label);

    CHECK(labels == std::vector<std::string>{ "New Shader", "New Material", "New Scene", "New Physics Material", "New Memo" });
}
