#include "crimson/editor/panels/game_panel.hpp"

#include <algorithm>

#include <crimson/scene/scene_camera.hpp>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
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

        const Shape kShapes[] = { { "Free", {} }, { "16:9", 16.0f / 9.0f }, { "16:10", 16.0f / 10.0f }, { "4:3", 4.0f / 3.0f }, { "9:16", 9.0f / 16.0f } };
    }

    GamePanel::GamePanel(const ViewTarget& target, const ProjectSession& session)
        : ViewportPanel({ .Title = "Game", .Icon = ui::icons::kPlay, .Slot = ui::DockSlot::Center, .TabOrder = 1, .FillsWindow = true },
                        target.GetTexture(), target.Aspect()),
          m_target(target), m_session(session)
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

        DrawToolbar();

        const Scene& scene = m_session.GetScene();
        if (!FindMainCamera(scene, scene.GetSettings().MainCamera))
        {
            ui::EmptyHint("No camera is active in the scene");
            return;
        }

        const glm::vec2 available = ui::Available();

        // A resize makes a new texture
        SetTexture(m_target.GetTexture());
        SetAspect(m_ratio.value_or(available.x / std::max(available.y, 1.0f)));
        ViewportPanel::Draw();
    }

    void GamePanel::DrawToolbar()
    {
        // The window has no padding, for the picture
        ui::SetCursor(ui::Cursor() + glm::vec2(ui::theme::Scaled(ui::theme::SpaceXS)));

        const ui::Row row;

        const auto chosen = std::ranges::find(kShapes, m_ratio, &Shape::Ratio);
        ui::NextItemWidth(ui::FontSize() * 6.0f);

        if (const ui::Combo combo("##Shape", chosen->Name); combo)
        {
            for (const Shape& shape : kShapes)
            {
                if (ui::Selectable(shape.Name, shape.Ratio == m_ratio))
                    m_ratio = shape.Ratio;
            }
        }

        if (m_hasInput)
            ui::Text("Shift+Esc gives the input back", ui::TextStyle::Muted);
    }

    void GamePanel::OnImageDrawn(glm::vec2 position, glm::vec2 size)
    {
        // An item over the picture, so that dragging on it doesn't move the panel's window
        ui::SetCursor(position);

        // Once the button is let go, or the click that gives the game the input would be a press in it too
        if (ui::HitArea("##Game", size) && m_session.GetPlayMode().IsPlaying())
            m_hasInput = true;
    }
}
