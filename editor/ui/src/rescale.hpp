#pragma once

namespace crimson::editor::ui
{
    // The sizes that are kept in pixels, of the docked panels and the windows of settings, follow a change of the UI's scale.
    // Call between frames.
    void RescaleLayout(float ratio);
}
