#include "crimson/editor/panels/entity_field.hpp"

#include <optional>
#include <variant>

#include "crimson/editor/panels/entity_drag.hpp"
#include "crimson/editor/panels/entity_look.hpp"
#include "crimson/editor/ui/reference_field.hpp"
#include "crimson/editor/ui/drag_drop.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"

namespace crimson::editor
{
    // Whether the entity can be named by a field that asks for the component, or for any entity without one
    static bool Fits(ConstEntity entity, const TypeInfo* component)
    {
        return entity && (!component || entity.Has(*component));
    }

    // The entity with the id, if a field that asks for the component can name it
    static ConstEntity FindFitting(const Scene& scene, EntityID id, const TypeInfo* component)
    {
        const ConstEntity entity = scene.FindEntity(id);
        return Fits(entity, component) ? entity : ConstEntity{};
    }

    // Makes the last item accept dropped entities that fit. Returns the entity on the frame it is dropped, and an invalid one
    // otherwise. It draws no highlight, which is DrawDropHighlight's.
    static ConstEntity AcceptOnLastItem(const Scene& scene, const TypeInfo* component)
    {
        const auto dropped = ui::drag_drop::Accept<entt::entity>(entity_drag::kPayload, [&](entt::entity handle) { return Fits(scene.GetEntity(handle), component); }, ui::drag_drop::DropLook::None);
        return dropped ? scene.GetEntity(*dropped) : ConstEntity{};
    }

    // While an entity that fits is dragged over the field
    static void DrawDropHighlight(const Scene& scene, const TypeInfo* component, const ui::Rect& rect)
    {
        const auto dragged = ui::drag_drop::Dragged<entt::entity>(entity_drag::kPayload);
        if (dragged && Fits(scene.GetEntity(*dragged), component))
            ui::drag_drop::Highlight(rect);
    }

    std::string EntityFieldText(const ProjectSession& session, EntityID id, const EntityFieldOptions& options)
    {
        const Scene& scene = session.GetScene();

        if (id)
        {
            const ConstEntity entity = FindFitting(scene, id, options.Component);
            return entity ? EntityName(session, entity) : "Missing " + (options.Component ? options.Component->Name : std::string("entity"));
        }

        const ConstEntity standIn = FindFitting(scene, options.WhenEmpty, options.Component);
        return standIn ? options.None + " (" + EntityName(session, standIn) + ")" : options.None;
    }

    bool EntityField(const char* id, EditorContext& context, EntityID& current, const EntityFieldOptions& options)
    {
        const Scene& scene = context.Session.GetScene();
        const ui::ReferenceFrame frame(id);

        const ConstEntity dropped = AcceptOnLastItem(scene, options.Component);

        const ConstEntity shown = FindFitting(scene, current ? current : options.WhenEmpty, options.Component);

        if (frame.NameClicked() && shown)
            context.ShowEntity(shown);

        const KindLook kind = shown ? EntityLook(shown, context.Session.GetTypes()) : LookOf(EntityKind::Empty);

        ui::ReferenceLook look{
            .Icon = kind.Icon,
            .IconColor = shown ? kind.Color : ui::theme::TextMuted,
            .Text = EntityFieldText(context.Session, current, options),
            .Missing = current && !shown,
            .Empty = !shown,
            .Picking = context.Picker.IsOpenFor(frame.Owner()) };

        if (shown)
        {
            look.Context = EntityLocation(context.Session, shown);
            look.Tooltip = look.Text + (look.Context.empty() ? "" : " " + look.Context);
        }
        else if (look.Missing)
        {
            const std::string missing = options.Component ? "It isn't in the scene, or has no " + options.Component->Name : std::string("It isn't in the scene");
            look.Tooltip = missing + ". The reference is kept, and works again once it is back.";
        }

        if (frame.Draw(look))
            context.Picker.Open(frame.Owner(), entity_picker::Content(context, options.Component, options.None), current, frame.PickerAnchor());

        DrawDropHighlight(scene, options.Component, frame.Bounds());

        const EntityID before = current;

        if (dropped)
            current = dropped.Get<IdComponent>().Id;

        if (const std::optional<PickerKey> picked = context.Picker.TakeChoice(frame.Owner()))
            current = std::get<EntityID>(*picked);

        return current != before;
    }

    namespace entity_picker
    {
        static void AddEntries(const ProjectSession& session, ConstEntity entity, const TypeInfo* component, std::vector<PickerEntry>& entries)
        {
            if (Fits(entity, component))
            {
                const KindLook kind = EntityLook(entity, session.GetTypes());

                entries.push_back({
                    .Key = entity.Get<IdComponent>().Id,
                    .Name = EntityName(session, entity),
                    .Within = EntityPath(session, entity),
                    .Context = EntityLocation(session, entity),
                    .Icon = kind.Icon,
                    .IconColor = kind.Color });
            }

            for (const entt::entity child : entity.Get<RelationshipComponent>().Children)
                AddEntries(session, session.GetScene().GetEntity(child), component, entries);
        }

        std::vector<PickerEntry> Entries(const ProjectSession& session, const TypeInfo* component, std::string_view none)
        {
            std::vector<PickerEntry> entries{ PickerEntry{ .Key = EntityID{}, .Name = std::string(none), .Unsearched = true } };

            for (const ConstEntity top : session.GetListed())
                AddEntries(session, top, component, entries);

            return entries;
        }

        PickerContent Content(const EditorContext& context, const TypeInfo* component, std::string_view none)
        {
            return {
                .Kind = component ? component->Name : std::string("Entity"),
                .Entries = Entries(context.Session, component, none) };
        }
    }
}
