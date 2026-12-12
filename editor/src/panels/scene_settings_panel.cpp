#include "crimson_editor/panels/scene_settings_panel.hpp"

#include <array>
#include <string>
#include <vector>

#include <crimson/scene/scene_camera.hpp>

#include "crimson_editor/panels/component_fields.hpp"
#include "crimson_editor/ui/editor_theme.hpp"
#include "crimson_editor/ui/layout.hpp"
#include "crimson_editor/ui/linear_color.hpp"
#include "crimson_editor/ui/property_fields.hpp"
#include "crimson_editor/ui/widgets.hpp"

namespace crimson::editor
{
    void SceneSettingsPanel::Draw()
    {
        ui::linear_color::Edit("Ambient", &m_context.Session.GetSettings().Ambient.Rgb.x, 3);
        DrawMainCamera();
        DrawPostProcessing();
    }

    void SceneSettingsPanel::DrawMainCamera()
    {
        Scene& scene = m_context.Session.GetScene();
        SceneSettings& settings = m_context.Session.GetSettings();

        const Entity first = FindMainCamera(scene, {});

        const EntityFieldText text{
            .None = "Automatic",
            .Unset = "Automatic (" + (first ? first.GetComponent<NameComponent>().Name : std::string("no cameras")) + ")",
            .Missing = "Missing camera" };

        // The cameras can be the main one
        const auto isCamera = [](Entity entity) { return entity.HasComponent<CameraComponent>(); };

        EntityID camera = settings.MainCamera;

        if (EntityField("Main Camera", m_context, camera, text, isCamera))
        {
            settings.MainCamera = camera;

            // A step at once, the state from before it is already recorded
            m_context.Session.MarkEdited();
        }
    }

    void SceneSettingsPanel::DrawPostProcessing()
    {
        ui::SectionTitle("Post-processing");

        PostProcessSettings& post = m_context.Session.GetSettings().PostProcessing;

        // The label sits after the widgets, as it does for the other fields of this panel
        ui::NextItemWidth(ui::ItemWidth() - (ui::TextSize("Exposure").x + ui::InnerSpacing().x));
        bool changed;
        {
            const ui::IdScope scope("Exposure");
            changed = ui::props::SliderField(post.Exposure, 0.05f, 25.0f, "%.2f", ui::props::SliderScale::Logarithmic);
        }

        {
            ui::Row row(true);
            row.Gap(ui::InnerSpacing().x);
            ui::Text("Exposure");
        }

        {
            const int current = static_cast<int>(post.Mapper);
            const auto& names = EnumNames<ToneMapper>::Values;
            const ui::Combo combo("Tone Mapper", names[static_cast<size_t>(current)].Label);

            if (combo)
            {
                for (int mapper = 0; mapper < static_cast<int>(names.size()); ++mapper)
                {
                    if (ui::Selectable(names[static_cast<size_t>(mapper)].Label, mapper == current))
                    {
                        post.Mapper = static_cast<ToneMapper>(mapper);
                        changed = true;
                    }
                }
            }
        }

        if (changed)
            m_context.Session.MarkEdited();
    }
}
