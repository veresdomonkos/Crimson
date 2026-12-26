#include "crimson/editor/ui/window.hpp"

#include <string>

#include <imgui.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "imgui_convert.hpp"

namespace crimson::editor::ui
{
    WindowScope::WindowScope(std::string_view title, WindowKind kind)
    {
        ImGuiWindowFlags flags = ImGuiWindowFlags_None;

        if (kind == WindowKind::Fullscreen)
        {
            const ImGuiViewport* viewport = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(viewport->Pos);
            ImGui::SetNextWindowSize(viewport->Size);

            // No saved settings, so that the editor's layout stays untouched
            flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
                | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDocking;
        }

        // What covers the whole window has no corners, and ImGui would round it as it rounds a floating one
        if (kind == WindowKind::Fullscreen)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        }

        ImGui::Begin(std::string(title).c_str(), nullptr, flags);

        if (kind == WindowKind::Fullscreen)
            ImGui::PopStyleVar(2);
    }

    WindowScope::~WindowScope()
    {
        ImGui::End();
    }

    Rect WorkArea()
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        return Rect{ FromImVec2(viewport->WorkPos), FromImVec2(viewport->WorkPos) + FromImVec2(viewport->WorkSize) };
    }
}
