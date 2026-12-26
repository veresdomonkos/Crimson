#pragma once
#include <imgui.h>

namespace crimson::editor::ui
{
    // Call after ImGui::NewFrame with the display size of the last one, which it updates. When the window has another size,
    // open menus and popups close, as what they opened from moved, and dialogs are centered again.
    void FollowWindowSize(ImVec2& previous);
}
