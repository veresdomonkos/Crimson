#include "crimson/editor/panels/add_component_menu.hpp"

#include <algorithm>

#include <crimson/core/lowercase.hpp>
#include <crimson/physics/native_behaviours.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/native_types.hpp>
#include <crimson/types/any_value.hpp>
#include <crimson/types/type_registry.hpp>

#include "crimson/editor/panels/kind_look.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/search_popup.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    constexpr const char* kId = "AddComponent";
    constexpr float kListHeight = 400.0f;

    // Whether the engine brought the type, rather than the project's own code
    static bool IsEngines(const TypeInfo& type)
    {
        static const TypeRegistry engine = []
        {
            TypeRegistry types;
            RegisterNativeTypes(types);
            RegisterNativeBehaviours(types);
            return types;
        }();

        return engine.Contains(type);
    }

    // What can be added and has the search in its name, the engine's before the others, each by name
    static std::vector<const TypeInfo*> Matching(const TypeRegistry& types, const std::string& search)
    {
        const std::string needle = Lowercase(search);
        std::vector<const TypeInfo*> matching;

        for (const TypeInfo& type : Components(types))
        {
            if (ComponentOf(type)->Addable && Lowercase(type.Name).contains(needle))
                matching.push_back(&type);
        }

        std::ranges::sort(matching, {}, [](const TypeInfo* type) { return std::pair(!IsEngines(*type), Lowercase(type->Name)); });
        return matching;
    }

    void AddComponentMenu::Draw(EditorContext& context, ConstEntity entity)
    {
        if (ui::AddButton("Add Component", ui::Popup::IsOpen(kId)))
        {
            ui::Popup::Open(kId);
            m_search.clear();
            m_highlighted = nullptr;
        }

        DrawList(context, entity, ui::item::Bounds());
    }

    void AddComponentMenu::DrawList(EditorContext& context, ConstEntity entity, ui::Rect anchor)
    {
        ui::SearchPopup popup(kId, { .Anchor = anchor, .ListHeight = kListHeight, .Hint = "Search components" }, m_search);
        if (!popup)
            return;

        const std::vector<const TypeInfo*> matching = Matching(context.Session.GetTypes(), m_search);

        std::vector<const TypeInfo*> addable;
        std::ranges::copy_if(matching, std::back_inserter(addable), [&](const TypeInfo* type) { return !entity.Has(*type); });

        // A search lights what it finds first, for Enter to take it
        if (popup.SearchChanged())
            m_highlighted = m_search.empty() || addable.empty() ? nullptr : addable.front();

        const auto highlighted = std::ranges::find(addable, m_highlighted);
        bool moved = false;

        if (const int step = popup.Step().y; step != 0 && !addable.empty())
        {
            const auto at = highlighted == addable.end() ? 0 : std::clamp(static_cast<int>(highlighted - addable.begin()) + step, 0, static_cast<int>(addable.size()) - 1);
            m_highlighted = addable[at];
            moved = true;
        }

        const TypeInfo* picked = popup.Confirmed() && std::ranges::contains(addable, m_highlighted) ? m_highlighted : nullptr;

        if (matching.empty())
            popup.Note("Nothing found");

        for (size_t index = 0; index < matching.size(); ++index)
        {
            const TypeInfo& type = *matching[index];
            const bool engines = IsEngines(type);

            if (index == 0 || engines != IsEngines(*matching[index - 1]))
                popup.Heading(engines ? "Engine" : "My Scripts");

            const bool present = entity.Has(type);

            const ui::IdScope scope(type.Id);
            const ui::ListRowResult line = popup.Line("##Component", {
                .Text = type.Name,
                .Detail = present ? "already there" : "",
                .Icon = ComponentIcon(type),
                .IconColor = ComponentColor(type),
                .Highlighted = &type == m_highlighted,
                .Enabled = !present,
                .Tooltip = type.Hints.Description });

            if (line.Clicked)
                picked = &type;

            if (moved && &type == m_highlighted)
                ui::ScrollIntoView();
        }

        if (!picked)
            return;

        context.Deferred.emplace_back([&context, picked, entity]
        {
            if (!entity || entity.Has(*picked))
                return;

            // What the scene would add with it is put first, so that undo takes it back too, all as one step
            SceneEditor& editor = context.Session.GetSceneEditor();
            const std::string step = "Add " + picked->Name;
            for (const TypeInfo* required : entity.GetEntities()->MissingRequired(entity.GetRaw(), *picked))
                editor.Put(entity, AnyValue::New(*required), step);

            editor.Put(entity, AnyValue::New(*picked), step);
        });

        popup.Close();
    }
}
