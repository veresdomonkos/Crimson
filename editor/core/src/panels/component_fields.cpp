#include "crimson/editor/panels/component_fields.hpp"

#include <array>
#include <string>
#include <vector>

#include "crimson/editor/panels/asset_field.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    // The entities that are accepted, in the order the Hierarchy shows them. What is inside an instance can't be referenced.
    static void CollectEntities(Scene& scene, entt::entity handle, const std::function<bool(Entity)>& accepts, std::vector<Entity>& entities)
    {
        const Entity entity = scene.GetEntity(handle);
        if (entity.HasComponent<InstancedComponent>())
            return;

        if (accepts(entity))
            entities.push_back(entity);

        for (const entt::entity child : entity.GetComponent<RelationshipComponent>().Children)
            CollectEntities(scene, child, accepts, entities);
    }

    const char* TypeIcon(const TypeInfo& type, ConstAnyPtr target)
    {
        return ui::icons::Named(type.Icon ? type.Icon(target) : std::string_view());
    }

    glm::vec3 ScaleUniformly(glm::vec3 previous, glm::vec3 edited, glm::vec3 shape)
    {
        // Scaled down to zero, the vector has no proportions left, so it grows back with those it had before
        const glm::vec3 base = previous == glm::vec3(0.0f) ? shape : previous;

        for (int axis = 0; axis < 3; ++axis)
        {
            if (edited[axis] != previous[axis] && base[axis] != 0.0f)
                return base * (edited[axis] / base[axis]);
        }

        return edited;
    }

    bool EntityField(std::string_view label, EditorContext& context, EntityID& id, const EntityFieldText& text, const std::function<bool(Entity)>& accepts)
    {
        Scene& scene = context.Session.GetScene();

        const auto nameOf = [](Entity entity) { return std::string(DisplayName(entity)); };

        std::string preview;
        if (!id)
            preview = text.Unset;
        else if (const Entity referenced = scene.FindEntity(id); referenced && accepts(referenced))
            preview = nameOf(referenced);
        else
            preview = text.Missing;

        const ui::Combo combo(label, preview);
        if (!combo)
            return false;

        EntityID chosen = id;

        if (ui::Selectable(text.None, !id))
            chosen = {};

        std::vector<Entity> entities;
        for (const entt::entity root : scene.GetRoots())
            CollectEntities(scene, root, accepts, entities);

        for (const Entity entity : entities)
        {
            const EntityID entityId = entity.GetComponent<IdComponent>().Id;

            const ui::IdScope scope(entityId.ToString());
            if (ui::Selectable(nameOf(entity), entityId == id))
                chosen = entityId;
        }

        if (chosen == id)
            return false;

        id = chosen;
        return true;
    }

    FieldWidgets MakeFieldWidgets(EditorContext& context, AssetID owner, bool unlabeled)
    {
        FieldWidgets widgets;
        widgets.Unlabeled = unlabeled;

        widgets.Checkbox = [](std::string_view label, bool& value, bool reset)
        {
            return ui::props::Checkbox(std::string(label).c_str(), value, &reset);
        };

        widgets.Int = [](std::string_view label, int32_t& value, const NumberHints& hints, int32_t reset)
        {
            const auto [min, max] = hints.Range.value_or(std::pair{ 0.0f, 0.0f });
            return ui::props::Int(std::string(label).c_str(), value, hints.Speed, static_cast<int>(min), static_cast<int>(max), &reset);
        };

        widgets.Float = [](std::string_view label, float& value, const NumberHints& hints, float reset)
        {
            const auto [min, max] = hints.Range.value_or(std::pair{ 0.0f, 0.0f });
            return ui::props::Float(std::string(label).c_str(), value, hints.Speed, min, max, &reset);
        };

        widgets.Vec3 = [](std::string_view label, glm::vec3& value, const Vec3Hints& hints, const glm::vec3& reset)
        {
            const std::string text(label);
            const glm::vec3 previous = value;

            const bool changed = ui::props::Vec3(text.c_str(), value, hints.Speed, &reset);
            if (!hints.Uniform)
                return changed;

            // Kept by the window, as it belongs to the editor rather than the component
            bool uniform = ui::stored::GetBool("##Uniform");

            // The last proportions that weren't all zero, for growing back from zero
            static constexpr std::array kShapeIds = { "##ShapeX", "##ShapeY", "##ShapeZ" };
            glm::vec3 shape;
            for (int axis = 0; axis < 3; ++axis)
                shape[axis] = ui::stored::GetFloat(kShapeIds[axis], 1.0f);

            if (changed && uniform)
                value = ScaleUniformly(previous, value, shape);

            if (value != glm::vec3(0.0f))
            {
                for (int axis = 0; axis < 3; ++axis)
                    ui::stored::SetFloat(kShapeIds[axis], value[axis]);
            }

            ui::props::Checkbox(("Uniform " + text).c_str(), uniform);
            ui::stored::SetBool("##Uniform", uniform);
            return changed;
        };

        widgets.Color = [](std::string_view label, Color& value, const Color& reset)
        {
            return ui::props::Color(std::string(label).c_str(), &value.Rgb.x, 3, &reset.Rgb.x);
        };

        widgets.Text = [unlabeled](std::string_view label, std::string& value, const std::string& reset)
        {
            if (unlabeled)
            {
                ui::NextItemFills();
                return ui::InputText("##" + std::string(label), value);
            }

            return ui::props::String(std::string(label).c_str(), value, &reset);
        };

        widgets.Choice = [](std::string_view label, size_t& index, std::span<const EnumName> names, size_t reset)
        {
            std::vector<std::string> labels;
            std::vector<const char*> items;

            for (const EnumName& name : names)
                labels.emplace_back(name.Label);

            for (const std::string& text : labels)
                items.push_back(text.c_str());

            int current = static_cast<int>(index);
            const int resetTo = static_cast<int>(reset);

            if (!ui::props::Combo(std::string(label).c_str(), current, items.data(), static_cast<int>(items.size()), &resetTo))
                return false;

            index = static_cast<size_t>(current);
            return true;
        };

        AssetFieldWidgets& assetWidgets = widgets.Extensions.Add<AssetFieldWidgets>();
        assetWidgets.Owner = owner;

        assetWidgets.Asset = [&context, owner](std::string_view label, AssetID& id, const TypeInfo& type, AssetID empty, AssetID reset, bool resettable)
        {
            ui::props::BeginRow(std::string(label).c_str());

            // The stored id is compared with the pick, so choosing what an empty one shows stores it
            bool changed = AssetField("##Asset", context, type, id, empty, { .Within = owner });
            ui::props::ResetTarget();

            if (ui::props::EndRow(resettable) && id != reset)
            {
                id = reset;
                changed = true;
            }

            return changed;
        };

        widgets.Extensions.Add<EntityFieldWidgets>().Entity = [&context](std::string_view label, EntityID& id)
        {
            return EntityField(label, context, id, { .None = "None", .Unset = "None", .Missing = "Missing entity" }, [](Entity) { return true; });
        };

        widgets.List = [](std::string_view label, size_t count, const std::function<bool()>& entries)
        {
            if (!ui::props::BeginList(std::string(label).c_str(), count))
                return false;

            const bool changed = entries();
            ui::props::EndList();
            return changed;
        };

        widgets.Entry = [](size_t index, const std::function<bool()>& draw)
        {
            const ui::IdScope scope(static_cast<int>(index));
            return draw();
        };

        widgets.Context = &context.Session.GetAssets();
        return widgets;
    }

    bool DrawField(const FieldInfo& field, MutAnyPtr target, const FieldWidgets& widgets)
    {
        const bool changed = field.Draw(target, widgets);

        if (!field.Tooltip.empty())
            ui::Tooltip(field.Tooltip);

        return changed;
    }
}
