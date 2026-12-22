#include "crimson/editor/panels/component_fields.hpp"

#include <array>
#include <format>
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
        if (entity.Has<InstancedComponent>())
            return;

        if (accepts(entity))
            entities.push_back(entity);

        for (const entt::entity child : entity.Get<RelationshipComponent>().Children)
            CollectEntities(scene, child, accepts, entities);
    }

    const char* TypeIcon(const TypeInfo& type, ConstAnyPtr target)
    {
        const auto& icon = EditorHintsOf(type).Icon;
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

    // The field's hints of its value type, or that type's defaults
    template <typename H>
    static H HintsOn(const FieldInfo& field)
    {
        const H* hints = field.Facets.Find<H>();
        return hints ? *hints : H{};
    }

    static bool DrawVec3(const std::string& label, glm::vec3& value, const Vec3Hints& hints, const glm::vec3& reset)
    {
        const glm::vec3 previous = value;

        const bool changed = ui::props::Vec3(label.c_str(), value, hints.Speed, &reset);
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

        ui::props::Checkbox(("Uniform " + label).c_str(), uniform);
        ui::stored::SetBool("##Uniform", uniform);
        return changed;
    }

    static bool DrawChoice(const std::string& label, const EnumFacet& choice, MutAnyPtr value, ConstAnyPtr reset)
    {
        std::vector<std::string> labels;
        std::vector<const char*> items;

        for (const EnumName& name : choice.Names)
            labels.emplace_back(name.Label);

        for (const std::string& text : labels)
            items.push_back(text.c_str());

        int current = static_cast<int>(choice.Get(value));
        const int resetTo = static_cast<int>(choice.Get(reset));

        if (!ui::props::Combo(label.c_str(), current, items.data(), static_cast<int>(items.size()), &resetTo))
            return false;

        choice.Set(value, static_cast<size_t>(current));
        return true;
    }

    // A row that picks an asset of the type. An empty one shows what it stands for, and a reset puts the other id back.
    static bool DrawAssetRow(EditorContext& context, const std::string& label, const TypeInfo& type, AssetID& id, AssetID whenEmpty,
                             AssetID reset, bool resettable, AssetID within)
    {
        ui::props::BeginRow(label.c_str());

        // The stored id is compared with the pick, so choosing what an empty one shows stores it
        bool changed = AssetField("##Asset", context, type, id, whenEmpty, { .Within = within });
        ui::props::ResetTarget();

        if (ui::props::EndRow(resettable) && id != reset)
        {
            id = reset;
            changed = true;
        }

        return changed;
    }

    // One row per output of the remap's type that the owner's last import made, which shows the sub-asset itself while the
    // row has no entry
    static bool DrawSubAssetRows(EditorContext& context, const std::string& label, MutAnyPtr value, AssetID owner)
    {
        const MapFacet& map = *value.Type()->Facets.Find<MapFacet>();
        const AssetRefFacet& reference = *map.Element->Facets.Find<AssetRefFacet>();
        const AssetDatabase& database = context.Session.GetAssets().Database();

        std::vector<std::string> names;
        if (owner)
        {
            for (const ImportedOutput& output : database.OutputsOf(owner))
            {
                if (output.Type == reference.Asset)
                    names.push_back(output.Name);
            }
        }

        if (names.empty() || !ui::props::BeginList(label.c_str(), names.size()))
            return false;

        bool changed = false;

        for (size_t index = 0; index < names.size(); ++index)
        {
            const ui::IdScope scope(static_cast<int>(index));
            const std::string& name = names[index];
            const AssetID own = AssetID::FromName(owner, name);

            const ConstAnyPtr entry = map.Find(value, name);
            AssetID picked = entry ? reference.Get(entry) : own;

            // An empty row is none, and a reset goes back to the sub-asset
            if (!DrawAssetRow(context, name, *reference.Asset, picked, AssetID{}, own, true, owner))
                continue;

            if (picked == own)
            {
                map.Erase(value, name);
                changed = true;
                continue;
            }

            AnyValue row = map.Element->Value->Construct();
            row.Patch([&](MutAnyPtr element)
            {
                if (reference.Set(element, picked, database))
                {
                    map.Insert(value, name, element);
                    changed = true;
                }
            });
        }

        ui::props::EndList();
        return changed;
    }

    static bool DrawValue(EditorContext& context, const FieldInfo& field, ConstAnyPtr target, const std::string& label, MutAnyPtr value,
                          ConstAnyPtr reset, const FieldDrawOptions& options);

    // One row per entry, as a list is usually short and each entry has a meaning of its own, like a slot. The list is sized
    // to its entries only in a copy, so looking at it changes nothing, and an edit takes the whole copy.
    static bool DrawList(EditorContext& context, const FieldInfo& field, ConstAnyPtr target, const std::string& label, const ListFacet& list,
                         MutAnyPtr value, const FieldDrawOptions& options)
    {
        const AssetManager& assets = context.Session.GetAssets();
        std::vector<ListEntry> entries;

        if (const auto& own = ComponentHintsOf(field).Entries)
        {
            entries = own(target, assets);
        }
        else
        {
            for (size_t index = 0; index < list.Size(value); ++index)
                entries.push_back({ .Label = std::format("{} {}", label, index) });
        }

        AnyValue shown = value.Type()->Value->Copy(value);
        bool changed = false;

        shown.Patch([&](MutAnyPtr copy)
        {
            list.Resize(copy, entries.size());

            if (!ui::props::BeginList(label.c_str(), entries.size()))
                return;

            for (size_t index = 0; index < entries.size(); ++index)
            {
                // The entries' widgets don't share an id
                const ui::IdScope scope(static_cast<int>(index));

                AnyValue reset = list.Element->Value->Construct();
                if (const AssetRefFacet* reference = list.Element->Facets.Find<AssetRefFacet>())
                    reset.Patch([&](MutAnyPtr element) { reference->Set(element, entries[index].Empty, assets.Database()); });

                changed = DrawValue(context, field, target, entries[index].Label, list.MutableAt(copy, index), reset.View(), options) || changed;
            }

            ui::props::EndList();
        });

        if (changed)
            value.Type()->Value->Assign(value, shown.View());

        return changed;
    }

    // The widget of a value, by its type. An asset field that is empty shows what the reset value holds, and a reset empties it.
    static bool DrawValue(EditorContext& context, const FieldInfo& field, ConstAnyPtr target, const std::string& label, MutAnyPtr value,
                          ConstAnyPtr reset, const FieldDrawOptions& options)
    {
        if (bool* flag = value.TryAs<bool>())
        {
            const bool resetTo = reset.As<bool>();
            return ui::props::Checkbox(label.c_str(), *flag, &resetTo);
        }

        if (int32_t* number = value.TryAs<int32_t>())
        {
            const NumberHints hints = HintsOn<NumberHints>(field);
            const auto [min, max] = hints.Range.value_or(std::pair{ 0.0f, 0.0f });
            const int32_t resetTo = reset.As<int32_t>();
            return ui::props::Int(label.c_str(), *number, hints.Speed, static_cast<int>(min), static_cast<int>(max), &resetTo);
        }

        if (float* number = value.TryAs<float>())
        {
            const NumberHints hints = HintsOn<NumberHints>(field);
            const auto [min, max] = hints.Range.value_or(std::pair{ 0.0f, 0.0f });
            const float resetTo = reset.As<float>();
            return ui::props::Float(label.c_str(), *number, hints.Speed, min, max, &resetTo);
        }

        if (glm::vec3* vector = value.TryAs<glm::vec3>())
            return DrawVec3(label, *vector, HintsOn<Vec3Hints>(field), reset.As<glm::vec3>());

        if (Color* color = value.TryAs<Color>())
            return ui::props::Color(label.c_str(), &color->Rgb.x, 3, &reset.As<Color>().Rgb.x);

        if (std::string* text = value.TryAs<std::string>())
        {
            if (options.Unlabeled)
            {
                ui::NextItemFills();
                return ui::InputText("##" + label, *text);
            }

            return ui::props::String(label.c_str(), *text, &reset.As<std::string>());
        }

        if (EntityID* id = value.TryAs<EntityID>())
        {
            ui::props::BeginRow(label.c_str());
            const bool changed = EntityField("##Value", context, *id, { .None = "None", .Unset = "None", .Missing = "Missing entity" }, [](Entity) { return true; });
            ui::props::EndRow(false);
            return changed;
        }

        const TypeInfo& type = *value.Type();

        if (const EnumFacet* choice = type.Facets.Find<EnumFacet>())
            return DrawChoice(label, *choice, value, reset);

        if (const AssetRefFacet* reference = type.Facets.Find<AssetRefFacet>())
        {
            AssetID id = reference->Get(value);
            if (!DrawAssetRow(context, label, *reference->Asset, id, reference->Get(reset), AssetID{}, EditorHintsOf(field).Resettable, options.ImportOwner))
                return false;

            return reference->Set(value, id, context.Session.GetAssets().Database());
        }

        if (type.Facets.Find<SubAssetRowsFacet>())
            return DrawSubAssetRows(context, label, value, options.ImportOwner);

        if (const ListFacet* list = type.Facets.Find<ListFacet>())
            return DrawList(context, field, target, label, *list, value, options);

        // What a document's own values mean, like a material's properties, is for what knows them
        return false;
    }

    bool DrawField(EditorContext& context, const FieldInfo& field, MutAnyPtr target, ConstAnyPtr defaults, const FieldDrawOptions& options)
    {
        const FieldEditorHints& hints = EditorHintsOf(field);
        if (hints.VisibleIf && !hints.VisibleIf(target))
            return false;

        const MutAnyPtr value = field.In(target);
        const ConstAnyPtr reset = field.In(defaults);
        if (!value || !reset)
            return false;

        const bool changed = DrawValue(context, field, target, hints.Label, value, reset, options);

        if (!hints.Tooltip.empty())
            ui::Tooltip(hints.Tooltip);

        return changed;
    }
}
