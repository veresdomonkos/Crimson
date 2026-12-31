#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/project/project_runtime.hpp>
#include <crimson/assets/material.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/core/log.hpp>
#include <crimson/scene/project/project.hpp>
#include <crimson/scene/project/project_settings.hpp>
#include <crimson/scene/project/shader_includes.hpp>
#include <crimson/engine_resources/engine_resources.hpp>
#include <crimson/bootstrap/engine.hpp>

#include "support/fake_gpu.hpp"
#include "support/log_counter.hpp"
#include "support/temp_folder.hpp"

#ifdef _WIN32
    #include <windows.h>
#endif

using namespace crimson;
using crimson::tests::FakeGpuResourceManager;
using crimson::tests::LogCounter;
using crimson::tests::TempFolder;
using Catch::Matchers::ContainsSubstring;

namespace fs = std::filesystem;

static std::string ReadFile(const fs::path& file)
{
    std::ifstream stream(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

static void WriteFile(const fs::path& file, std::string_view text)
{
    std::ofstream(file, std::ios::binary) << text;
}

TEST_CASE("Creating a project makes the folder, the file and the assets folder", "[project]")
{
    const TempFolder temp;

    const auto project = Project::Create(temp.Path(), "Game");

    REQUIRE(project);
    CHECK(project->Name() == "Game");
    CHECK(project->Root() == (temp.Path() / "Game").lexically_normal());
    CHECK(fs::is_regular_file(project->Root() / Project::kFileName));
    CHECK(fs::is_directory(project->AssetsDir()));
}

TEST_CASE("A created project can be loaded again", "[project]")
{
    const TempFolder temp;
    const fs::path root = Project::Create(temp.Path(), "Game")->Root();

    // The suffix is what varies, as the temp folder is a new one for each value
    const std::string suffix = GENERATE(as<std::string>{}, "", "/project.crimson", "/");

    const auto loaded = Project::Load(root.string() + suffix);

    CAPTURE(suffix);
    REQUIRE(loaded);
    CHECK(loaded->Name() == "Game");
    CHECK(loaded->Root() == root);
}

TEST_CASE("Creating a project works with non-ASCII names", "[project]")
{
    const TempFolder temp;
    const std::string name = "J\xC3\xA1t\xC3\xA9k";

    const auto created = Project::Create(temp.Path(), name);
    REQUIRE(created);

    const auto loaded = Project::Load(created->Root());
    REQUIRE(loaded);
    CHECK(loaded->Name() == name);
}

TEST_CASE("Creating a project refuses a folder that has something in it", "[project]")
{
    const TempFolder temp;
    temp.Write("Game/precious.txt", "keep me");

    const auto project = Project::Create(temp.Path(), "Game");

    REQUIRE_FALSE(project);
    CHECK_THAT(project.error(), ContainsSubstring("isn't empty"));
    CHECK(fs::exists(temp.Path() / "Game" / "precious.txt"));
    CHECK_FALSE(fs::exists(temp.Path() / "Game" / Project::kFileName));
}

TEST_CASE("Creating a project can use an existing empty folder", "[project]")
{
    const TempFolder temp;
    fs::create_directories(temp.Path() / "Game");

    CHECK(Project::Create(temp.Path(), "Game"));
}

TEST_CASE("Loading explains what is wrong", "[project]")
{
    const TempFolder temp;

    SECTION("No project file")
    {
        const auto project = Project::Load(temp.Path());
        REQUIRE_FALSE(project);
        CHECK_THAT(project.error(), ContainsSubstring("No project.crimson"));
    }

    SECTION("A folder that doesn't exist")
    {
        CHECK_FALSE(Project::Load(temp.Path() / "nothing" / "here"));
    }

    SECTION("Broken JSON")
    {
        temp.Write(Project::kFileName, "{ not json");
        const auto project = Project::Load(temp.Path());
        REQUIRE_FALSE(project);
        CHECK_THAT(project.error(), ContainsSubstring("Invalid"));
    }

    SECTION("No name")
    {
        temp.Write(Project::kFileName, R"({ "version": 1 })");
        CHECK_FALSE(Project::Load(temp.Path()));
    }

    SECTION("A newer version than the engine knows")
    {
        temp.Write(Project::kFileName, R"({ "name": "Future", "version": 999 })");
        const auto project = Project::Load(temp.Path());
        REQUIRE_FALSE(project);
        CHECK_THAT(project.error(), ContainsSubstring("Unsupported"));
    }
}

TEST_CASE("Project names have to work as folder names", "[project]")
{
    SECTION("Accepted")
    {
        const std::string name = GENERATE("Game", "My Game", "game-2_final", "con1", "a.b", "J\xC3\xA1t\xC3\xA9k");
        CAPTURE(name);
        CHECK(Project::ValidateName(name).empty());
    }

    SECTION("Rejected")
    {
        const std::string name = GENERATE("", "a/b", "a\\b", "a:b", "a*b", "a?b", "a\"b", "a<b", "a>b", "a|b", "tab\tname", "dot.", "space ", " space", "CON", "con", "NUL", "COM1", "lpt9");
        CAPTURE(name);
        CHECK_FALSE(Project::ValidateName(name).empty());
    }
}

TEST_CASE("Creating a project validates its name", "[project]")
{
    const TempFolder temp;

    CHECK_FALSE(Project::Create(temp.Path(), "../escape"));
    CHECK_FALSE(fs::exists(temp.Path().parent_path() / "escape"));
}

TEST_CASE("Projects get copies of the engine's shader headers for code editors", "[project]")
{
    const TempFolder temp;
    const auto project = Project::Create(temp.Path(), "Game");
    REQUIRE(project);

    const fs::path folder = project->DataDir() / "shader_includes";
    const fs::path config = project->Root() / "shadertoolsconfig.json";

    const auto readConfig = [&] { return nlohmann::json::parse(ReadFile(config)); };

    SECTION("The headers, and the config pointing at them")
    {
        ExportShaderIncludes(*project, GetEngineResources());

        const EmbeddedFile* bindings = FindEmbeddedFile(GetEngineResources(), "shaders/crimson/bindings.hlsli");
        REQUIRE(bindings);
        CHECK(ReadFile(folder / "crimson/bindings.hlsli") == bindings->Text());
        CHECK(fs::exists(folder / "crimson/lighting.hlsli"));

        // Shaders are assets, not headers
        CHECK_FALSE(fs::exists(folder / "S_Lit.hlsl"));
        CHECK_FALSE(fs::exists(folder / "internal"));

        CHECK(readConfig().at("hlsl.additionalIncludeDirectories") == nlohmann::json::array({ ".crimson/shader_includes" }));
    }

    SECTION("Out of date and leftover copies are fixed, and the config isn't added to twice")
    {
        ExportShaderIncludes(*project, GetEngineResources());
        WriteFile(folder / "crimson/bindings.hlsli", "changed");
        WriteFile(folder / "crimson/gone.hlsli", "no longer in the engine");

        ExportShaderIncludes(*project, GetEngineResources());

        CHECK(ReadFile(folder / "crimson/bindings.hlsli") != "changed");
        CHECK_FALSE(fs::exists(folder / "crimson/gone.hlsli"));
        CHECK(readConfig().at("hlsl.additionalIncludeDirectories").size() == 1);
    }

    SECTION("A config the user made keeps what is in it")
    {
        WriteFile(config, R"({ "hlsl.preprocessorDefinitions": { "MINE": "1" }, "hlsl.additionalIncludeDirectories": [ "mine" ] })");

        ExportShaderIncludes(*project, GetEngineResources());

        const nlohmann::json json = readConfig();
        CHECK(json.at("hlsl.preprocessorDefinitions").at("MINE") == "1");
        CHECK(json.at("hlsl.additionalIncludeDirectories") == nlohmann::json::array({ "mine", ".crimson/shader_includes" }));
    }

    SECTION("A config that isn't JSON is left alone")
    {
        WriteFile(config, "not json");

        ExportShaderIncludes(*project, GetEngineResources());

        CHECK(ReadFile(config) == "not json");
        CHECK(fs::exists(folder / "crimson/bindings.hlsli"));
    }
}

TEST_CASE("The data folder is made when needed, and hidden on Windows", "[project]")
{
    const TempFolder temp;
    const auto project = Project::Create(temp.Path(), "Game");
    REQUIRE(project);

    CHECK_FALSE(fs::exists(project->DataDir()));
    REQUIRE(project->EnsureDataDir());
    CHECK(fs::is_directory(project->DataDir()));

#ifdef _WIN32
    const DWORD attributes = GetFileAttributesW(project->DataDir().c_str());
    REQUIRE(attributes != INVALID_FILE_ATTRIBUTES);
    CHECK((attributes & FILE_ATTRIBUTE_HIDDEN) != 0);
#endif

    // Again on a folder that is already there
    CHECK(project->EnsureDataDir());
}

TEST_CASE("A project's settings section is kept as it was written", "[project]")
{
    const TempFolder temp;
    auto project = Project::Create(temp.Path(), "Game");
    REQUIRE(project);

    const fs::path file = project->Root() / Project::kFileName;
    const nlohmann::ordered_json scene = { { "mainScene", { { "guid", "3d2215de-4684-4f85-b18d-c0fb98cd2d47" }, { "path", "scenes/demo.scene" } } } };

    SECTION("A new project has none")
    {
        CHECK(project->GetSettings().empty());
        CHECK_FALSE(nlohmann::json::parse(ReadFile(file)).contains("settings"));
    }

    SECTION("They are written under settings, and loaded again")
    {
        REQUIRE(project->SetSettings(scene));

        const nlohmann::ordered_json json = nlohmann::ordered_json::parse(ReadFile(file));
        CHECK(json.at("version") == 1);
        CHECK(json.at("settings") == scene);

        const auto loaded = Project::Load(project->Root());
        REQUIRE(loaded);
        CHECK(loaded->GetSettings() == scene);
    }

    SECTION("An empty object removes the key")
    {
        REQUIRE(project->SetSettings(scene));
        REQUIRE(project->SetSettings(nlohmann::ordered_json::object()));

        CHECK(project->GetSettings().empty());
        CHECK_FALSE(nlohmann::json::parse(ReadFile(file)).contains("settings"));
    }

    SECTION("A path-only value is written as it is")
    {
        const nlohmann::ordered_json pathOnly = { { "mainScene", "scenes/demo.scene" } };
        REQUIRE(project->SetSettings(pathOnly));

        CHECK(nlohmann::ordered_json::parse(ReadFile(file)).at("settings") == pathOnly);

        const auto loaded = Project::Load(project->Root());
        REQUIRE(loaded);
        CHECK(loaded->GetSettings() == pathOnly);
    }

    SECTION("A hand-written section is loaded")
    {
        temp.Write("Game/project.crimson", R"({ "name": "Game", "version": 1,
            "settings": { "mainScene": { "guid": "3d2215de-4684-4f85-b18d-c0fb98cd2d47", "path": "scenes/demo.scene" } } })");

        const auto loaded = Project::Load(project->Root());
        REQUIRE(loaded);
        CHECK(loaded->GetSettings() == scene);
    }

    SECTION("One that isn't an object is none, and doesn't stop the project from opening")
    {
        const std::string_view text = GENERATE(as<std::string_view>{},
            R"({ "name": "Game", "version": 1, "settings": 42 })",
            R"({ "name": "Game", "version": 1, "settings": [ "a" ] })");
        CAPTURE(text);
        temp.Write("Game/project.crimson", text);

        const auto loaded = Project::Load(project->Root());
        REQUIRE(loaded);
        CHECK(loaded->GetSettings().is_object());
        CHECK(loaded->GetSettings().empty());
    }

    SECTION("A file that can't be written keeps the old settings")
    {
        REQUIRE(project->SetSettings(scene));

        // A folder where the project file is makes the write fail on every platform
        fs::remove(file);
        fs::create_directory(file);

        CHECK_FALSE(project->SetSettings(nlohmann::ordered_json::object()));
        CHECK(project->GetSettings() == scene);
    }
}

TEST_CASE("Project settings are read through the assets", "[project]")
{
    const TempFolder temp;
    temp.Write("scenes/level.scene", R"({ "version": 1, "entities": [ { "name": "A" } ] })");
    temp.Write("materials/a.mat", R"({ "shader": "engine/shaders/S_Lit.hlsl" })");

    FakeGpuResourceManager gpu;
    ProjectRuntime assetsRuntime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    AssetManager& assets = assetsRuntime.Assets();

    const SceneID level = assets.Database().Find<SceneAsset>("scenes/level.scene");
    REQUIRE(level);

    const auto section = [](const AssetID id, std::string_view path)
    {
        return nlohmann::ordered_json{ { "mainScene", { { "guid", id.ToString() }, { "path", path } } } };
    };

    SECTION("An existing reference gives its scene, and is written as it was")
    {
        const nlohmann::ordered_json written = section(level, "scenes/level.scene");

        const LogCounter warnings(LogLevel::Warn, "main scene");
        const ProjectSettings settings = project_settings::Read(written, assets.Database());

        CHECK(settings.MainScene == level);
        CHECK(warnings.Count() == 0);
        CHECK(project_settings::Write(settings, assets.Database()) == written);
    }

    SECTION("A stale guid is found by the path, and written with the real one")
    {
        const LogCounter warnings(LogLevel::Warn, "stale guid");
        const ProjectSettings settings = project_settings::Read(section(AssetID::Generate(), "scenes/level.scene"), assets.Database());

        CHECK(settings.MainScene == level);
        CHECK(warnings.Count() == 1);
        CHECK(project_settings::Write(settings, assets.Database()) == section(level, "scenes/level.scene"));
    }

    SECTION("A path alone to a scene that is there is written with its guid")
    {
        const ProjectSettings settings = project_settings::Read({ { "mainScene", "scenes/level.scene" } }, assets.Database());

        CHECK(settings.MainScene == level);
        CHECK(project_settings::Write(settings, assets.Database()) == section(level, "scenes/level.scene"));
    }

    SECTION("An unreadable guid warns, and is written from the path")
    {
        const nlohmann::ordered_json guid = GENERATE(nlohmann::ordered_json("not a guid"), nlohmann::ordered_json(42));

        const LogCounter warnings(LogLevel::Warn, "unreadable guid");
        const ProjectSettings settings = project_settings::Read({ { "mainScene", { { "guid", guid }, { "path", "scenes/level.scene" } } } }, assets.Database());

        CHECK(settings.MainScene == level);
        CHECK(warnings.Count() == 1);
        CHECK(project_settings::Write(settings, assets.Database()) == section(level, "scenes/level.scene"));
    }

    SECTION("An unreadable guid to a missing scene is kept by its path")
    {
        const LogCounter warnings(LogLevel::Warn, "unreadable guid");
        const ProjectSettings settings = project_settings::Read({ { "mainScene", { { "guid", "not a guid" }, { "path", "scenes/gone.scene" } } } }, assets.Database());

        CHECK(warnings.Count() == 1);
        REQUIRE(settings.MainScene);
        REQUIRE(assets.Database().GetMissing(settings.MainScene));
        CHECK(assets.Database().GetMissing(settings.MainScene)->PathOnly);
    }

    SECTION("A scene that isn't there is kept as missing, and written back as it was")
    {
        const nlohmann::ordered_json written = section(AssetID::Generate(), "scenes/gone.scene");

        const LogCounter warnings(LogLevel::Warn, "is missing");
        const ProjectSettings settings = project_settings::Read(written, assets.Database());

        REQUIRE(settings.MainScene);
        CHECK(settings.MainScene != level);
        CHECK(assets.Database().IsMissing(settings.MainScene));
        REQUIRE(assets.Database().GetMissing(settings.MainScene));
        CHECK(assets.Database().GetMissing(settings.MainScene)->Type == &TypeOf<SceneAsset>());
        CHECK(warnings.Count() == 1);

        // Said once, not each time the assets change
        CHECK(project_settings::Read(written, assets.Database()).MainScene == settings.MainScene);
        CHECK(warnings.Count() == 1);

        CHECK(project_settings::Write(settings, assets.Database()) == written);
    }

    SECTION("A path alone is kept as missing, and written as a path")
    {
        const nlohmann::ordered_json written = { { "mainScene", "scenes/gone.scene" } };
        const ProjectSettings settings = project_settings::Read(written, assets.Database());

        REQUIRE(settings.MainScene);
        REQUIRE(assets.Database().GetMissing(settings.MainScene));
        CHECK(assets.Database().GetMissing(settings.MainScene)->PathOnly);
        CHECK(project_settings::Write(settings, assets.Database()) == written);
    }

    SECTION("A moved scene is written with its new path")
    {
        const ProjectSettings settings = project_settings::Read(section(level, "scenes/level.scene"), assets.Database());
        REQUIRE(assets.Rename(level, "scenes/moved.scene"));

        CHECK(project_settings::Write(settings, assets.Database()) == section(level, "scenes/moved.scene"));
    }

    SECTION("An asset of another type is none, with a warning")
    {
        const MaterialID material = assets.Database().Find<Material>("materials/a.mat");
        REQUIRE(material);

        const LogCounter warnings(LogLevel::Warn, "isn't a");
        const ProjectSettings settings = project_settings::Read(section(material, "materials/a.mat"), assets.Database());

        CHECK_FALSE(settings.MainScene);
        CHECK(warnings.Count() == 1);
    }

    SECTION("What can't be read is no scene and the default actions")
    {
        const nlohmann::ordered_json text = GENERATE(
            nlohmann::ordered_json{ { "mainScene", 42 } },
            nlohmann::ordered_json{ { "mainScene", nullptr } },
            nlohmann::ordered_json::object(),
            nlohmann::ordered_json(42),
            nlohmann::ordered_json::array({ "a" }),
            nlohmann::ordered_json());
        CAPTURE(text.dump());

        ProjectSettings settings;
        REQUIRE_NOTHROW(settings = project_settings::Read(text, assets.Database()));

        CHECK_FALSE(settings.MainScene);
        CHECK(project_settings::Write(settings, assets.Database()) == nlohmann::ordered_json::object());
    }
}

TEST_CASE("A project starts with the default input actions, until its file says others", "[project]")
{
    const TempFolder temp;
    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    const AssetDatabase& assets = runtime.Assets().Database();

    const auto project = Project::Create(temp.Path(), "Game");
    REQUIRE(project);

    ProjectSettings settings = project_settings::Read(project->GetSettings(), assets);
    REQUIRE(settings.Input->Maps.size() == 1);

    std::vector<std::string> names;
    for (const InputAction& action : settings.Input->Maps[0].Actions)
        names.push_back(action.Name);
    CHECK(names == std::vector<std::string>{ "Move", "Look", "Jump", "Grab" });

    // One that was emptied stays empty
    settings.Input = InputActions{};
    CHECK(project_settings::Read(project_settings::Write(settings, assets), assets).Input->Maps.empty());
}

TEST_CASE("Input actions and a player's bindings are read back as they were written", "[project]")
{
    InputActions actions = input_actions::Starter();
    actions.Maps[0].OnAtStart = false;
    actions.Maps[0].Actions[1].MouseSpeed = 0.25f;
    actions.Maps[0].Actions.push_back({ .Id = ActionID::Generate(), .Name = "Lean", .Kind = ActionKind::Axis,
                                        .KeyboardMouse = { { KeyPosition::Q, ActionPart::Negative }, { MouseButton::Forward, ActionPart::Positive } },
                                        .Gamepad = { { GamepadStickAxis::RightX }, { GamepadButton::LeftTrigger, ActionPart::Negative } } });

    CHECK(input_actions::Read(input_actions::Write(actions)) == actions);

    PlayerBindings player;
    player.Actions[default_actions::kJump.Id].KeyboardMouse = { { KeyPosition::Enter } };
    player.Actions[default_actions::kGrab.Id].Gamepad.emplace(); // unbound, which isn't the same as unchanged

    CHECK(input_actions::ReadPlayer(input_actions::WritePlayer(player)) == player);
}

TEST_CASE("A key is saved by its position, under the name it always had", "[project]")
{
    const auto readBack = [](const char* control)
    {
        nlohmann::ordered_json json = input_actions::Write(input_actions::Starter());
        json["maps"][0]["actions"][2]["keyboardMouse"][0]["control"] = control;

        const InputActions actions = input_actions::Read(json).value();
        CHECK(input_actions::Write(actions) == json);
        return actions.Maps[0].Actions[2].KeyboardMouse.at(0).Control;
    };

    CHECK(readBack("keyboard/z") == InputControl(KeyPosition::Z));
    CHECK(readBack("keyboard/up") == InputControl(KeyPosition::Up));
    CHECK(readBack("keyboard/keypadEnter") == InputControl(KeyPosition::KeypadEnter));
    CHECK(readBack("keyboard/intlBackslash") == InputControl(KeyPosition::IntlBackslash));
}

TEST_CASE("Input actions that can't be used are an error that says why", "[project]")
{
    nlohmann::ordered_json json = input_actions::Write(input_actions::Starter());
    nlohmann::ordered_json& actions = json["maps"][0]["actions"];
    std::string expected;

    SECTION("A control that isn't there")
    {
        actions[2]["keyboardMouse"][0]["control"] = "keyboard/any";
        expected = "keyboard/any";
    }

    SECTION("A kind that isn't there")
    {
        actions[2]["kind"] = "lever";
        expected = "lever";
    }

    SECTION("A stick for a button")
    {
        actions[2]["gamepad"][0]["control"] = "gamepad/leftStick";
        expected = "doesn't fit the action 'Jump'";
    }

    SECTION("A key among the gamepad's")
    {
        actions[2]["gamepad"][0]["control"] = "keyboard/w";
        expected = "on another device";
    }

    SECTION("The same id twice")
    {
        actions[3]["id"] = actions[2]["id"];
        expected = "'Grab' has the id of another one";
    }

    SECTION("Something else than JSON of its shape")
    {
        json = 42;
        expected = "at()";
    }

    const auto read = input_actions::Read(json);
    REQUIRE_FALSE(read);
    CHECK_THAT(read.error(), Catch::Matchers::ContainsSubstring(expected));
}

TEST_CASE("The physics settings survive being written and read, and the starter's aren't written", "[project]")
{
    const TempFolder temp;
    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    const AssetDatabase& assets = runtime.Assets().Database();

    ProjectSettings settings = project_settings::Read(nlohmann::ordered_json::object(), assets);
    REQUIRE(settings.Physics);
    CHECK(*settings.Physics == physics_settings::Starter());
    CHECK(project_settings::Write(settings, assets) == nlohmann::ordered_json::object());

    const CollisionLayerID ghosts = CollisionLayerID::Generate();
    settings.Physics->Gravity = { 0.0f, -1.62f, 0.5f };
    settings.Physics->Layers.push_back({ ghosts, "Ghosts" });
    physics_settings::SetCollide(*settings.Physics, ghosts, default_layers::kPlayer, false);
    physics_settings::SetCollide(*settings.Physics, ghosts, ghosts, false);

    const nlohmann::ordered_json written = project_settings::Write(settings, assets);
    const ProjectSettings read = project_settings::Read(written, assets);
    CHECK(read == settings);
    CHECK(project_settings::Write(read, assets) == written);
}

TEST_CASE("Physics settings that can't be read are kept, whatever the other settings are", "[project]")
{
    const TempFolder temp;
    ProjectRuntime runtime(GetEngineResources(), RegisterEngineTypes, temp.Path());
    const AssetDatabase& assets = runtime.Assets().Database();

    nlohmann::ordered_json physics = physics_settings::Write(physics_settings::Starter());

    SECTION("Gravity") { physics["gravity"] = "down"; }
    SECTION("The name of a layer") { physics["layers"][1].erase("name"); }
    SECTION("The id of a layer") { physics["layers"][1]["id"] = "typo"; }
    SECTION("A layer that is there twice") { physics["layers"].push_back(physics["layers"][1]); }
    SECTION("No default layer") { physics["layers"].erase(0); }
    SECTION("What it ignores") { physics["ignored"] = { "typo" }; }
    SECTION("More layers than there can be")
    {
        while (physics["layers"].size() <= physics_settings::kMaxLayers)
            physics["layers"].push_back({ { "id", CollisionLayerID::Generate().ToString() }, { "name", "Layer" } });
    }

    const nlohmann::ordered_json section = { { "physics", physics } };
    const ProjectSettings settings = project_settings::Read(section, assets);
    REQUIRE_FALSE(settings.Physics);
    CHECK_FALSE(settings.Physics.error().Error.empty());
    CHECK(settings.Input);
    CHECK(project_settings::Write(settings, assets) == section);
}

TEST_CASE("Two layers collide until they are set not to, in either order", "[project]")
{
    using namespace default_layers;
    PhysicsSettings settings = physics_settings::Starter();
    CHECK(physics_settings::Collide(settings, kDefault, kPlayer));

    physics_settings::SetCollide(settings, kDefault, kPlayer, false);
    physics_settings::SetCollide(settings, kPlayer, kDefault, false);
    CHECK_FALSE(physics_settings::Collide(settings, kDefault, kPlayer));
    CHECK_FALSE(physics_settings::Collide(settings, kPlayer, kDefault));
    CHECK(physics_settings::Collide(settings, kPlayer, kPlayer));
    CHECK(settings.Ignored.size() == 1);

    SECTION("Set back, nothing is left")
    {
        physics_settings::SetCollide(settings, kPlayer, kDefault, true);
        CHECK(settings == physics_settings::Starter());
    }

    SECTION("A removed layer takes what it ignores along")
    {
        physics_settings::Remove(settings, kPlayer);
        CHECK(settings.Layers.size() == 1);
        CHECK(settings.Ignored.empty());
    }
}
