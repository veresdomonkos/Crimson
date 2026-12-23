#include "crimson/editor/panels/component_fields.hpp"

#include <array>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "crimson/editor/panels/asset_field.hpp"
#include "crimson/editor/rotation_angles.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    // The entities that are accepted, in the order the Hierarchy shows them. What is inside an instance can't be referenced.
    static void CollectEntities(const Scene& scene, entt::entity handle, const std::function<bool(ConstEntity)>& accepts, std::vector<ConstEntity>& entities)
    {
        const ConstEntity entity = scene.GetEntity(handle);
        if (entity.Has<InstancedComponent>())
            return;

        if (accepts(entity))
            entities.push_back(entity);

        for (const entt::entity child : entity.Get<RelationshipComponent>().Children)
            CollectEntities(scene, child, accepts, entities);
    }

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

    bool EntityField(std::string_view label, EditorContext& context, EntityID& id, const EntityFieldText& text, const std::function<bool(ConstEntity)>& accepts)
    {
        const Scene& scene = context.Session.GetScene();

        const auto nameOf = [](ConstEntity entity) { return std::string(DisplayName(entity)); };

        std::string preview;
        if (!id)
            preview = text.Unset;
        else if (const ConstEntity referenced = scene.FindEntity(id); referenced && accepts(referenced))
            preview = nameOf(referenced);
        else
            preview = text.Missing;

        const ui::Combo combo(label, preview);
        if (!combo)
            return false;

        EntityID chosen = id;

        if (ui::Selectable(text.None, !id))
            chosen = {};

        std::vector<ConstEntity> entities;
        for (const entt::entity root : scene.GetRoots())
            CollectEntities(scene, root, accepts, entities);

        for (const ConstEntity entity : entities)
        {
            const EntityID entityId = entity.Get<IdComponent>().Id;

            const ui::IdScope scope(entityId.ToString());
            if (ui::Selectable(nameOf(entity), entityId == id))
                chosen = entityId;
        }

        if (chosen == id)
            return false;

        id = chosen;
        return true;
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
        bool changed = AssetField("##Asset", context, type, id, options.WhenEmpty, { .Within = options.Within });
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

    static bool DrawEntity(EditorContext& context, EntityID& value, const DrawRow& row)
    {
        ui::props::BeginRow(row.Label.c_str());
        const bool changed = EntityField("##Value", context, value, { .None = "None", .Unset = "None", .Missing = "Missing entity" }, [](ConstEntity) { return true; });
        ui::props::EndRow(false);
        return changed;
    }

    static bool DrawList(EditorContext& context, MutAnyPtr value, const DrawRow& row)
    {
        const ListAccess& list = value.Type()->List;
        const size_t count = list.Size(value);

        if (!ui::props::BeginList(row.Label.c_str(), count))
            return false;

        const AnyValue reset = AnyValue::New(*list.Element);
        bool changed = false;

        for (size_t index = 0; index < count; ++index)
        {
            // The elements' widgets don't share an id
            const ui::IdScope scope(static_cast<int>(index));
            const DrawRow element{ std::format("{} {}", row.Label, index), reset.View(), row.Hints };
            changed = DrawValue(context, list.MutableAt(value, index), element) || changed;
        }

        ui::props::EndList();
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
            case ValueKind::Entity:   return DrawEntity(context, value.As<EntityID>(), row);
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

        const bool changed = DrawValue(context, value, { hints.Label, reset, hints, unlabeled });

        if (!hints.Tooltip.empty())
            ui::Tooltip(hints.Tooltip);

        return changed;
    }

    std::vector<const FieldInfo*> DrawFields(EditorContext& context, MutAnyPtr owner, ConstAnyPtr defaults,
                                             const std::function<bool(const FieldInfo&)>& drawnElsewhere)
    {
        std::vector<const FieldInfo*> changed;

        for (const FieldInfo& field : owner.Type()->Fields)
        {
            if (drawnElsewhere && drawnElsewhere(field))
                continue;

            if (DrawField(context, field, owner, defaults))
                changed.push_back(&field);
        }

        return changed;
    }
}
