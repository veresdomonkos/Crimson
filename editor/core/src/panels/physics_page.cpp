#include "crimson/editor/panels/physics_page.hpp"

#include <cmath>
#include <cstddef>
#include <format>
#include <functional>
#include <string>
#include <vector>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/painter.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "setting_names.hpp"

namespace crimson::editor
{
    constexpr std::string_view kUnsaved = "Gravity and the collision layers";

    namespace physics_page
    {
        bool NamesAreFine(const PhysicsSettings& settings)
        {
            return AreNamesFine(settings.Layers);
        }
    }

    bool PhysicsPage::Draw(PhysicsSettings& settings)
    {
        const double now = ui::input::Time();
        if (now - m_lastDrawn > 0.5)
            m_dropStart = now;
        m_lastDrawn = now;

        bool changed = DrawGravity(settings.Gravity);
        changed = DrawLayers(settings) || changed;
        changed = DrawPairs(settings) || changed;
        return changed;
    }

    bool PhysicsPage::DrawGravity(glm::vec3& gravity)
    {
        struct Preset
        {
            const char* Name;
            float Gravity;
        };

        static constexpr Preset kPresets[] = { { "Earth", -9.81f }, { "Moon", -1.62f }, { "Mars", -3.71f }, { "None", 0.0f } };

        constexpr float kFieldWidth = 97.0f;
        bool changed = false;

        const ui::page::Box box;

        {
            const ui::page::Line line("##Gravity", { .Rule = false });
            line.Text(12.0f, "Gravity", ui::TextStyle::Normal, true);
            line.TextRight(12.0f, "m/s\xC2\xB2");
        }

        const ui::page::Padded padded;

        const glm::vec2 top = ui::Cursor();
        const float width = ui::Available().x;

        ui::SetCursor({ top.x, top.y + ui::theme::Scaled(31.0f) });
        {
            ui::Row row;
            static constexpr const char* kLetters[] = { "X", "Y", "Z" };
            const ui::Color colors[] = { ui::theme::AxisX, ui::theme::AxisY, ui::theme::AxisZ };

            for (int axis = 0; axis < 3; ++axis)
            {
                if (axis > 0)
                    row.Gap(ui::theme::Scaled(ui::theme::SpaceXS));

                ui::NextItemWidth(ui::theme::Scaled(kFieldWidth));
                changed = ui::props::NumberField(kLetters[axis], gravity[axis],
                              { .Speed = 0.05f, .Letter = kLetters[axis], .LetterColor = colors[axis] }) || changed;
                ui::Tooltip("In metres per second, for each second that something falls");
            }
        }

        ui::SetCursor({ top.x, top.y + ui::theme::Scaled(71.0f) });
        {
            ui::Row row;

            for (const Preset& preset : kPresets)
            {
                const glm::vec3 value(0.0f, preset.Gravity, 0.0f);

                row.Gap(ui::theme::Scaled(6.0f));
                if (ui::page::KeyCap(preset.Name, preset.Name, { .Selected = gravity == value, .Choice = true }).Clicked && gravity != value)
                {
                    gravity = value;
                    changed = true;
                }
            }
        }

        ui::SetCursor({ top.x + width - ui::theme::Scaled(16.0f + 150.0f), top.y });
        DrawDrop(gravity.y);

        return changed;
    }

    void PhysicsPage::DrawDrop(float gravity)
    {
        constexpr float kMetres = 2.0f;

        if (gravity != m_dropGravity)
        {
            m_dropGravity = gravity;
            m_dropStart = ui::input::Time();
        }

        if (gravity == 0.0f)
        {
            ui::page::Drop(0.0f, false, "floats");
            return;
        }

        // h = g t^2 / 2
        const float time = std::sqrt(2.0f * kMetres / std::abs(gravity));
        const float passed = static_cast<float>(ui::input::Time() - m_dropStart) / time;

        ui::page::Drop(passed * passed, gravity > 0.0f, std::format("{} {:.0f} m in {:.2f} s", gravity < 0.0f ? "falls" : "rises", kMetres, time));
    }

    // What a layer doesn't collide with, itself included
    static std::string PassesThrough(const PhysicsSettings& settings, const CollisionLayer& layer)
    {
        std::string through;
        for (const CollisionLayer& other : settings.Layers)
        {
            if (!physics_settings::Collide(settings, layer.Id, other.Id))
                through += (through.empty() ? "" : ", ") + (other.Id == layer.Id ? std::string("itself") : other.Name);
        }

        return through.empty() ? "collides with everything" : "passes through " + through;
    }

    bool PhysicsPage::DrawLayers(PhysicsSettings& settings)
    {
        const std::vector<std::string> names = NamesOf(settings.Layers);
        std::optional<CollisionLayerID> removed;
        bool changed = false;

        const ui::page::Box box;

        {
            const ui::page::Line line("##Layers", { .Rule = false });
            line.Text(12.0f, "Collision Layers", ui::TextStyle::Normal, true);
            line.TextRight(12.0f, std::format("{} of {}", settings.Layers.size(), physics_settings::kMaxLayers));
        }

        for (std::size_t index = 0; index < settings.Layers.size(); ++index)
        {
            CollisionLayer& layer = settings.Layers[index];
            const ui::IdScope scope(std::hash<CollisionLayerID>{}(layer.Id));

            {
                const ui::page::Line line("##Layer");
                const std::string number = std::to_string(index + 1);

                line.At(12.0f, 20.0f);
                ui::page::KeyCap("##Number", number);

                line.At(54.0f, 26.0f);
                changed = ui::page::NameField("##Name", layer.Name, 280.0f, ui::page::NameStyle::Field) || changed;

                line.At(346.0f, 16.0f);
                const float noteWidth = ui::theme::Scaled(std::max(line.Width() - 346.0f - 40.0f, 0.0f));
                {
                    const ui::ClipScope clip({ ui::Cursor(), ui::Cursor() + glm::vec2(noteWidth, ui::theme::Scaled(20.0f)) });
                    line.Text(346.0f, PassesThrough(settings, layer), ui::TextStyle::Muted, false, true);
                }

                if (layer.Id != default_layers::kDefault)
                {
                    line.AtRight(8.0f, 26.0f, 26.0f);
                    if (ui::page::Remove("##Remove", "Remove this layer"))
                        removed = layer.Id;
                }
            }

            DrawNameProblem(layer.Name, names, kUnsaved);
        }

        if (settings.Layers.size() < physics_settings::kMaxLayers && ui::page::AddLine("Add Layer"))
        {
            settings.Layers.push_back({ .Id = CollisionLayerID::Generate(), .Name = FreeName("Layer", names) });
            changed = true;
        }

        if (removed)
        {
            physics_settings::Remove(settings, *removed);
            changed = true;
        }

        return changed;
    }

    bool PhysicsPage::DrawPairs(PhysicsSettings& settings)
    {
        const std::vector<CollisionLayer>& layers = settings.Layers;
        const std::vector<std::string> names = NamesOf(layers);
        bool changed = false;

        const ui::page::Box box;

        {
            const ui::page::Line line("##Pairs", { .Rule = false });
            line.Text(12.0f, "Which Layers Collide", ui::TextStyle::Normal, true);
        }

        const ui::page::Padded padded;

        // A layer that was just removed leaves no cell behind
        if (m_pointed && (m_pointed->Row >= layers.size() || m_pointed->Column >= layers.size()))
            m_pointed.reset();

        const auto collides = [&](ui::page::Cell cell) { return physics_settings::Collide(settings, layers[cell.Row].Id, layers[cell.Column].Id); };
        const ui::page::PairsResult pairs = ui::page::PairTable(names, collides, m_pointed);

        if (pairs.Clicked)
        {
            physics_settings::SetCollide(settings, layers[pairs.Clicked->Row].Id, layers[pairs.Clicked->Column].Id, !collides(*pairs.Clicked));
            changed = true;
        }

        m_pointed = pairs.Hovered;
        ui::SetCursor(ui::Cursor() + glm::vec2(0.0f, ui::theme::Scaled(ui::theme::SpaceM)));

        if (m_pointed)
        {
            const std::string& first = names[m_pointed->Row];
            const std::string second = m_pointed->Row == m_pointed->Column ? "other " + first : names[m_pointed->Column];
            ui::page::Sentence({ "", first, " and ", second, collides(*m_pointed) ? " collide" : " pass through each other" });
        }
        else
        {
            ui::Text("Point at a box to see which two it is about.", ui::TextStyle::Muted);
        }

        return changed;
    }
}
