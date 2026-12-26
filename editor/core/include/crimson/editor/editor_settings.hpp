#pragma once
#include <filesystem>
#include <map>
#include <string>

namespace crimson::editor
{
    // What a user sets for the editor, for every project. Kept in settings.json in the editor's user folder, and
    // saved on every change.
    class EditorSettings
    {
    public:
        // The program code files open in. No program means the one the system has for the file's type.
        struct ScriptEditor
        {
            std::filesystem::path Program;
            std::string Arguments; // with $(File), $(Line) and $(ProjectPath) filled in when it starts

            bool operator==(const ScriptEditor&) const = default;
        };

        // How the editor's panels were left, the same for every project
        struct Layout
        {
            std::map<std::string, bool> Panels; // open or closed, by title
            int Tool = 0;                       // the Scene view's gizmo
            int Space = 0;
            float SceneRatio = 0.0f;            // of the picture's sides, 0 for the shape of the space
            float GameRatio = 16.0f / 9.0f;
            bool ShowMessages = true;
            bool ShowWarnings = true;
            bool ShowErrors = true;
            bool GroupMessages = false;
            std::map<std::string, bool> PickerPictures; // by kind, whether its picker shows pictures
            // Sizes in pixels at 100%, 0 for the usual one
            float TileSize = 0.0f;
            float LabelWidth = 0.0f;
            float FolderTreeWidth = 0.0f;
            float ConsoleDetailsWidth = 0.0f;

            bool operator==(const Layout&) const = default;
        };

        explicit EditorSettings(std::filesystem::path file);

        [[nodiscard]] const Layout& GetLayout() const { return m_layout; }
        void SetLayout(Layout layout);

        [[nodiscard]] const ScriptEditor& GetScriptEditor() const { return m_scriptEditor; }
        void SetScriptEditor(ScriptEditor editor);
    private:
        void Load();
        void Save() const;
    private:
        std::filesystem::path m_file;
        ScriptEditor m_scriptEditor;
        Layout m_layout;
    };
}
