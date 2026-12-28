#include "crimson/editor/panels/component_fields.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "crimson/editor/list_edits.hpp"
#include "crimson/editor/panels/asset_field.hpp"
#include "crimson/editor/panels/entity_field.hpp"
#include "crimson/editor/rotation_angles.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    const char* TypeIcon(const TypeInfo& type, ConstAnyPtr target)
    {
        const auto& icon = type.Hints.Icon;
        return ui::icons::Named(icon ? icon(target) : std::string_view());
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

    static bool DrawInt(int32_t& value, const DrawRow& row)
    {
        return ui::props::Int(row.Label.c_str(), value, row.Hints.Speed, row.Hints.Range, &row.Reset.As<int32_t>());
    }

    static bool DrawFloat(float& value, const DrawRow& row)
    {
        return ui::props::Float(row.Label.c_str(), value, row.Hints.Speed, row.Hints.Range, &row.Reset.As<float>());
    }

    static bool DrawVec4(glm::vec4& value, const DrawRow& row)
    {
        return ui::props::Floats(row.Label.c_str(), std::span(&value.x, 4), row.Hints.Speed, row.Hints.Range, &row.Reset.As<glm::vec4>().x);
    }

    static bool DrawVec3(glm::vec3& value, const DrawRow& row)
    {
        const glm::vec3 previous = value;

        const bool changed = ui::props::Vec3(row.Label.c_str(), value, row.Hints.Speed, &row.Reset.As<glm::vec3>());
        if (!row.Hints.Uniform)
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

        ui::props::Checkbox(("Uniform " + row.Label).c_str(), uniform);
        ui::stored::SetBool("##Uniform", uniform);
        return changed;
    }

    // As angles, which stay as they were typed while they give exactly the rotation the value has. The rotation alone doesn't say
    // them: 270 would turn into -90, and an angle that is dragged could jump to the other angles of the same rotation.
    static bool DrawRotation(glm::quat& value, const DrawRow& row)
    {
        // Each rotation of a component has its own
        const ui::IdScope scope(row.Label);
        static constexpr std::array kTypedIds = { "##TypedX", "##TypedY", "##TypedZ" };

        glm::vec3 degrees;
        for (int axis = 0; axis < 3; ++axis)
            degrees[axis] = ui::stored::GetFloat(kTypedIds[axis]);

        if (rotation_angles::FromDegrees(degrees) != value)
            degrees = rotation_angles::ToDegrees(value);

        const glm::vec3 reset = rotation_angles::ToDegrees(row.Reset.As<glm::quat>());
        if (!ui::props::Vec3(row.Label.c_str(), degrees, row.Hints.Speed, &reset))
            return false;

        degrees = rotation_angles::CleanZeros(degrees);

        for (int axis = 0; axis < 3; ++axis)
            ui::stored::SetFloat(kTypedIds[axis], degrees[axis]);

        value = rotation_angles::FromDegrees(degrees);
        return true;
    }

    static bool DrawText(std::string& value, const DrawRow& row)
    {
        if (!row.Unlabeled)
            return ui::props::String(row.Label.c_str(), value, &row.Reset.As<std::string>());

        ui::NextItemFills();
        return ui::InputText("##" + row.Label, value);
    }

    static bool DrawEnum(MutAnyPtr value, const DrawRow& row)
    {
        const EnumAccess& access = value.Type()->Enum;
        std::vector<std::string> labels;
        std::vector<const char*> items;

        for (const EnumName& name : access.Names)
            labels.emplace_back(name.Label);

        for (const std::string& text : labels)
            items.push_back(text.c_str());

        int current = static_cast<int>(access.Get(value));
        const int resetTo = static_cast<int>(access.Get(row.Reset));

        if (!ui::props::Combo(row.Label.c_str(), current, items.data(), static_cast<int>(items.size()), &resetTo))
            return false;

        access.Set(value, static_cast<size_t>(current));
        return true;
    }

    bool DrawAssetRow(EditorContext& context, const std::string& label, const TypeInfo& type, AssetID& id, const AssetRowOptions& options)
    {
        ui::props::BeginRow(label.c_str());

        // The stored id is compared with the pick, so choosing what an empty one shows stores it
        bool changed = AssetField("##Asset", context, type, id, options.WhenEmpty, { .Imported = options.Imported });
        ui::props::ResetTarget();

        if (ui::props::EndRow(options.Resettable) && id != options.Reset)
        {
            id = options.Reset;
            changed = true;
        }

        return changed;
    }

    static bool DrawAsset(EditorContext& context, MutAnyPtr value, const DrawRow& row)
    {
        const AssetIdAccess& access = value.Type()->AssetId;
        AssetID id = access.Get(value);

        return DrawAssetRow(context, row.Label, *access.Refers, id, { .Resettable = row.Hints.Resettable })
            && SetAsset(value, id, context.Session.GetAssets().Database());
    }

    static bool DrawEntity(EditorContext& context, MutAnyPtr value, const DrawRow& row)
    {
        const EntityIdAccess& access = value.Type()->EntityId;
        const EntityID before = access.Get(value);
        EntityID id = before;

        ui::props::BeginRow(row.Label.c_str());
        EntityField("##Entity", context, id, { .Component = access.Refers });
        ui::props::ResetTarget();

        if (ui::props::EndRow(row.Hints.Resettable))
            id = access.Get(row.Reset);

        if (id == before)
            return false;

        access.Set(value, id);
        return true;
    }

    template <typename Tag>
    struct IdChoice
    {
        PersistentID<Tag> Id;
        std::string Text;
    };

    // One of the project's things of a kind. Missing names one that isn't there, and the tooltip says what that means.
    template <typename Tag>
    static bool DrawIdChoice(PersistentID<Tag>& id, const std::vector<IdChoice<Tag>>& choices, const PersistentID<Tag>& reset, const DrawRow& row,
                             std::string_view missing, std::string_view tooltip, const std::function<void()>& footer = {})
    {
        const PersistentID<Tag> before = id;
        const auto current = std::ranges::find(choices, before, &IdChoice<Tag>::Id);

        ui::props::BeginRow(row.Label.c_str());

        if (const ui::Combo combo("##Choice", current != choices.end() ? current->Text : missing); combo)
        {
            for (const IdChoice<Tag>& choice : choices)
            {
                if (ui::ListRow(choice.Text, { .Text = choice.Text, .Selected = choice.Id == before }).Clicked)
                    id = choice.Id;
            }

            if (footer)
                footer();
        }

        if (current == choices.end())
            ui::Tooltip(tooltip);

        ui::props::ResetTarget();

        if (ui::props::EndRow(row.Hints.Resettable))
            id = reset;

        return id != before;
    }

    static bool DrawAction(EditorContext& context, MutAnyPtr value, const DrawRow& row)
    {
        const ActionIdAccess& access = value.Type()->ActionId;

        std::vector<IdChoice<ActionTag>> choices{ { {}, "None" } };
        if (const auto& actions = context.Session.GetProjectSettings().Input)
        {
            for (const ActionMap& map : actions->Maps)
            {
                for (const InputAction& action : map.Actions)
                {
                    if (action.Kind == access.Kind)
                        choices.push_back({ action.Id, map.Name + " / " + action.Name });
                }
            }
        }

        ActionID id = access.Get(value);
        const auto openSettings = [&context, current = id]
        {
            ui::Separator();

            if (ui::ListRow("Open Input Settings", { .Text = "Open Input Settings" }).Clicked && context.ShowAction)
                context.ShowAction(current);
        };

        if (!DrawIdChoice(id, choices, access.Get(row.Reset), row, "Missing action",
                          "It isn't one of the project's input actions of this kind. The reference is kept, and works again once it is back.", openSettings))
            return false;

        access.Set(value, id);
        return true;
    }

    static bool DrawLayer(EditorContext& context, MutAnyPtr value, const DrawRow& row)
    {
        std::vector<IdChoice<CollisionLayerTag>> choices;
        if (const auto& physics = context.Session.GetProjectSettings().Physics)
        {
            for (const CollisionLayer& layer : physics->Layers)
                choices.push_back({ layer.Id, layer.Name });
        }

        return DrawIdChoice(value.As<CollisionLayerID>(), choices, row.Reset.As<CollisionLayerID>(), row, "Missing layer",
                            "It isn't one of the project's collision layers, so Default counts. The reference is kept, and works again once it is back.");
    }

    static bool DrawList(EditorContext& context, MutAnyPtr value, const DrawRow& row)
    {
        const ListAccess& list = value.Type()->List;
        const size_t count = list.Size(value);

        if (!ui::props::BeginList(row.Label.c_str(), count, ui::props::ListKind::Editable))
            return false;

        const AnyValue reset = AnyValue::New(*list.Element);
        bool changed = false;

        for (size_t index = 0; index < count; ++index)
        {
            // The elements' widgets don't share an id
            const ui::IdScope scope(static_cast<int>(index));
            const DrawRow element{ std::format("{} {}", row.Label, index), reset.View(), row.Hints };

            ui::props::NextEntry(index);
            changed = DrawValue(context, list.MutableAt(value, index), element) || changed;
        }

        // Once every entry is drawn, as it moves the elements the widgets point into
        if (const std::optional<ui::props::ListEdit> edit = ui::props::EndList())
        {
            ApplyListEdit(list, value, *edit);
            changed = true;
        }

        return changed;
    }

    static bool DrawMap(EditorContext& context, MutAnyPtr value, const DrawRow& row)
    {
        const MapAccess& map = value.Type()->Map;
        const std::vector<std::string> keys = map.Keys(value);

        if (!ui::props::BeginList(row.Label.c_str(), keys.size()))
            return false;

        const AnyValue reset = AnyValue::New(*map.Element);
        bool changed = false;

        for (const std::string& key : keys)
        {
            const ui::IdScope scope(key);
            changed = DrawValue(context, map.Insert(value, key), { key, reset.View(), row.Hints }) || changed;
        }

        ui::props::EndList();
        return changed;
    }

    static bool DrawStruct(EditorContext& context, MutAnyPtr value, const DrawRow& row)
    {
        if (!ui::props::BeginList(row.Label.c_str(), std::nullopt))
            return false;

        // Its fields don't share an id with those of the same name around it
        const ui::IdScope scope(row.Label);
        const bool changed = !DrawFields(context, value, row.Reset).empty();

        ui::props::EndList();
        return changed;
    }

    bool DrawValue(EditorContext& context, MutAnyPtr value, const DrawRow& row)
    {
        switch (value.Type()->Kind)
        {
            case ValueKind::Bool:     return ui::props::Checkbox(row.Label.c_str(), value.As<bool>(), &row.Reset.As<bool>());
            case ValueKind::Int:      return DrawInt(value.As<int32_t>(), row);
            case ValueKind::Float:    return DrawFloat(value.As<float>(), row);
            case ValueKind::Vec3:     return DrawVec3(value.As<glm::vec3>(), row);
            case ValueKind::Vec4:     return DrawVec4(value.As<glm::vec4>(), row);
            case ValueKind::Rotation: return DrawRotation(value.As<glm::quat>(), row);
            case ValueKind::Color:    return ui::props::Color(row.Label.c_str(), &value.As<Color>().Rgb.x, 3, &row.Reset.As<Color>().Rgb.x);
            case ValueKind::String:   return DrawText(value.As<std::string>(), row);
            case ValueKind::Enum:     return DrawEnum(value, row);
            case ValueKind::Asset:    return DrawAsset(context, value, row);
            case ValueKind::Entity:   return DrawEntity(context, value, row);
            case ValueKind::Action:   return DrawAction(context, value, row);
            case ValueKind::Layer:    return DrawLayer(context, value, row);
            case ValueKind::List:     return DrawList(context, value, row);
            case ValueKind::Map:      return DrawMap(context, value, row);
            case ValueKind::Struct:   return DrawStruct(context, value, row);
        }

        return false;
    }

    bool DrawField(EditorContext& context, const FieldInfo& field, MutAnyPtr owner, ConstAnyPtr defaults, bool unlabeled)
    {
        const FieldHints& hints = field.Hints;
        if (hints.VisibleIf && !hints.VisibleIf(owner))
            return false;

        const MutAnyPtr value = field.In(owner);
        const ConstAnyPtr reset = field.In(defaults);
        if (!value || !reset)
            return false;

        if (hints.Inline)
            return !DrawFields(context, value, reset).empty();

        // A row says it at its label, which a value without one has none of
        if (!unlabeled)
            ui::props::NextTooltip(hints.Tooltip);

        const bool changed = DrawValue(context, value, { hints.Label, reset, hints, unlabeled });

        if (unlabeled && !hints.Tooltip.empty())
            ui::Tooltip(hints.Tooltip);

        return changed;
    }

    std::vector<const FieldInfo*> DrawFields(EditorContext& context, MutAnyPtr owner, ConstAnyPtr defaults,
                                             const std::function<bool(const FieldInfo&)>& drawOwn)
    {
        std::vector<const FieldInfo*> changed;

        for (const FieldInfo& field : owner.Type()->Fields)
        {
            if (drawOwn && drawOwn(field))
                continue;

            if (DrawField(context, field, owner, defaults))
                changed.push_back(&field);
        }

        return changed;
    }
}
