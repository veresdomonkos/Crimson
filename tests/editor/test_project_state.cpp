#include <fstream>

#include <catch2/catch_test_macros.hpp>

#include "crimson/editor/editor_settings.hpp"
#include "crimson/editor/project_state.hpp"
#include "support/temp_folder.hpp"

using namespace crimson;
using namespace crimson::editor;
using crimson::tests::TempFolder;

TEST_CASE("How a project was left is read back as it was written", "[editor][state]")
{
    const TempFolder temp;
    const std::filesystem::path file = temp.Path() / "editor.json";

    ProjectState state;
    state.AssetsFolder = "models/props";
    state.FoldedSections = { "Transform", "Mesh Renderer" };
    // An entity that has since been deleted is only an id that matches nothing
    state.Scenes[AssetID::Generate()] = { .Closed = { EntityID::Generate(), EntityID::Generate() },
                                          .Camera = CameraState{ { 1.0f, 2.5f, -3.0f }, -90.0f, -20.0f, 7.5f } };
    state.Scenes[AssetID::Generate()] = {};

    project_state::Save(file, state);
    CHECK(project_state::Load(file) == state);
}

TEST_CASE("A broken file of how a project was left gives the defaults", "[editor][state]")
{
    const TempFolder temp;
    const std::filesystem::path file = temp.Path() / "editor.json";

    CHECK(project_state::Load(file) == ProjectState{});

    std::ofstream(file) << R"({ "assetsFolder": "a", "scenes": { "not an id": {} } })";
    CHECK(project_state::Load(file) == ProjectState{});

    std::ofstream(file) << "{ \"assetsFolder\": ";
    CHECK(project_state::Load(file) == ProjectState{});
}

TEST_CASE("The layout of the panels is kept with the editor's settings", "[editor][state]")
{
    const TempFolder temp;
    const std::filesystem::path file = temp.Path() / "settings.json";

    EditorSettings::Layout layout;
    layout.Panels = { { "Console", false }, { "Shadow Map", true } };
    layout.Tool = 2;
    layout.GameRatio = 0.0f;
    layout.ShowWarnings = false;
    layout.PickerPictures = { { "Mesh", true } };
    layout.TileSize = 64.0f;
    layout.ConsoleDetailsWidth = 300.0f;

    EditorSettings(file).SetLayout(layout);
    CHECK(EditorSettings(file).GetLayout() == layout);

    std::ofstream(file) << R"({ "layout": { "tool": "nothing" } })";
    CHECK(EditorSettings(file).GetLayout() == EditorSettings::Layout{});
}
