#include <fstream>

#include <catch2/catch_test_macros.hpp>

#include "crimson/editor/editor_settings.hpp"
#include "support/temp_folder.hpp"

using namespace crimson::editor;

TEST_CASE("Auto UI scale goes by the screen's height, and a chosen one stays", "[editor][settings]")
{
    CHECK(ui_scale::Resolve(0, 0) == 1.0f);
    CHECK(ui_scale::Resolve(0, 1080) == 1.0f);
    CHECK(ui_scale::Resolve(0, 1440) == 1.0f);
    CHECK(ui_scale::Resolve(0, 1599) == 1.0f);
    CHECK(ui_scale::Resolve(0, 1600) == 1.25f);
    CHECK(ui_scale::Resolve(0, 2159) == 1.25f);
    CHECK(ui_scale::Resolve(0, 2160) == 1.5f);
    CHECK(ui_scale::Resolve(0, 2880) == 1.5f);

    CHECK(ui_scale::Resolve(100, 2160) == 1.0f);
    CHECK(ui_scale::Resolve(175, 1080) == 1.75f);
}

TEST_CASE("The UI scale is remembered", "[editor][settings]")
{
    const crimson::tests::TempFolder temp;
    const auto file = temp.Path() / "settings.json";

    EditorSettings settings(file);
    CHECK(settings.GetUiScale() == 0);

    settings.SetUiScale(150);
    CHECK(EditorSettings(file).GetUiScale() == 150);
}

TEST_CASE("VSync is on until it is turned off, and that is remembered", "[editor][settings]")
{
    const crimson::tests::TempFolder temp;
    const auto file = temp.Path() / "settings.json";

    // One from before there was the setting
    std::ofstream(file) << R"({ "uiScale": 125 })";

    EditorSettings settings(file);
    CHECK(settings.GetUiScale() == 125);
    CHECK(settings.GetVSync());

    settings.SetVSync(false);
    CHECK_FALSE(EditorSettings(file).GetVSync());
}

TEST_CASE("The Gizmos menu's settings are remembered", "[editor][settings]")
{
    const crimson::tests::TempFolder temp;
    const auto file = temp.Path() / "settings.json";

    EditorSettings settings(file);
    CHECK(settings.GetLayout().Gizmos.Show);
    CHECK(settings.GetLayout().Gizmos.Of("collider").Shapes == GizmoShapes::Selected);

    EditorSettings::Layout layout = settings.GetLayout();
    layout.Gizmos.Show = false;
    layout.Gizmos.Types["collider"] = { false, GizmoShapes::All };
    settings.SetLayout(layout);

    CHECK(EditorSettings(file).GetLayout().Gizmos == layout.Gizmos);
}
