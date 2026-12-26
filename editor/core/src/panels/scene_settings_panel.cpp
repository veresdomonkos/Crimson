#include "crimson/editor/panels/scene_settings_panel.hpp"

#include <array>

#include <crimson/scene/scene_camera.hpp>

#include "crimson/editor/panels/entity_field.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    void SceneSettingsPanel::Draw()
    {
        SceneSettings settings = m_context.Session.GetSettings();

        if (ui::props::BeginRows("##Scene"))
        {
            DrawMainCamera(settings);
            ui::props::Color("Ambient", &settings.Environment.Ambient.Rgb.x, 3);
            ui::props::EndRows();
            ui::SectionEnd();
        }

        DrawPostProcessing(settings.Environment);

        m_context.Session.GetSceneEditor().SetSettings(settings);
    }

    void SceneSettingsPanel::DrawMainCamera(SceneSettings& settings)
    {
        const Scene& scene = m_context.Session.GetScene();

        const ConstEntity first = FindMainCamera(scene, {});
        EntityID camera = settings.MainCamera;

        ui::props::BeginRow("Main Camera");
        EntityField("##MainCamera", m_context, camera, {
            .Component = &TypeOf<CameraComponent>(),
            .None = "Automatic",
            .WhenEmpty = first ? first.Get<IdComponent>().Id : EntityID{} });
        ui::props::EndRow(false);

        settings.MainCamera = CameraID(camera);
    }

    void SceneSettingsPanel::DrawPostProcessing(SceneEnvironment& environment)
    {
        const ui::Section section("Post-processing");
        if (!section || !ui::props::BeginRows("##PostProcessing"))
            return;

        ui::props::BeginRow("Exposure");
        ui::props::SliderField(environment.Exposure, 0.05f, 25.0f, ui::props::SliderScale::Logarithmic);
        ui::props::EndRow(false);

        ui::props::BeginRow("Tone Mapper");
        {
            const int current = static_cast<int>(environment.ToneMapper);
            const auto& names = EnumNames<ToneMapper>::Values;

            if (const ui::Combo combo("##ToneMapper", names[static_cast<size_t>(current)].Label); combo)
            {
                for (int mapper = 0; mapper < static_cast<int>(names.size()); ++mapper)
                {
                    const std::string_view label = names[static_cast<size_t>(mapper)].Label;
                    if (ui::ListRow(label, { .Text = label, .Selected = mapper == current }).Clicked)
                        environment.ToneMapper = static_cast<ToneMapper>(mapper);
                }
            }
        }
        ui::props::EndRow(false);

        ui::props::EndRows();
    }
}
