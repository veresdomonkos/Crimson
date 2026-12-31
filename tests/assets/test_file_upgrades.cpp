#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include <crimson/assets/asset_builder.hpp>
#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/assets/texture.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/reflection/type_builder.hpp>

#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;

namespace fs = std::filesystem;

namespace
{
    // An asset whose files changed twice
    struct Recipe
    {
        std::string Name;
        float Weight = 0.0f;
        TextureID Image;
    };

    // Version 1 to 2: "title" is now "name"
    void TitleToName(Json& file)
    {
        if (!file.contains("title"))
            return;

        file["name"] = file["title"];
        file.erase("title");
    }

    // Version 2 to 3: "weight" was in grams, and is in kilograms
    void GramsToKilograms(Json& file)
    {
        if (file.contains("weight") && file["weight"].is_number())
            file["weight"] = file["weight"].get<double>() / 1000.0;
    }

    void Describe(AssetBuilder<Recipe>& recipe)
    {
        recipe.Named("test.recipe", "Recipe").File(".recipe").Upgrades({ TitleToName, GramsToKilograms })
            .Export("name", &Recipe::Name)
            .Export("weight", &Recipe::Weight)
            .Export("image", &Recipe::Image);
    }

    // An asset with a step that takes for granted what a file says
    struct Parcel
    {
        float Weight = 0.0f;
        TextureID Image;
    };

    void Describe(AssetBuilder<Parcel>& parcel)
    {
        parcel.Named("test.parcel", "Parcel").File(".parcel")
            .Upgrades({ [](Json& file) { file["weight"] = file.at("weight").get<double>() / 1000.0; } })
            .Export("weight", &Parcel::Weight)
            .Export("image", &Parcel::Image);
    }

    std::string ReadFile(const fs::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }

    // Apart from the fixture, so the files are there before the asset manager looks
    struct ProjectFiles
    {
        TempFolder Temp;

        ProjectFiles() { Temp.Write("image.bmp", ""); }
    };

    struct Fixture : ProjectFiles
    {
        ProjectRuntime Runtime{ GetEngineResources(), [](TypeRegistry& types)
        {
            RegisterEngineTypes(types);
            types.Register<Recipe>();
            types.Register<Parcel>();
        }, Temp.Path() };
        AssetManager& Assets = Runtime.Assets();

        // Loads the recipe that was written to the file since
        TypedAssetID<Recipe> Load(std::string_view path)
        {
            Assets.Refresh();
            return Assets.Load<Recipe>(path);
        }

        // As another start of the editor reads the file
        std::optional<Recipe> LoadAgain(std::string_view path) const
        {
            ProjectRuntime runtime(GetEngineResources(), [](TypeRegistry& types)
            {
                RegisterEngineTypes(types);
                types.Register<Recipe>();
            }, Temp.Path());
            const Recipe* recipe = runtime.Assets().Find(runtime.Assets().Load<Recipe>(path));
            return recipe ? std::optional(*recipe) : std::nullopt;
        }
    };
}

TEST_CASE_METHOD(Fixture, "A file of any older version is read as the newest", "[file upgrades]")
{
    for (const std::string_view text : { R"({ "title": "Bread", "weight": 500 })",
                                         R"({ "version": 1, "title": "Bread", "weight": 500 })",
                                         R"({ "version": 2, "name": "Bread", "weight": 500 })",
                                         R"({ "version": 3, "name": "Bread", "weight": 0.5 })" })
    {
        INFO(text);
        const auto recipe = Assets.ParseAsset<Recipe>(text, "test");
        REQUIRE(recipe);
        CHECK(recipe->Name == "Bread");
        CHECK(recipe->Weight == 0.5f);

        // Saved, it says its version first
        const std::string written = Assets.WriteAsset(*recipe);
        CHECK(written.starts_with("{\n  \"version\": 3,\n  \"name\": \"Bread\""));
        CHECK(Assets.ParseAsset<Recipe>(written, "test")->Weight == 0.5f);
    }
}

TEST_CASE_METHOD(Fixture, "A file of a newer version, or of no version there can be, is refused and left as it is", "[file upgrades]")
{
    const LogCounter errors(LogLevel::Error, "reads up to 3");
    const LogCounter failed(LogLevel::Error, "Failed to load"); // expected, once for each
    int refused = 0;

    // Its image has no id, which would be written into a file that can be read
    for (const std::string_view version : { "4", "0", "-1", "99999999999", "2.5", "\"3\"", "null" })
    {
        INFO(version);
        const std::string text = std::format(R"({{ "version": {}, "name": "Bread", "image": "image.bmp" }})", version);
        const std::string path = std::format("{}.recipe", refused);
        const fs::path file = Temp.Write(path, text);

        CHECK_FALSE(Assets.Find(Load(path)));
        CHECK(ReadFile(file) == text);
        CHECK(errors.Count() == ++refused);
    }
}

TEST_CASE_METHOD(Fixture, "A type whose files never changed has version 1, which they don't say", "[file upgrades]")
{
    CHECK_FALSE(nlohmann::json::parse(Assets.WriteAsset(Material{})).contains("version"));

    const LogCounter unknown(LogLevel::Warn, "isn't known");
    CHECK(Assets.ParseAsset<Material>(R"({ "version": 1 })", "test"));
    CHECK(unknown.Count() == 0);

    // From an editor in which they did
    const LogCounter errors(LogLevel::Error, "'test': it has version 2, and this editor reads up to 1");
    CHECK_FALSE(Assets.ParseAsset<Material>(R"({ "version": 2 })", "test"));
    CHECK(errors.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "A file that a step fails on is refused by name, and left as it is", "[file upgrades]")
{
    constexpr std::string_view kBroken = R"({ "weight": "heavy", "image": "image.bmp" })";
    const LogCounter errors(LogLevel::Error, "Can't read 'broken.parcel'");
    const LogCounter failed(LogLevel::Error, "Failed to load"); // expected

    const fs::path file = Temp.Write("broken.parcel", kBroken);
    Assets.Refresh();
    CHECK_FALSE(Assets.Find(Assets.Load<Parcel>("broken.parcel")));
    CHECK(errors.Count() == 1);

    // Nor when what it refers to moves
    REQUIRE(Assets.Rename(Assets.Database().FindId("image.bmp"), "moved.bmp"));
    CHECK(ReadFile(file) == kBroken);
}

TEST_CASE_METHOD(Fixture, "Loading an old file says once that it is one, and writes nothing until it is saved", "[file upgrades]")
{
    constexpr std::string_view kOld = R"({ "title": "Bread", "weight": 500 })";
    const LogCounter older(LogLevel::Info, "'old.recipe' is of the older version 1");

    const fs::path file = Temp.Write("old.recipe", kOld);
    const TypedAssetID<Recipe> id = Load("old.recipe");
    REQUIRE(id);
    CHECK(older.Count() == 1);
    CHECK(ReadFile(file) == kOld);

    REQUIRE(Assets.Save(id));
    CHECK(nlohmann::json::parse(ReadFile(file)).at("version") == 3);
    CHECK(LoadAgain("old.recipe")->Weight == 0.5f);
    CHECK(older.Count() == 1);
}

TEST_CASE_METHOD(Fixture, "An old file that gets its missing ids is written as the newest version, and not upgraded twice", "[file upgrades]")
{
    const fs::path file = Temp.Write("old.recipe", R"({ "title": "Bread", "weight": 500, "image": "image.bmp" })");
    const TypedAssetID<Recipe> id = Load("old.recipe");
    REQUIRE(id);
    CHECK(Assets.Get(id).Weight == 0.5f);

    const std::string written = ReadFile(file);
    CHECK(written.starts_with("{\n  \"version\": 3,"));
    CHECK(nlohmann::json::parse(written).at("image").contains("guid"));

    const std::optional<Recipe> again = LoadAgain("old.recipe");
    REQUIRE(again);
    CHECK(again->Name == "Bread");
    CHECK(again->Weight == 0.5f);
}

TEST_CASE_METHOD(Fixture, "A moved asset is followed in an old file that isn't loaded, and a newer one is left alone", "[file upgrades]")
{
    const std::string newerText = R"({ "version": 4, "name": "Bread", "image": "image.bmp" })";
    const fs::path old = Temp.Write("old.recipe", R"({ "version": 2, "name": "Bread", "weight": 500, "image": "image.bmp" })");
    const fs::path newer = Temp.Write("newer.recipe", newerText);
    Assets.Refresh();

    REQUIRE(Assets.Rename(Assets.Database().FindId("image.bmp"), "moved.bmp"));

    const nlohmann::json written = nlohmann::json::parse(ReadFile(old));
    CHECK(written.at("version") == 3);
    CHECK(written.at("weight") == 0.5);
    CHECK(written.at("image").at("path") == "moved.bmp");
    CHECK(ReadFile(newer) == newerText);

    CHECK(LoadAgain("old.recipe")->Weight == 0.5f);
}
