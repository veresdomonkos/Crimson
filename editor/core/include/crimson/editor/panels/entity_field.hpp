#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/panels/picker_window.hpp"

namespace crimson::editor
{
    struct EntityFieldOptions
    {
        // The component an entity has to have to be picked or dropped, or null for any entity
        const TypeInfo* Component = nullptr;

        // What no entity is called, in the field and in its picker
        std::string None = "None";

        // The entity an empty field stands for, which it shows after what None says
        EntityID WhenEmpty;
    };

    // What a field shows for an entity: its name, "None", "Automatic (Eyes)" for an empty one that stands for another, or
    // "Missing Camera" for one that isn't in the scene or doesn't have the component
    [[nodiscard]] std::string EntityFieldText(const Scene& scene, EntityID id, const EntityFieldOptions& options);

    // A field that names an entity of the open scene, also one inside an instance: its icon, its name, then in muted text
    // where it is, and a button that opens the picker. An entity can be dropped on it from the Hierarchy, and clicking the name
    // shows it there. Returns true when another was picked or dropped. The picker's choice arrives on the frame after it was made.
    bool EntityField(const char* id, EditorContext& context, EntityID& current, const EntityFieldOptions& options = {});

    namespace entity_picker
    {
        // What the picker lists for entities: no entity first, under the name it is given, then those that have the component,
        // in the order of the Hierarchy, each with where it is
        [[nodiscard]] std::vector<PickerEntry> Entries(const Scene& scene, const TypeRegistry& types, const TypeInfo* component, std::string_view none);

        // For a field that asks for the component. The context has to outlive it, as it does the window it has.
        [[nodiscard]] PickerContent Content(EditorContext& context, const TypeInfo* component, std::string none);
    }
}
