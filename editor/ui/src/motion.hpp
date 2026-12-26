#pragma once
#include <imgui.h>

// The editor's few transitions. What was done by keyboard waits for none of them.
namespace crimson::editor::ui::motion
{
    // Once a frame, after ImGui::NewFrame: notes whether the keyboard or the mouse was used last
    void NewFrame();

    // How far a transition of that length is after elapsed seconds, from 0 to 1, slowing down towards its end
    [[nodiscard]] float Progress(float elapsed, float seconds);

    // The same for the window being drawn, counted from the frame it appeared in
    [[nodiscard]] float Appearance(float seconds);

    // A value on its way to its target, kept in the storage under the id. The first target is taken as it is.
    [[nodiscard]] float Slide(ImGuiStorage& storage, ImGuiID id, float target, float seconds);
}
