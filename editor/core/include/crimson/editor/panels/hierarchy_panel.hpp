#pragma once
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

#include <crimson/scene/component_builder.hpp>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/panels/hierarchy_drop.hpp"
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

        // The entities whose children aren't shown, which the rest are
        [[nodiscard]] const std::unordered_set<EntityID>& Closed() const { return m_closed; }
        void SetClosed(std::unordered_set<EntityID> closed) { m_closed = std::move(closed); }

        // What acts on the selected entity, from the Edit menu or a key, wherever the focus is
        [[nodiscard]] std::vector<ui::Command> EntityCommands();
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

        // A row as it was drawn this frame
        struct ShownRow
        {
            entt::entity Entity = entt::null;
            ui::Rect Box;
            int Depth = 0;
            bool Closed = false; // it has children that aren't shown
        };

        void DrawSearch();
        bool CollectMatches(entt::entity handle);
        void DrawEntity(entt::entity handle, int depth);
        [[nodiscard]] std::string IconTooltip(ConstEntity entity) const;

        // Where an entity or an asset that is dragged over the rows goes, which is marked, and done when it is let go
        void DropOnRows();
        [[nodiscard]] std::vector<hierarchy_drop::Row> DropRows(entt::entity dragged, const std::function<bool(ConstEntity)>& holds,
            const std::function<bool(ConstEntity)>& takes) const;
        [[nodiscard]] std::optional<hierarchy_drop::Target> ChooseDrop(std::span<const hierarchy_drop::Row> rows, int depth, bool between);
        void Move(entt::entity moved, const hierarchy_drop::Target& target);
        void DropAsset(AssetID asset, const hierarchy_drop::Target& target);
        [[nodiscard]] size_t IndexUnder(ConstEntity parent, const hierarchy_drop::Target& target, entt::entity moved) const;
        void OpenHeldRow();

        void DrawPing(ConstEntity entity);
        [[nodiscard]] float PingLeft(ConstEntity entity) const;
        void DrawCreateMenu(ConstEntity parent);
        void BeginRename(ConstEntity entity);

        // Opens what it is under, so its row is shown, and scrolls to it
        void Reveal(ConstEntity entity);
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

        // By the entity's id and not its handle, so that what is closed stays closed in the copy that play mode shows
        std::unordered_set<EntityID> m_closed;

        std::vector<ShownRow> m_rows;
        hierarchy_drop::Hover m_hover;
        std::optional<hierarchy_drop::Target> m_target;
        EntityID m_dropInto;

        // The closed row that something has been held onto, and since when
        EntityID m_heldOver;
        double m_heldSince = 0.0;

        // While searching, what matches and what has a match under it, as only those are shown
        ui::SearchFilter m_filter;
        std::unordered_set<entt::entity> m_shown;

        EntityID m_pinged;
        double m_pingStart = 0.0;
        bool m_scrollToPinged = false;
        EntityID m_revealed; // scrolled to when it is drawn next
    };
}
