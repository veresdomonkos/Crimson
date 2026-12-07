#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <crimson/asset_manager/asset_database.hpp>
#include <crimson/asset_manager/meta_file.hpp>
#include <crimson/asset_manager/importers/material_asset.hpp>
#include <crimson/asset_manager/importers/mesh_asset.hpp>
#include <crimson/asset_manager/importers/scene_asset.hpp>
#include <crimson/asset_manager/importers/shader_asset.hpp>
#include <crimson/asset_manager/importers/texture_asset.hpp>

#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace fs = std::filesystem;

constexpr std::string_view kMaterial = R"({ "shader": "engine/shaders/S_Lit.hlsl" })";

// The database never reads what is in a file, so anything stands in for an image
constexpr std::string_view kImage = "not really an image";

constexpr std::string_view kMaterialExtensions[] = { ".mat" };
constexpr std::string_view kImageExtensions[] = { ".png", ".bmp" };
constexpr std::string_view kShaderExtensions[] = { ".hlsl" };
constexpr std::string_view kMeshExtensions[] = { ".obj" };
constexpr std::string_view kSceneExtensions[] = { ".scene" };

// What a project's files can be, as the manager tells the database when it registers the types
static void AddProjectFileTypes(AssetDatabase& database)
{
    REQUIRE(database.AddFileType(AssetType::Of<MaterialAsset>(), kMaterialExtensions, nlohmann::json::object()));
    REQUIRE(database.AddFileType(AssetType::Of<TextureAsset>(), kImageExtensions, nlohmann::json{ { "srgb", true } }));
}

// And the engine's own, which has one of each, for its resources to be known
static void AddEngineFileTypes(AssetDatabase& database)
{
    AddProjectFileTypes(database);
    REQUIRE(database.AddFileType(AssetType::Of<ShaderAsset>(), kShaderExtensions, nlohmann::json::object()));
    REQUIRE(database.AddFileType(AssetType::Of<MeshAsset>(), kMeshExtensions, nlohmann::json::object()));
    REQUIRE(database.AddFileType(AssetType::Of<SceneAsset>(), kSceneExtensions, nlohmann::json::object()));
}

static std::string ReadFile(const fs::path& file)
{
    std::ifstream stream(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

TEST_CASE("A scan registers the files of the registered types, each with a meta", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.mat", kMaterial);
    temp.Write("textures/b.PNG", kImage);
    temp.Write("notes.txt", "not an asset");

    AssetDatabase database(temp.Path());
    AddProjectFileTypes(database);
    database.Scan();

    const MaterialID material = database.Find<MaterialAsset>("a.mat");
    const TextureID texture = database.Find<TextureAsset>("textures/b.PNG");

    REQUIRE(material);
    REQUIRE(texture);
    CHECK(database.GetInfo(material)->Path == "a.mat");
    CHECK(database.GetInfo(texture)->Settings.value("srgb", false));
    CHECK(fs::exists(temp.Path() / "a.mat.meta"));
    CHECK(fs::exists(temp.Path() / "textures/b.PNG.meta"));
    CHECK_FALSE(database.FindId("notes.txt"));

    // An id of another type finds nothing
    CHECK_FALSE(database.As<TextureAsset>(material));

    SECTION("A second database on the folder finds the same ids")
    {
        AssetDatabase reopened(temp.Path());
        AddProjectFileTypes(reopened);
        reopened.Scan();

        CHECK(reopened.FindId("a.mat") == AssetID(material));
        CHECK(reopened.FindId("textures/b.PNG") == AssetID(texture));
    }
}

TEST_CASE("A file type that is taken is refused, with none of its extensions added", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.png", kImage);

    AssetDatabase database(temp.Path());
    REQUIRE(database.AddFileType(AssetType::Of<MaterialAsset>(), kMaterialExtensions, nlohmann::json::object()));

    constexpr std::string_view extensions[] = { ".png", ".mat" };
    const LogCounter errors(LogLevel::Error, ".mat files have a format already");

    CHECK_FALSE(database.AddFileType(AssetType::Of<TextureAsset>(), extensions, nlohmann::json::object()));
    CHECK(errors.Count() == 1);

    database.Scan();
    CHECK_FALSE(database.FindId("a.png"));
}

TEST_CASE("A file moved along with its meta between scans keeps its id", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.mat", kMaterial);

    AssetDatabase database(temp.Path());
    AddProjectFileTypes(database);
    database.Scan();

    const AssetID id = database.FindId("a.mat");
    REQUIRE(id);

    fs::create_directories(temp.Path() / "moved");
    fs::rename(temp.Path() / "a.mat", temp.Path() / "moved/a.mat");
    fs::rename(temp.Path() / "a.mat.meta", temp.Path() / "moved/a.mat.meta");

    const AssetScan scan = database.Scan();

    CHECK(scan.Gone.empty());
    REQUIRE(scan.Moved.size() == 1);
    CHECK(scan.Moved.at("a.mat") == id);
    CHECK(database.FindId("moved/a.mat") == id);
    CHECK_FALSE(database.FindId("a.mat"));
}

TEST_CASE("An asset whose file is gone is known until it is removed, then missing", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.mat", kMaterial);

    AssetDatabase database(temp.Path());
    AddProjectFileTypes(database);
    database.Scan();

    const AssetID id = database.FindId("a.mat");
    REQUIRE(id);

    fs::remove(temp.Path() / "a.mat");
    const std::string meta = ReadFile(temp.Path() / "a.mat.meta");
    fs::remove(temp.Path() / "a.mat.meta");

    const AssetScan scan = database.Scan();

    CHECK(scan.Gone == std::vector<AssetID>{ id });
    CHECK(scan.Moved.empty());
    CHECK(database.GetInfo(id));
    CHECK_FALSE(database.IsMissing(id));

    database.Remove(scan.Gone);

    CHECK_FALSE(database.GetInfo(id));
    CHECK_FALSE(database.FindId("a.mat"));
    REQUIRE(database.IsMissing(id));
    REQUIRE(database.GetMissing(id));
    CHECK(database.GetMissing(id)->Path == "a.mat");
    CHECK(database.GetMissing(id)->Type.Is<MaterialAsset>());

    // It stays typed while it is away, for a material to keep it
    CHECK(database.As<MaterialAsset>(id));
    CHECK_FALSE(database.As<TextureAsset>(id));

    SECTION("It is known again, with the same id, once its file and meta are back")
    {
        temp.Write("a.mat", kMaterial);
        temp.Write("a.mat.meta", meta);

        database.Scan();

        CHECK(database.FindId("a.mat") == id);
        CHECK(database.GetInfo(id));
        CHECK_FALSE(database.IsMissing(id));
    }
}

TEST_CASE("A file copied along with its meta gets a new id, and the original keeps its own", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.mat", kMaterial);

    AssetDatabase database(temp.Path());
    AddProjectFileTypes(database);
    database.Scan();

    const AssetID original = database.FindId("a.mat");

    fs::copy_file(temp.Path() / "a.mat", temp.Path() / "b.mat");
    fs::copy_file(temp.Path() / "a.mat.meta", temp.Path() / "b.mat.meta");

    const LogCounter warnings(LogLevel::Warn, "has the same id as a.mat");
    const AssetScan scan = database.Scan();

    CHECK(warnings.Count() == 1);
    CHECK(scan.Gone.empty());
    CHECK(scan.Moved.empty());
    CHECK(database.FindId("a.mat") == original);
    CHECK(database.FindId("b.mat"));
    CHECK(database.FindId("b.mat") != original);
}

TEST_CASE("The engine's files are read-only and can't be changed", "[assets]")
{
    const TempFolder temp;

    AssetDatabase database(temp.Path());
    AddEngineFileTypes(database);
    database.AddEngineResources();

    const AssetID id = database.FindId("engine/materials/M_Default.mat");
    REQUIRE(id);

    const AssetInfo* info = database.GetInfo(id);
    REQUIRE(info);
    CHECK(info->ReadOnly);
    CHECK(info->Type.Is<MaterialAsset>());
    CHECK(database.GetFilePath(id).empty());

    const std::optional<AssetSource> source = database.Source(id);
    REQUIRE(source);
    CHECK(source->Embedded);
    CHECK(source->File.empty());

    const LogCounter errors(LogLevel::Error, "");

    CHECK_FALSE(database.WriteFile(id, kMaterial));
    CHECK_FALSE(database.Rename(id, "renamed.mat"));
    CHECK_FALSE(database.DeleteFile(id));
    CHECK_FALSE(database.SetSettings(id, nlohmann::json::object()));
    CHECK(errors.Count() == 4);

    // A scan leaves them alone, and they are never gone
    const AssetScan scan = database.Scan();
    CHECK(scan.Gone.empty());
    CHECK(database.GetInfo(id));
}

TEST_CASE("A renamed engine asset is found by its old path and old id", "[assets]")
{
    const TempFolder temp;

    AssetDatabase database(temp.Path());
    AddEngineFileTypes(database);
    database.AddEngineResources();

    const AssetID now = database.FindId("engine/materials/M_Default.mat");
    REQUIRE(now);

    CHECK(database.FindId("engine/materials/default.mat") == now);
    CHECK(database.RenamedEnginePaths().at("engine/materials/default.mat") == now);

    // The id a scene saved with the old path got
    const AssetID old = AssetID::FromName(kAssetPathNamespace, "engine/materials/default.mat");
    CHECK_FALSE(database.GetInfo(old));
    CHECK(database.Redirect(old) == now);

    // Any other id stays
    CHECK(database.Redirect(now) == now);
    const AssetID other = AssetID::Generate();
    CHECK(database.Redirect(other) == other);
}

TEST_CASE("File operations write files with their metas, and keep to the rules", "[assets]")
{
    const TempFolder temp;

    AssetDatabase database(temp.Path());
    AddProjectFileTypes(database);
    database.Scan();

    SECTION("CreateFile writes the file and its meta")
    {
        const AssetID id = database.CreateFile("materials/new.mat", AssetType::Of<MaterialAsset>(), kMaterial);

        REQUIRE(id);
        CHECK(database.FindId("materials/new.mat") == id);
        CHECK(ReadFile(temp.Path() / "materials/new.mat") == kMaterial);
        CHECK(fs::exists(temp.Path() / "materials/new.mat.meta"));
    }

    SECTION("CreateFile refuses a path it can't use")
    {
        temp.Write("taken.mat", kMaterial);
        database.Scan();

        const LogCounter errors(LogLevel::Error, "");
        const AssetType material = AssetType::Of<MaterialAsset>();

        CHECK_FALSE(database.CanCreate("engine/new.mat", material));
        CHECK_FALSE(database.CanCreate("../outside.mat", material));
        CHECK_FALSE(database.CanCreate("taken.mat", material));
        CHECK_FALSE(database.CanCreate("new.png", material));
        CHECK_FALSE(database.CanCreate("", material));
        CHECK(errors.Count() == 5);

        CHECK_FALSE(database.CreateFile("engine/new.mat", material, kMaterial));
        CHECK_FALSE(fs::exists(temp.Path() / "engine"));
        CHECK(database.CanCreate("fine.mat", material));
    }

    SECTION("Rename moves the file and its meta, and keeps its extension")
    {
        const AssetID id = database.CreateFile("a.mat", AssetType::Of<MaterialAsset>(), kMaterial);
        REQUIRE(id);

        {
            const LogCounter errors(LogLevel::Error, "change the type");
            CHECK_FALSE(database.Rename(id, "a.png"));
            CHECK(errors.Count() == 1);
        }

        REQUIRE(database.Rename(id, "moved/b.mat"));

        CHECK(database.FindId("moved/b.mat") == id);
        CHECK_FALSE(database.FindId("a.mat"));
        CHECK(database.GetInfo(id)->Path == "moved/b.mat");
        CHECK(fs::exists(temp.Path() / "moved/b.mat"));
        CHECK(fs::exists(temp.Path() / "moved/b.mat.meta"));
        CHECK_FALSE(fs::exists(temp.Path() / "a.mat"));
        CHECK_FALSE(fs::exists(temp.Path() / "a.mat.meta"));
    }

    SECTION("DeleteFile removes the file and its meta, and the asset stays known until Remove")
    {
        const AssetID id = database.CreateFile("a.mat", AssetType::Of<MaterialAsset>(), kMaterial);
        REQUIRE(id);

        REQUIRE(database.DeleteFile(id));

        CHECK_FALSE(fs::exists(temp.Path() / "a.mat"));
        CHECK_FALSE(fs::exists(temp.Path() / "a.mat.meta"));
        CHECK(database.GetInfo(id));

        const std::array removed = { id };
        database.Remove(removed);

        CHECK_FALSE(database.GetInfo(id));
        CHECK(database.IsMissing(id));
    }

    SECTION("WriteFile and SetSettings write what they are given")
    {
        const AssetID id = database.CreateFile("a.png", AssetType::Of<TextureAsset>(), kImage);
        REQUIRE(id);

        CHECK(database.WriteFile(id, "changed"));
        CHECK(ReadFile(temp.Path() / "a.png") == "changed");

        CHECK(database.SetSettings(id, nlohmann::json{ { "srgb", false } }));
        CHECK_FALSE(database.GetInfo(id)->Settings.value("srgb", true));

        const std::optional<AssetInfo> meta = meta::Read(meta::PathFor(temp.Path() / "a.png"), AssetType::Of<TextureAsset>());
        REQUIRE(meta);
        CHECK(meta->Id == id);
        CHECK_FALSE(meta->Settings.value("srgb", true));
    }
}

TEST_CASE("The version changes when what exists does, and not on a lookup", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.mat", kMaterial);

    AssetDatabase database(temp.Path());
    AddProjectFileTypes(database);

    uint64_t version = database.Version();

    database.Scan();
    CHECK(database.Version() != version);
    version = database.Version();

    const AssetID id = database.FindId("a.mat");
    (void)database.GetInfo(id);
    (void)database.List(AssetType::Of<MaterialAsset>());
    (void)database.ListAll();
    (void)database.As<MaterialAsset>(id);
    CHECK(database.Version() == version);

    const AssetID created = database.CreateFile("b.mat", AssetType::Of<MaterialAsset>(), kMaterial);
    REQUIRE(created);
    CHECK(database.Version() != version);
    version = database.Version();

    REQUIRE(database.Rename(created, "c.mat"));
    CHECK(database.Version() != version);
    version = database.Version();

    const std::array removed = { created };
    database.Remove(removed);
    CHECK(database.Version() != version);
}

static bool Contains(const std::vector<AssetID>& ids, AssetID id)
{
    return std::ranges::find(ids, id) != ids.end();
}

TEST_CASE("A scan reports the assets it gave a new id", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.mat", kMaterial);
    temp.Write("textures/b.png", kImage);

    AssetDatabase database(temp.Path());
    AddProjectFileTypes(database);

    const AssetScan first = database.Scan();
    REQUIRE(first.Added.size() == 2);
    CHECK(Contains(first.Added, database.FindId("a.mat")));
    CHECK(Contains(first.Added, database.FindId("textures/b.png")));

    SECTION("Nothing changed")
    {
        CHECK(database.Scan().Added.empty());
    }

    SECTION("A new file")
    {
        temp.Write("c.mat", kMaterial);

        const AssetScan scan = database.Scan();
        REQUIRE(scan.Added.size() == 1);
        CHECK(scan.Added[0] == database.FindId("c.mat"));
    }

    SECTION("A file moved with its meta, and one whose meta was deleted, keep their ids")
    {
        fs::create_directories(temp.Path() / "moved");
        fs::rename(temp.Path() / "a.mat", temp.Path() / "moved/a.mat");
        fs::rename(temp.Path() / "a.mat.meta", temp.Path() / "moved/a.mat.meta");
        fs::remove(temp.Path() / "textures/b.png.meta");

        const AssetID image = database.FindId("textures/b.png");

        const AssetScan scan = database.Scan();
        CHECK(scan.Added.empty());
        CHECK(database.FindId("textures/b.png") == image);
    }

    SECTION("A copy with its meta is a new asset")
    {
        fs::copy_file(temp.Path() / "a.mat", temp.Path() / "b.mat");
        fs::copy_file(temp.Path() / "a.mat.meta", temp.Path() / "b.mat.meta");

        const AssetScan scan = database.Scan();
        REQUIRE(scan.Added.size() == 1);
        CHECK(scan.Added[0] == database.FindId("b.mat"));
    }

    SECTION("A file that already has its meta is not new to the project")
    {
        AssetDatabase reopened(temp.Path());
        AddProjectFileTypes(reopened);

        CHECK(reopened.Scan().Added.empty());
        CHECK(reopened.FindId("a.mat") == database.FindId("a.mat"));
    }
}

TEST_CASE("Companions are kept in the meta, and only when there are some", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.mat", kMaterial);
    temp.Write("b.mat", kMaterial);

    AssetDatabase database(temp.Path());
    AddProjectFileTypes(database);
    database.Scan();

    const AssetID a = database.FindId("a.mat");
    const AssetID b = database.FindId("b.mat");
    const std::string plainMeta = ReadFile(temp.Path() / "a.mat.meta");

    CHECK_FALSE(plainMeta.contains("companions"));
    CHECK(database.GetInfo(a)->Companions.empty());
    CHECK_FALSE(database.GetInfo(a)->Companion("one"));

    const uint64_t version = database.Version();
    REQUIRE(database.SetCompanions(a, { { "one", b } }));
    CHECK(database.Version() == version);
    CHECK(database.GetInfo(a)->Companion("one") == b);

    SECTION("A new database reads them back")
    {
        AssetDatabase reopened(temp.Path());
        AddProjectFileTypes(reopened);
        reopened.Scan();

        const AssetInfo* info = reopened.GetInfo(a);
        REQUIRE(info);
        REQUIRE(info->Companions.size() == 1);
        CHECK(info->Companions[0].Name == "one");
        CHECK(info->Companions[0].Id == b);
    }

    SECTION("Changing the settings keeps them")
    {
        REQUIRE(database.SetSettings(a, nlohmann::json{ { "x", 1 } }));
        CHECK(database.GetInfo(a)->Companion("one") == b);

        const std::optional<AssetInfo> written = meta::Read(temp.Path() / "a.mat.meta", AssetType::Of<MaterialAsset>());
        REQUIRE(written);
        CHECK(written->Companion("one") == b);
        CHECK(written->Settings.at("x") == 1);
    }

    SECTION("None, and the meta is as it was")
    {
        REQUIRE(database.SetCompanions(a, {}));
        CHECK(ReadFile(temp.Path() / "a.mat.meta") == plainMeta);
    }

    SECTION("An entry with no guid is skipped, and the asset keeps its id")
    {
        nlohmann::json meta = nlohmann::json::parse(ReadFile(temp.Path() / "a.mat.meta"));
        meta["companions"] = nlohmann::json::array({ { { "name", "broken" } }, { { "name", "fine" }, { "guid", b.ToString() } } });
        temp.Write("a.mat.meta", meta.dump(2));

        const LogCounter warnings(LogLevel::Warn, "Skipped a companion");

        AssetDatabase reopened(temp.Path());
        AddProjectFileTypes(reopened);
        reopened.Scan();

        CHECK(warnings.Count() == 1);
        CHECK(reopened.FindId("a.mat") == a);

        const AssetInfo* info = reopened.GetInfo(a);
        REQUIRE(info);
        REQUIRE(info->Companions.size() == 1);
        CHECK(info->Companions[0].Name == "fine");
    }

    SECTION("An engine asset's are refused")
    {
        AssetDatabase engine(temp.Path());
        AddEngineFileTypes(engine);
        engine.AddEngineResources();

        const LogCounter errors(LogLevel::Error, "can't be changed");
        CHECK_FALSE(engine.SetCompanions(engine.FindId("engine/materials/M_Default.mat"), { { "one", b } }));
        CHECK(errors.Count() == 1);
    }
}
