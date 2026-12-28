#include "crimson/editor/panels/game_panel.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <string>

#include <crimson/scene/scene_camera.hpp>

#include "crimson/editor/ui/bars.hpp"
#include "crimson/editor/ui/cards.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    namespace
    {
        struct Shape
        {
            const char* Name;
            std::optional<float> Ratio;
        };

        const Shape kShapes[] = { { "Free", {} }, { "16:9", 16.0f / 9.0f }, { "16:10", 16.0f / 10.0f }, { "21:9", 21.0f / 9.0f } };

        // At 100%, and the least it is narrowed to
        constexpr float kShapeWidth = 96.0f;
        constexpr float kLeastShapeWidth = 72.0f;
        constexpr float kHeadGap = 6.0f;

        constexpr const char* kGivesBack = "gives the input back";
    }

    // Short, as 69k rather than 68934
    static std::string FormatCount(uint64_t count)
    {
        if (count < 10'000)
            return std::to_string(count);

        return count < 1'000'000 ? std::format("{:.0f}k", count / 1e3) : std::format("{:.1f}M", count / 1e6);
    }

    static std::string FormatMs(float milliseconds) { return std::format("{:.1f} ms", milliseconds); }

    GamePanel::GamePanel(ViewTarget& target, const ProjectSession& session, const FrameStats& stats)
        : CameraViewPanel({ .Title = "Game", .Icon = ui::icons::kPlay, .Slot = ui::DockSlot::Center, .TabOrder = 1, .FillsWindow = true,
                            .MinWidth = 280.0f, .HeadControls = true }, target),
          m_session(session), m_stats(stats)
    {
    }

    bool GamePanel::TakeEvent(WindowEvent& event)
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

        const Scene& scene = m_session.GetScene();
        if (!FindMainCamera(scene, scene.GetSettings().MainCamera))
        {
            ui::ViewMessage(ui::icons::kCamera, "No camera is active in the scene", "Add one with Create > Camera");
            return;
        }

        DrawPicture(m_ratio);
    }

    void GamePanel::SetRatio(float ratio)
    {
        const auto offered = std::ranges::find_if(kShapes, [ratio](const Shape& shape) { return std::abs(shape.Ratio.value_or(0.0f) - ratio) < 0.001f; });
        if (offered != std::end(kShapes))
            m_ratio = offered->Ratio;
    }

    void GamePanel::DrawHeadControls(const ui::Rect& room)
    {
        const float gap = ui::theme::Scaled(kHeadGap);
        const float stats = ui::ToolTextWidth("Stats");
        const float shape = std::clamp(room.Size().x - stats - gap, ui::theme::Scaled(kLeastShapeWidth), ui::theme::Scaled(kShapeWidth));

        // The hint gives way first: to its keys alone, and then altogether
        const float left = room.Size().x - stats - gap - shape - gap * 2.0f;
        float hint = 0.0f;
        std::string_view said;

        if (m_hasInput)
        {
            if (const float whole = ui::KeyHintWidth({ "Shift", "Esc" }, kGivesBack); whole <= left)
            {
                hint = whole;
                said = kGivesBack;
            }
            else if (const float keys = ui::KeyHintWidth({ "Shift", "Esc" }, ""); keys <= left)
            {
                hint = keys;
            }
        }

        ui::AlignInHead(room, stats + gap + shape + (hint > 0.0f ? hint + gap * 2.0f : 0.0f));
        glm::vec2 at = ui::Cursor();

        if (hint > 0.0f)
        {
            ui::KeyHint({ "Shift", "Esc" }, said);
            if (said.empty())
                ui::Tooltip(std::format("Shift+Esc {}", kGivesBack));

            at.x += hint + gap * 2.0f;
            ui::SetCursor(at);
        }

        if (ui::ToolTextButton("Stats", m_showStats))
            m_showStats = !m_showStats;

        ui::SetCursor({ at.x + stats + gap, at.y });
        const auto chosen = std::ranges::find(kShapes, m_ratio, &Shape::Ratio);
        ui::NextItemWidth(shape);

        if (const ui::Combo combo("##Shape", chosen->Name); combo)
        {
            for (const Shape& offered : kShapes)
            {
                if (ui::ListRow(offered.Name, { .Text = offered.Name, .Selected = offered.Ratio == m_ratio }).Clicked)
                    m_ratio = offered.Ratio;
            }
        }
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
