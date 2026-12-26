#pragma once
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

#include <crimson/scene/component_builder.hpp>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/panel.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    class HierarchyPanel : public ui::Panel
    {
    public:
        explicit HierarchyPanel(EditorContext& context);

        // Opens what the entity is under, scrolls to it and marks it for a moment. What is selected stays so.
        void Ping(ConstEntity entity);
    protected:
        void Draw() override;
    private:
        // What the Create menus offer: Create Empty, and a preset of a component for each of the components'
        struct CreateOption
        {
            std::string Menu; // the submenu, empty for an item of Create itself
            std::string Name;
            const TypeInfo* Type = nullptr;
            const ComponentPreset* Preset = nullptr;
            std::optional<ui::MenuIcon> Icon;
            std::optional<ui::MenuIcon> SubmenuIcon;
        };

        // Empty first, then grouped by menu: meshes, lights, cameras and colliders, then the others as registered
        [[nodiscard]] std::vector<CreateOption> ListCreateOptions() const;
        [[nodiscard]] std::optional<ui::MenuIcon> PresetIcon(const TypeInfo& type, const ComponentPreset& preset) const;
        void Create(const CreateOption& option, ConstEntity parent);

        void DrawSearch();
        bool CollectMatches(entt::entity handle);
        void DrawEntity(entt::entity handle);

        // Makes the row that was drawn last take entities that are dropped on it
        void AcceptOnRow(ConstEntity entity, bool isOpen);

        // Makes the last item take entities that are dropped on it, which go last under the top, but for one that is
        // there already, which keeps its place
        void AcceptIntoTop();
        void DrawPing(ConstEntity entity);
        [[nodiscard]] float PingLeft(ConstEntity entity) const;
        void DrawCreateMenu(ConstEntity parent);
        void BeginRename(ConstEntity entity);
        void DrawRenameField(ConstEntity entity, const ui::TreeRow& row);
        void DeleteEntity(ConstEntity entity);
        void CopyToClipboard(ConstEntity entity);
        void PasteFromClipboard(ConstEntity target, bool asChild);
        void DuplicateEntity(ConstEntity entity);
    private:
        EditorContext& m_context;

        // Changes to the tree wait until the tree isn't being walked anymore
        std::vector<std::function<void()>> m_deferred;

        // The entity whose name is being edited in place, if any
        entt::entity m_renaming = entt::null;
        std::string m_renameName;
        bool m_focusRename = false;

        // While searching, what matches and what has a match under it, as only those are shown
        ui::SearchFilter m_filter;
        std::unordered_set<entt::entity> m_shown;

        EntityID m_pinged;
        double m_pingStart = 0.0;
        bool m_scrollToPinged = false;
        std::unordered_set<entt::entity> m_openOnce; // what the pinged entity is under, opened when it is drawn next
    };
}
