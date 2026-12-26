#include "crimson/editor/panels/scene_settings_panel.hpp"

#include <array>
#include <functional>

#include <crimson/scene/scene_camera.hpp>

#include "crimson/editor/panels/entity_field.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/linear_color.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    // The label sits after the field, as it does for the panel's other ones
    static void LabelAfter(const char* label, const std::function<void()>& drawField)
    {
        ui::NextItemWidth(ui::ItemWidth() - (ui::TextSize(label).x + ui::InnerSpacing().x));
        drawField();

        ui::Row row(true);
        row.Gap(ui::InnerSpacing().x);
        ui::Text(label);
    }

    void SceneSettingsPanel::Draw()
    {
        SceneSettings settings = m_context.Session.GetSettings();

        LabelAfter("Ambient", [&]
        {
            ui::linear_color::Edit("##Ambient", &settings.Environment.Ambient.Rgb.x, 3);
        });
        DrawMainCamera(settings);
        DrawPostProcessing(settings.Environment);

        m_context.Session.GetSceneEditor().SetSettings(settings);
    }

    void SceneSettingsPanel::DrawMainCamera(SceneSettings& settings)
    {
        const Scene& scene = m_context.Session.GetScene();

        const ConstEntity first = FindMainCamera(scene, {});
        EntityID camera = settings.MainCamera;

        LabelAfter("Main Camera", [&]
        {
            EntityField("##MainCamera", m_context, camera, {
                .Component = &TypeOf<CameraComponent>(),
                .None = "Automatic",
                .WhenEmpty = first ? first.Get<IdComponent>().Id : EntityID{} });
        });

        settings.MainCamera = CameraID(camera);
    }

    void SceneSettingsPanel::DrawPostProcessing(SceneEnvironment& environment)
    {
        ui::SectionTitle("Post-processing");

        LabelAfter("Exposure", [&]
        {
            const ui::IdScope scope("Exposure");
            ui::props::SliderField(environment.Exposure, 0.05f, 25.0f, ui::props::SliderScale::Logarithmic);
        });

        {
            const int current = static_cast<int>(environment.ToneMapper);
            const auto& names = EnumNames<ToneMapper>::Values;
            const ui::Combo combo("Tone Mapper", names[static_cast<size_t>(current)].Label);

            if (combo)
            {
                for (int mapper = 0; mapper < static_cast<int>(names.size()); ++mapper)
                {
                    const std::string_view label = names[static_cast<size_t>(mapper)].Label;
                    if (ui::ListRow(label, { .Text = label, .Selected = mapper == current }).Clicked)
                    {
                        environment.ToneMapper = static_cast<ToneMapper>(mapper);
                    }
                }
            }
        }
    }
}
