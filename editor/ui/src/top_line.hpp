#pragma once
#include <glm/vec2.hpp>

#include "crimson/editor/ui/workspace.hpp"

// The parts of the lines above and below the dock space
namespace crimson::editor::ui
{
    // The editor's logo, with its top left corner there on the window being drawn. The size is in pixels at 100%.
    void DrawLogo(glm::vec2 position, float size, float alpha = 1.0f);

    // ImGui::BeginMenu for a menu of the bar, with the name's background as the mockup has it. ImGui::EndMenu ends it.
    [[nodiscard]] bool BeginBarMenu(const char* name);

    // In the status line's window
    void DrawStatus(const StatusLine& status, float height);
}
