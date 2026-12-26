#pragma once

#include <crimson/renderer/graphics_api.hpp>
#include "crimson/editor/frame_stats.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/panel.hpp"

namespace crimson::editor
{
    class StatsPanel : public ui::Panel
    {
    public:
        StatsPanel(const FrameStats& stats, GraphicsApi api)
            : ui::Panel({ .Title = "Stats", .Icon = ui::icons::kInfo, .Slot = ui::DockSlot::Right, .TabOrder = 3, .OpenAtStart = false, .DefaultSize = { 15.0f, 0.0f } }),
              m_stats(stats), m_api(api) {}
    protected:
        void Draw() override;
    private:
        const FrameStats& m_stats;
        GraphicsApi m_api;
    };
}
