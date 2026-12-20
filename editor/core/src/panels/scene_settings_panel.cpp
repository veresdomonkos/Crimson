#include "crimson/editor/panels/scene_settings_panel.hpp"

#include <array>
#include <string>
#include <vector>

#include <crimson/scene/scene_camera.hpp>

#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/linear_color.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    void SceneSettingsPanel::Draw()
    {
        SceneSettings settings = m_context.Session.GetSettings();

        ui::linear_color::Edit("Ambient", &settings.Ambient.Rgb.x, 3);
        DrawMainCamera(settings);
        DrawPostProcessing(settings);

        // A frame that changes nothing writes nothing
        if (settings != m_context.Session.GetSettings())
        {
            m_context.Session.GetScene().PatchSettings([&](SceneSettings& scene) { scene = settings; });
            m_context.Session.GetHistory().Label("Edit Scene Settings");
            m_context.Session.MarkEdited();
        }
    }

    void SceneSettingsPanel::DrawMainCamera(SceneSettings& settings)
    {
        Scene& scene = m_context.Session.GetScene();

        const Entity first = FindMainCamera(scene, {});

        const EntityFieldText text{
            .None = "Automatic",
            .Unset = "Automatic (" + (first ? std::string(DisplayName(first)) : std::string("no cameras")) + ")",
            .Missing = "Missing camera" };

        // The cameras can be the main one
        const auto isCamera = [](Entity entity) { return entity.Has<CameraComponent>(); };

        EntityID camera = settings.MainCamera;

        if (EntityField("Main Camera", m_context, camera, text, isCamera))
            settings.MainCamera = camera;
    }

    void SceneSettingsPanel::DrawPostProcessing(SceneSettings& settings)
    {
        ui::SectionTitle("Post-processing");

        PostProcessSettings& post = settings.PostProcessing;

        // The label sits after the widgets, as it does for the other fields of this panel
        ui::NextItemWidth(ui::ItemWidth() - (ui::TextSize("Exposure").x + ui::InnerSpacing().x));
        {
            const ui::IdScope scope("Exposure");
            ui::props::SliderField(post.Exposure, 0.05f, 25.0f, "%.2f", ui::props::SliderScale::Logarithmic);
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
                    }
                }
            }
        }
    }
}
