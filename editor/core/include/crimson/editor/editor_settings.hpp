#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

namespace crimson::editor
{
    namespace ui_scale
    {
        // What the setting offers, in percent, with 0 for Auto
        inline constexpr std::array<int, 6> kChoices = { 0, 100, 125, 150, 175, 200 };

        // How much bigger than at 100% the editor is drawn. Auto goes by the screen's height alone and not by the system's
        // scaling, which makes the editor too big on a laptop.
        [[nodiscard]] float Resolve(int percent, uint32_t screenHeight);
    }

    // Which of a component type's shapes the Scene view draws
    enum class GizmoShapes
    {
        Off, // which hides its handles too
        Selected,
        All
    };

    // What the Scene view's Gizmos menu sets
    struct GizmoSettings
    {
        struct Type
        {
            bool Icon = true;
            GizmoShapes Shapes = GizmoShapes::Selected;

            bool operator==(const Type&) const = default;
        };

        bool Show = true;
        std::map<std::string, Type> Types; // by the type's id, with the usual ones for a type that isn't here

        [[nodiscard]] Type Of(const std::string& type) const
        {
            const auto found = Types.find(type);
            return found != Types.end() ? found->second : Type{};
        }

        bool operator==(const GizmoSettings&) const = default;
    };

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
            int Tool = 0;                       // the Scene view's tool
            int Space = 0;
            GizmoSettings Gizmos;
            float GameRatio = 16.0f / 9.0f;     // of the picture's sides, 0 for the shape of the space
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

        // One of ui_scale::kChoices
        [[nodiscard]] int GetUiScale() const { return m_uiScale; }
        void SetUiScale(int percent);

        [[nodiscard]] bool GetVSync() const { return m_vsync; }
        void SetVSync(bool vsync);
    private:
        void Load();
        void Save() const;
    private:
        std::filesystem::path m_file;
        ScriptEditor m_scriptEditor;
        Layout m_layout;
        int m_uiScale = 0;
        bool m_vsync = true;
    };
}
