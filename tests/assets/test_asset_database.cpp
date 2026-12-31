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

#include <crimson/assets/asset_database.hpp>
#include <crimson/assets/meta_file.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/mesh.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/assets/shader.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/reflection/type_registry.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>

#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace fs = std::filesystem;

constexpr std::string_view kMaterial = R"({ "shader": "engine/shaders/S_Lit.hlsl" })";

// The database never reads what is in a file, so anything stands in for an image
constexpr std::string_view kImage = "not really an image";

// The engine's own types, which every project has
static const TypeRegistry& Types()
{
    static const TypeRegistry types = [] { TypeRegistry registry; RegisterEngineTypes(registry); return registry; }();
    return types;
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

    AssetDatabase database(Types(), temp.Path());
    database.Scan();

    const MaterialID material = database.Find<Material>("a.mat");
    const TextureID texture = database.Find<Texture>("textures/b.PNG");

    REQUIRE(material);
    REQUIRE(texture);
    CHECK(database.GetInfo(material)->Path == "a.mat");
    CHECK(database.GetInfo(texture)->Settings.TryAs<TextureImporter>()->Srgb);
    CHECK(fs::exists(temp.Path() / "a.mat.meta"));
    CHECK(fs::exists(temp.Path() / "textures/b.PNG.meta"));
    CHECK_FALSE(database.FindId("notes.txt"));

    // An id of another type finds nothing
    CHECK_FALSE(database.TryAs<Texture>(material));
    CHECK(database.TryAs<Material>(material));

    // As is for an id that is known to be of the type, so it gives none for what is no asset, and not for another type's
    CHECK_FALSE(database.As<Texture>(AssetID{}));
    CHECK_FALSE(database.As<Texture>(AssetID::Generate()));
    CHECK_FALSE(database.TryAs<Texture>(AssetID::Generate()));

    SECTION("A second database on the folder finds the same ids")
    {
        AssetDatabase reopened(Types(), temp.Path());
        reopened.Scan();

        CHECK(reopened.FindId("a.mat") == AssetID(material));
        CHECK(reopened.FindId("textures/b.PNG") == AssetID(texture));
    }
}

TEST_CASE("A file moved along with its meta between scans keeps its id", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.mat", kMaterial);

    AssetDatabase database(Types(), temp.Path());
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

    AssetDatabase database(Types(), temp.Path());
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
    CHECK(database.GetMissing(id)->Type == &TypeOf<Material>());

    // It stays typed while it is away, for a material to keep it
    CHECK(database.TryAs<Material>(id));
    CHECK_FALSE(database.TryAs<Texture>(id));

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

    AssetDatabase database(Types(), temp.Path());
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

    AssetDatabase database(Types(), temp.Path());
    database.AddEngineResources(GetEngineResources());

    const AssetID id = database.FindId("engine/materials/M_Default.mat");
    REQUIRE(id);

    const AssetInfo* info = database.GetInfo(id);
    REQUIRE(info);
    CHECK(info->ReadOnly);
    CHECK(info->Type == &TypeOf<Material>());
    CHECK(database.GetFilePath(id).empty());

    CHECK(database.GetEmbedded(id));

    const LogCounter errors(LogLevel::Error, "");

    CHECK_FALSE(database.WriteFile(id, kMaterial));
    CHECK_FALSE(database.Rename(id, "renamed.mat"));
    CHECK_FALSE(database.DeleteFile(id));
    CHECK_FALSE(database.SetSettings(id, AnyValue::New(TypeOf<TextureImporter>())));
    CHECK(errors.Count() == 4);

    // A scan leaves them alone, and they are never gone
    const AssetScan scan = database.Scan();
    CHECK(scan.Gone.empty());
    CHECK(database.GetInfo(id));
}

TEST_CASE("The engine's assets are the files the database was given", "[assets]")
{
    const TempFolder temp;

    // Every renamed engine asset it knows is reported as missing
    const LogCounter errors(LogLevel::Error, "which doesn't exist");

    AssetDatabase database(Types(), temp.Path());
    database.AddEngineResources({});

    CHECK(database.EngineResources().empty());
    CHECK_FALSE(database.FindId("engine/materials/M_Default.mat"));
    CHECK(errors.Count() > 0);
}

TEST_CASE("A renamed engine asset is found by its old path and old id", "[assets]")
{
    const TempFolder temp;

    AssetDatabase database(Types(), temp.Path());
    database.AddEngineResources(GetEngineResources());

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

    AssetDatabase database(Types(), temp.Path());
    database.Scan();

    SECTION("CreateFile writes the file and its meta")
    {
        const AssetID id = database.CreateFile("materials/new.mat", TypeOf<Material>(), kMaterial);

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
        const TypeInfo& material = TypeOf<Material>();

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
        const AssetID id = database.CreateFile("a.mat", TypeOf<Material>(), kMaterial);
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
        const AssetID id = database.CreateFile("a.mat", TypeOf<Material>(), kMaterial);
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
        const AssetID id = database.CreateFile("a.png", TypeOf<Texture>(), kImage);
        REQUIRE(id);

        CHECK(database.WriteFile(id, "changed"));
        CHECK(ReadFile(temp.Path() / "a.png") == "changed");

        AnyValue settings = AnyValue::New(TypeOf<TextureImporter>());
        settings.TryAs<TextureImporter>()->Srgb = false;
        CHECK(database.SetSettings(id, std::move(settings)));
        CHECK_FALSE(database.GetInfo(id)->Settings.TryAs<TextureImporter>()->Srgb);

        const std::optional<meta::MetaFile> meta = meta::Read(meta::PathFor(temp.Path() / "a.png"), TypeOf<Texture>(), Types());
        REQUIRE(meta);
        CHECK(meta->Info.Id == id);
        CHECK_FALSE(meta->Settings.value("srgb", true));
    }
}

TEST_CASE("The version changes when what exists does, and not on a lookup", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.mat", kMaterial);

    AssetDatabase database(Types(), temp.Path());

    uint64_t version = database.Version();

    database.Scan();
    CHECK(database.Version() != version);
    version = database.Version();

    const AssetID id = database.FindId("a.mat");
    (void)database.GetInfo(id);
    (void)database.List(TypeOf<Material>());
    (void)database.ListAll();
    (void)database.As<Material>(id);
    CHECK(database.Version() == version);

    const AssetID created = database.CreateFile("b.mat", TypeOf<Material>(), kMaterial);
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

    AssetDatabase database(Types(), temp.Path());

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
        AssetDatabase reopened(Types(), temp.Path());

        CHECK(reopened.Scan().Added.empty());
        CHECK(reopened.FindId("a.mat") == database.FindId("a.mat"));
    }
}

TEST_CASE("A meta's settings are read as their importer's type once every file is known", "[assets]")
{
    const TempFolder temp;

    // The row names a file that is found after the one that has it
    temp.Write("a.obj", "o\n");
    temp.Write("a.obj.meta", R"({ "guid": "00000000-0000-0000-0000-0000000000a1", "type": "Mesh", "importerVersion": 1, "settings": { "flipV": false, "materials": { "plain": "z.mat", "none": null } } })");
    temp.Write("z.mat", kMaterial);

    AssetDatabase database(Types(), temp.Path());
    database.Scan();

    const AssetInfo* mesh = database.GetInfo(database.FindId("a.obj"));
    REQUIRE(mesh);
    REQUIRE(mesh->Settings.TryAs<ObjImporter>());

    const ObjImporter& settings = *mesh->Settings.TryAs<ObjImporter>();
    const MaterialID z = database.Find<Material>("z.mat");
    REQUIRE(z);

    CHECK_FALSE(settings.FlipV);
    CHECK(settings.Materials.at("plain") == z);
    CHECK_FALSE(settings.Materials.at("none"));

    // What the outputs hand out in place of their own
    CHECK(database.Replacement(mesh->Id, "plain") == AssetID(z));
    CHECK(database.Replacement(mesh->Id, "none") == AssetID{});
    CHECK_FALSE(database.Replacement(mesh->Id, "other"));
}

TEST_CASE("A setting that the importer doesn't have is warned about with the name of the meta", "[assets]")
{
    const TempFolder temp;
    temp.Write("models/a.obj", "o\n");
    temp.Write("models/a.obj.meta", R"({ "guid": "00000000-0000-0000-0000-0000000000a1", "type": "Mesh", "importerVersion": 1, "settings": { "flipV": false, "flipU": true } })");

    AssetDatabase database(Types(), temp.Path());

    const LogCounter unknown(LogLevel::Warn, "isn't known, and is lost when the file is saved");
    const LogCounter named(LogLevel::Warn, "'models/a.obj.meta': 'flipU' isn't known");
    database.Scan();

    CHECK(named.Count() == 1);
    CHECK(unknown.Count() == 1);
}

TEST_CASE("A guid in a meta's settings that is written from its path is warned about with the name of the meta", "[assets]")
{
    const TempFolder temp;
    temp.Write("models/a.obj", "o\n");
    temp.Write("models/a.obj.meta", R"({ "guid": "00000000-0000-0000-0000-0000000000a1", "type": "Mesh", "importerVersion": 1, "settings": { "materials": { "plain": { "guid": "00000000-0000-0000-0000-0000000000b2", "path": "z.mat" } } } })");
    temp.Write("z.mat", kMaterial);

    AssetDatabase database(Types(), temp.Path());

    const LogCounter named(LogLevel::Warn, "models/a.obj.meta plain: stale guid, written from path 'z.mat'");
    database.Scan();

    CHECK(named.Count() == 1);
}

TEST_CASE("Settings that can't be read are left empty, and the meta keeps what it says", "[assets]")
{
    const TempFolder temp;
    temp.Write("a.obj", "o\n");
    const std::string written = R"({ "guid": "00000000-0000-0000-0000-0000000000a1", "type": "Mesh", "importerVersion": 1, "settings": { "flipV": "sideways" } })";
    const fs::path meta = temp.Write("a.obj.meta", written);

    AssetDatabase database(Types(), temp.Path());

    const LogCounter errors(LogLevel::Error, "");
    database.Scan();

    const AssetInfo* mesh = database.GetInfo(database.FindId("a.obj"));
    REQUIRE(mesh);
    CHECK_FALSE(mesh->Settings);
    CHECK(errors.Count() > 0);
    CHECK(ReadFile(meta) == written);
}
