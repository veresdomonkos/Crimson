#include "crimson/editor/panels/game_panel.hpp"

#include <format>
#include <string>

#include <crimson/scene/scene_camera.hpp>

#include "crimson/editor/ui/bars.hpp"
#include "crimson/editor/ui/cards.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    // Short, as 69k rather than 68934
    static std::string FormatCount(uint64_t count)
    {
        if (count < 10'000)
            return std::to_string(count);

        return count < 1'000'000 ? std::format("{:.0f}k", count / 1e3) : std::format("{:.1f}M", count / 1e6);
    }

    static std::string FormatMs(float milliseconds) { return std::format("{:.1f} ms", milliseconds); }

    GamePanel::GamePanel(ViewTarget& target, const ProjectSession& session, const FrameStats& stats)
        : CameraViewPanel({ .Title = "Game", .Icon = ui::icons::kPlay, .Slot = ui::DockSlot::Center, .TabOrder = 1, .FillsWindow = true },
                          target, 16.0f / 9.0f),
          m_session(session), m_stats(stats)
    {
    }

    bool GamePanel::TakeEvent(Event& event)
    {
        if (!HasInput())
            return false;

        // Only presses: a key that went down before still has to come up in the UI
        EventDispatcher dispatcher(event);
        const bool isKeyPress = dispatcher.Dispatch<KeyPressEvent>([this](KeyPressEvent& press)
        {
            if (press.GetKey() == Key::Escape && HasModifier(press.GetModifiers(), KeyModifiers::Shift))
                m_hasInput = false;

            return false;
        });

        return isKeyPress || event.GetType() == EventType::TextInput;
    }

    void GamePanel::Draw()
    {
        if (!IsFocused() || !m_session.GetPlayMode().IsPlaying())
            m_hasInput = false;

        DrawBar();

        const Scene& scene = m_session.GetScene();
        if (!FindMainCamera(scene, scene.GetSettings().MainCamera))
        {
            ui::ViewMessage(ui::icons::kCamera, "No camera is active in the scene", "Add one with Create > Camera");
            return;
        }

        DrawPicture();
    }

    void GamePanel::DrawTools(const ui::Toolbar& bar)
    {
        if (m_hasInput)
            bar.KeyHint({ "Shift", "Esc" }, "gives the input back");
        else
            ui::Text(""); // so the bar's line starts here
    }

    float GamePanel::ExtraWidth() const { return ui::ToolTextWidth("Stats"); }

    void GamePanel::DrawExtra()
    {
        if (ui::ToolTextButton("Stats", m_showStats))
            m_showStats = !m_showStats;
    }

    void GamePanel::OnImageDrawn(glm::vec2 position, glm::vec2 size)
    {
        // Once the button is let go, or the click that gives the game the input would be a press in it too
        if (ui::CoverLastItem("##Game") && m_session.GetPlayMode().IsPlaying())
            m_hasInput = true;

        if (m_showStats)
            DrawStats(position, size);
    }

    void GamePanel::DrawStats(glm::vec2 position, glm::vec2 size)
    {
        ui::PictureCard card({ position, position + size });

        // Times only while there is a game to take them
        if (m_session.GetPlayMode().IsPlaying())
        {
            card.Headline(std::format("{:.0f} FPS", m_stats.AverageFps));
            card.Line("Frame", FormatMs(m_stats.AverageFrameMs));
        }

        card.Line("Draws", FormatCount(m_stats.Render.DrawCalls));
        card.Line("Triangles", FormatCount(m_stats.Render.Triangles));
        card.Line("Passes", FormatCount(m_stats.Render.Passes));

        if (card.Fold("More", m_moreStats))
            m_moreStats = !m_moreStats;

        if (!m_moreStats)
            return;

        card.Line("Pipeline binds", FormatCount(m_stats.Render.PipelineBinds));
        card.Line("Material binds", FormatCount(m_stats.Render.MaterialBinds));
        card.Line("Buffer binds", FormatCount(m_stats.Render.BufferBinds));
        card.Line("Worst frame", FormatMs(m_stats.WorstFrameMs));
        card.Line("CPU", FormatMs(m_stats.AverageCpuMs));
        card.Line("Waiting", FormatMs(m_stats.AverageWaitMs));

#ifndef NDEBUG
        card.Line("Debug build", "");
#endif
    }
}
