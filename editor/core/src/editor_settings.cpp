#include "crimson/editor/editor_settings.hpp"

#include <algorithm>
#include <fstream>
#include <utility>

#include <crimson/core/log.hpp>
#include <nlohmann/json.hpp>

namespace crimson::editor
{
    float ui_scale::Resolve(int percent, uint32_t screenHeight)
    {
        if (percent > 0)
            return static_cast<float>(percent) / 100.0f;

        if (screenHeight >= 2160)
            return 1.5f;

        return screenHeight >= 1600 ? 1.25f : 1.0f;
    }

    EditorSettings::EditorSettings(std::filesystem::path file)
        : m_file(std::move(file))
    {
        Load();
    }

    void EditorSettings::SetScriptEditor(ScriptEditor editor)
    {
        if (editor == m_scriptEditor)
            return;

        m_scriptEditor = std::move(editor);
        Save();
    }

    void EditorSettings::SetLayout(Layout layout)
    {
        if (layout == m_layout)
            return;

        m_layout = std::move(layout);
        Save();
    }

    void EditorSettings::SetUiScale(int percent)
    {
        if (percent == m_uiScale)
            return;

        m_uiScale = percent;
        Save();
    }

    void EditorSettings::SetVSync(bool vsync)
    {
        if (vsync == m_vsync)
            return;

        m_vsync = vsync;
        Save();
    }

    void EditorSettings::Load()
    {
        std::ifstream file(m_file);
        if (!file)
            return; // a first start, with everything at its default

        try
        {
            const nlohmann::json json = nlohmann::json::parse(file);

            if (const auto editor = json.find("scriptEditor"); editor != json.end())
            {
                // Paths are written as UTF-8, so a program under a folder with any name comes back the same
                const std::string program = editor->value("program", std::string());
                m_scriptEditor.Program = std::filesystem::path(std::u8string(program.begin(), program.end()));
                m_scriptEditor.Arguments = editor->value("arguments", std::string());
            }

            if (const auto layout = json.find("layout"); layout != json.end())
            {
                const Layout usual;

                GizmoSettings gizmos;
                gizmos.Show = layout->value("showGizmos", usual.Gizmos.Show);

                // Named, as the items point into it
                const nlohmann::json types = layout->value("gizmos", nlohmann::json::object());
                for (const auto& [type, shown] : types.items())
                {
                    const int shapes = std::clamp(shown.value("shapes", static_cast<int>(GizmoShapes::Selected)), 0, static_cast<int>(GizmoShapes::All));
                    gizmos.Types[type] = { shown.value("icon", true), static_cast<GizmoShapes>(shapes) };
                }

                m_layout = Layout{
                    .Panels = layout->value("panels", usual.Panels),
                    .Tool = layout->value("tool", usual.Tool),
                    .Space = layout->value("space", usual.Space),
                    .Gizmos = std::move(gizmos),
                    .GameRatio = layout->value("gameRatio", usual.GameRatio),
                    .ShowMessages = layout->value("showMessages", usual.ShowMessages),
                    .ShowWarnings = layout->value("showWarnings", usual.ShowWarnings),
                    .ShowErrors = layout->value("showErrors", usual.ShowErrors),
                    .GroupMessages = layout->value("groupMessages", usual.GroupMessages),
                    .PickerPictures = layout->value("pickerPictures", usual.PickerPictures),
                    .TileSize = layout->value("tileSize", usual.TileSize),
                    .LabelWidth = layout->value("labelWidth", usual.LabelWidth),
                    .FolderTreeWidth = layout->value("folderTreeWidth", usual.FolderTreeWidth),
                    .ConsoleDetailsWidth = layout->value("consoleDetailsWidth", usual.ConsoleDetailsWidth)
                };
            }

            if (const int scale = json.value("uiScale", 0); std::ranges::contains(ui_scale::kChoices, scale))
                m_uiScale = scale;

            m_vsync = json.value("vsync", true);
        }
        catch (const std::exception& e)
        {
            LOG_WARN("[Editor] Ignoring the settings in {}: {}", m_file.string(), e.what());
            m_scriptEditor = {};
            m_layout = {};
            m_uiScale = 0;
            m_vsync = true;
        }
    }

    void EditorSettings::Save() const
    {
        const std::u8string program = m_scriptEditor.Program.u8string();

        nlohmann::json gizmos = nlohmann::json::object();
        for (const auto& [type, shown] : m_layout.Gizmos.Types)
            gizmos[type] = { { "icon", shown.Icon }, { "shapes", static_cast<int>(shown.Shapes) } };

            const nlohmann::json json = {
            { "uiScale", m_uiScale },
            { "vsync", m_vsync },
            { "scriptEditor", { { "program", std::string(program.begin(), program.end()) }, { "arguments", m_scriptEditor.Arguments } } },
            { "layout", { { "panels", m_layout.Panels }, { "tool", m_layout.Tool }, { "space", m_layout.Space },
                          { "showGizmos", m_layout.Gizmos.Show }, { "gizmos", std::move(gizmos) },
                          { "gameRatio", m_layout.GameRatio },
                          { "showMessages", m_layout.ShowMessages }, { "showWarnings", m_layout.ShowWarnings },
                          { "showErrors", m_layout.ShowErrors }, { "groupMessages", m_layout.GroupMessages },
                          { "pickerPictures", m_layout.PickerPictures }, { "tileSize", m_layout.TileSize },
                          { "labelWidth", m_layout.LabelWidth }, { "folderTreeWidth", m_layout.FolderTreeWidth },
                          { "consoleDetailsWidth", m_layout.ConsoleDetailsWidth } } }
        };

        std::ofstream file(m_file);
        file << json.dump(2) << '\n';
        file.close();

        if (!file)
            LOG_WARN("[Editor] Can't save the settings to {}", m_file.string());
    }
}
