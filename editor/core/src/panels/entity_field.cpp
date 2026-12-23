#include "crimson/editor/panels/entity_field.hpp"

#include <optional>
#include <utility>
#include <variant>

#include "crimson/editor/panels/entity_drag.hpp"
#include "crimson/editor/panels/entity_look.hpp"
#include "crimson/editor/panels/reference_field.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"

namespace crimson::editor
{
    // The entity with the id, if a field that asks for the component can name it
    static ConstEntity FindFitting(const Scene& scene, EntityID id, const TypeInfo* component)
    {
        const ConstEntity entity = scene.FindEntity(id);
        return entity_drag::Fits(entity, component) ? entity : ConstEntity{};
    }

    std::string EntityFieldText(const Scene& scene, EntityID id, const EntityFieldOptions& options)
    {
        if (id)
        {
            const ConstEntity entity = FindFitting(scene, id, options.Component);
            return entity ? std::string(DisplayName(entity)) : "Missing " + (options.Component ? options.Component->Name : std::string("entity"));
        }

        const ConstEntity standIn = FindFitting(scene, options.WhenEmpty, options.Component);
        return standIn ? options.None + " (" + std::string(DisplayName(standIn)) + ")" : options.None;
    }

    bool EntityField(const char* id, EditorContext& context, EntityID& current, const EntityFieldOptions& options)
    {
        const Scene& scene = context.Session.GetScene();
        const ReferenceFrame frame(id, false);

        const ConstEntity dropped = entity_drag::AcceptOnLastItem(scene, options.Component);

        const ConstEntity shown = FindFitting(scene, current ? current : options.WhenEmpty, options.Component);

        if (frame.NameClicked() && shown)
            context.ShowEntity(shown);

        ReferenceLook look{
            .Icon = shown ? EntityIcon(shown, context.Session.GetTypes()) : ui::icons::kEntity,
            .IconColor = ui::theme::TextMuted,
            .Text = EntityFieldText(scene, current, options),
            .Missing = current && !shown,
            .Picking = context.Picker.IsOpenFor(frame.Owner()) };

        if (shown)
        {
            look.Context = EntityLocation(shown);
            look.Tooltip = look.Text + (look.Context.empty() ? "" : " " + look.Context);
        }
        else if (look.Missing)
        {
            const std::string missing = options.Component ? "It isn't in the scene, or has no " + options.Component->Name : std::string("It isn't in the scene");
            look.Tooltip = missing + ". The reference is kept, and works again once it is back.";
        }

        if (frame.Draw(look))
            context.Picker.Open(frame.Owner(), entity_picker::Content(context, options.Component, options.None), current, frame.Below());

        entity_drag::DrawDropHighlight(scene, options.Component, frame.Bounds(), ui::FrameRounding());

        const EntityID before = current;

        if (dropped)
            current = dropped.Get<IdComponent>().Id;

        if (const std::optional<PickerKey> picked = context.Picker.TakeChoice(frame.Owner()))
            current = std::get<EntityID>(*picked);

        return current != before;
    }

    namespace entity_picker
    {
        static void AddEntries(const Scene& scene, entt::entity handle, const TypeRegistry& types, const TypeInfo* component, std::vector<PickerEntry>& entries)
        {
            const ConstEntity entity = scene.GetEntity(handle);

            if (entity_drag::Fits(entity, component))
            {
                entries.push_back({
                    .Key = entity.Get<IdComponent>().Id,
                    .Name = std::string(DisplayName(entity)),
                    .Within = EntityPath(entity),
                    .Context = EntityLocation(entity),
                    .Icon = EntityIcon(entity, types),
                    .IconColor = ui::theme::TextMuted });
            }

            for (const entt::entity child : entity.Get<RelationshipComponent>().Children)
                AddEntries(scene, child, types, component, entries);
        }

        std::vector<PickerEntry> Entries(const Scene& scene, const TypeRegistry& types, const TypeInfo* component, std::string_view none)
        {
            std::vector<PickerEntry> entries{ PickerEntry{ .Key = EntityID{}, .Name = std::string(none) } };

            for (const entt::entity root : scene.GetRoots())
                AddEntries(scene, root, types, component, entries);

            return entries;
        }

        PickerContent Content(EditorContext& context, const TypeInfo* component, std::string none)
        {
            return {
                .Title = "Select " + (component ? component->Name : std::string("Entity")),
                .Entries = [&context, component, none = std::move(none)] { return Entries(context.Session.GetScene(), context.Session.GetTypes(), component, none); } };
        }
    }
}
