#include "crimson/editor/panels/physics_page.hpp"

#include <cstddef>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "setting_names.hpp"

namespace crimson::editor::physics_page
{
    static bool DrawGravity(glm::vec3& gravity)
    {
        const PhysicsSettings defaults;
        bool changed = false;

        ui::SectionTitle("Physics");

        if (ui::props::BeginTable("##Physics"))
        {
            changed = ui::props::Vec3("Gravity", gravity, 0.05f, &defaults.Gravity);
            ui::Tooltip("In metres per second, for each second that something falls");
            ui::props::EndTable();
        }

        return changed;
    }

    static bool DrawLayers(PhysicsSettings& settings)
    {
        const std::vector<std::string> names = NamesOf(settings.Layers);
        std::optional<CollisionLayerID> removed;
        bool changed = false;

        ui::SectionTitle("Collision Layers");

        if (ui::props::BeginTable("##Layers"))
        {
            for (std::size_t index = 0; index < settings.Layers.size(); ++index)
            {
                CollisionLayer& layer = settings.Layers[index];
                const ui::IdScope scope(std::hash<CollisionLayerID>{}(layer.Id));
                const std::string label = std::to_string(index + 1);

                bool remove = false;
                const NameRow row{ .Label = label.c_str(), .Unsaved = "Gravity and the collision layers", .CanRemove = layer.Id != default_layers::kDefault };
                changed = DrawName(layer.Name, names, row, remove) || changed;
                if (remove)
                    removed = layer.Id;
            }

            ui::props::EndTable();
        }

        if (removed)
        {
            physics_settings::Remove(settings, *removed);
            changed = true;
        }

        const ui::Disabled full(settings.Layers.size() >= physics_settings::kMaxLayers);
        if (ui::Button("Add Layer"))
        {
            settings.Layers.push_back({ .Id = CollisionLayerID::Generate(), .Name = FreeName("Layer", names) });
            changed = true;
        }

        return changed;
    }

    // A row for each layer, with the ones up to itself, so that each pair is there once
    static bool DrawPairs(PhysicsSettings& settings)
    {
        const std::vector<CollisionLayer>& layers = settings.Layers;
        bool changed = false;

        ui::SectionTitle("Which Layers Collide");

        std::vector<std::string> numbers;
        for (std::size_t index = 0; index < layers.size(); ++index)
            numbers.push_back(std::to_string(index + 1));

        std::vector<ui::Column> columns = { ui::Column{ "Layer" } };
        for (const std::string& number : numbers)
            columns.push_back({ number });

        ui::Table table("##Pairs", columns, { .FixedFit = true });
        if (!table)
            return false;

        table.NextRow();
        table.NextColumn();
        for (const std::string& number : numbers)
        {
            table.NextColumn();
            ui::Text(number, ui::TextStyle::Muted);
        }

        for (std::size_t row = 0; row < layers.size(); ++row)
        {
            const ui::IdScope rowScope(std::hash<CollisionLayerID>{}(layers[row].Id));

            table.NextRow();
            table.NextColumn();
            ui::Text(std::format("{} {}", numbers[row], layers[row].Name));

            for (std::size_t column = 0; column <= row; ++column)
            {
                const ui::IdScope columnScope(std::hash<CollisionLayerID>{}(layers[column].Id));
                bool collide = physics_settings::Collide(settings, layers[row].Id, layers[column].Id);

                table.NextColumn();
                if (ui::Checkbox("##Collide", collide))
                {
                    physics_settings::SetCollide(settings, layers[row].Id, layers[column].Id, collide);
                    changed = true;
                }
                ui::Tooltip(std::format("{} and {}", layers[row].Name, layers[column].Name));
            }
        }

        return changed;
    }

    bool Draw(PhysicsSettings& settings)
    {
        bool changed = DrawGravity(settings.Gravity);
        changed = DrawLayers(settings) || changed;
        changed = DrawPairs(settings) || changed;
        return changed;
    }

    bool NamesAreFine(const PhysicsSettings& settings)
    {
        return AreNamesFine(settings.Layers);
    }
}
