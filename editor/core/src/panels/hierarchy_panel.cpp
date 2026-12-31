#include "crimson/editor/panels/hierarchy_panel.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>

#include <crimson/physics/physics_components.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>

#include "crimson/editor/entity_commands.hpp"
#include "crimson/editor/panels/asset_drag.hpp"
#include "crimson/editor/panels/asset_drop.hpp"
#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/panels/entity_drag.hpp"
#include "crimson/editor/panels/entity_look.hpp"
#include "crimson/editor/ui/drag_drop.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    static constexpr ui::Shortcut kRename{ Key::F2 };
    static constexpr ui::Shortcut kDelete{ Key::Delete };
    static constexpr ui::Shortcut kCopy{ Key::C, KeyModifiers::Control };
    static constexpr ui::Shortcut kPaste{ Key::V, KeyModifiers::Control };
    static const ui::Shortcut kPasteAsChild{ Key::V, KeyModifiers::Control | KeyModifiers::Shift };
    static constexpr ui::Shortcut kDuplicate{ Key::D, KeyModifiers::Control };

    // Where the commands sit in the main menu: Edit after Undo and Redo, and Create after it
    constexpr int kCopyPriority = 112;
    constexpr int kPastePriority = 113;
    constexpr int kPasteAsChildPriority = 114;
    constexpr int kDuplicatePriority = 115;
    constexpr int kRenamePriority = 130;
    constexpr int kDeletePriority = 131;
    constexpr int kCreateEmptyPriority = 200;
    constexpr int kCreatePresetPriority = 210;

    // How long an entity that a field pointed at stays marked
    constexpr float kPingSeconds = 1.5f;

    HierarchyPanel::HierarchyPanel(EditorContext& context)
        : ui::Panel({ .Title = "Hierarchy", .Icon = ui::icons::kEntity, .Slot = ui::DockSlot::Left }),
          m_context(context)
    {
        const std::vector<CreateOption> options = ListCreateOptions();

        for (size_t i = 0; i < options.size(); ++i)
        {
            const CreateOption option = options[i];
            const std::string path = option.Menu.empty() ? "Create/" + option.Name : "Create/" + option.Menu + "/" + option.Name;

            AddCommand({ .MenuPath = path, .Priority = i == 0 ? kCreateEmptyPriority : kCreatePresetPriority + static_cast<int>(i) - 1,
                         .Enabled = [this] { return CanAddTo(m_context.Session.GetTop()); },
                         .Run = [this, option] { Create(option, m_context.Session.GetTop()); },
                         .Icon = option.Icon, .SubmenuIcon = option.SubmenuIcon });
        }
    }

    std::vector<ui::Command> HierarchyPanel::EntityCommands()
    {
        const auto selected = [this] { return m_context.Session.GetSelected(); };

        // A text field doesn't claim Ctrl+D, so typing in the search or rename field must not reach the entities, and while
        // flying, the same keys move the camera
        const auto free = [] { return !ui::input::IsTyping() && !ui::input::MouseDown(MouseButton::Right); };

        return {
            { .MenuPath = "Edit/Copy", .Priority = kCopyPriority, .Shortcuts = { kCopy },
              .Enabled = [free, selected] { return free() && entity_commands::CanCopy(selected()); },
              .Run = [this, selected] { CopyToClipboard(selected()); } },

            { .MenuPath = "Edit/Paste", .Priority = kPastePriority, .Shortcuts = { kPaste },
              .Enabled = [this, free, selected] { return free() && entity_commands::CanPaste(m_context.Session, selected(), false); },
              .Run = [this, selected] { PasteFromClipboard(selected(), false); } },

            { .MenuPath = "Edit/Paste as Child", .Priority = kPasteAsChildPriority, .Shortcuts = { kPasteAsChild },
              .Enabled = [this, free, selected] { return free() && entity_commands::CanPaste(m_context.Session, selected(), true); },
              .Run = [this, selected] { PasteFromClipboard(selected(), true); } },

            { .MenuPath = "Edit/Duplicate", .Priority = kDuplicatePriority, .Shortcuts = { kDuplicate },
              .Enabled = [this, free, selected] { return free() && entity_commands::CanMove(m_context.Session, selected()); },
              .Run = [this, selected] { DuplicateEntity(selected()); } },

            { .MenuPath = "Edit/Rename", .Priority = kRenamePriority, .Shortcuts = { kRename },
              .Enabled = [free, selected] { return free() && entity_commands::CanCopy(selected()); },
              .Run = [this, selected] { BeginRename(selected()); } },

            { .MenuPath = "Edit/Delete", .Priority = kDeletePriority, .Shortcuts = { kDelete },
              .Enabled = [this, free, selected] { return free() && entity_commands::CanMove(m_context.Session, selected()); },
              .Run = [this, selected] { DeleteEntity(selected()); } }
        };
    }

    void HierarchyPanel::Draw()
    {
        const Scene& scene = m_context.Session.GetScene();
        const ConstEntity top = m_context.Session.GetTop();

        if (!m_context.Session.GetAssets().Database().GetInfo(m_context.Session.GetSceneAsset()))
            ui::Text("No scene is open, this won't be saved", ui::TextStyle::Muted);

        DrawSearch();
        ui::SetCursor(ui::Cursor() + glm::vec2(0.0f, ui::theme::Scaled(ui::theme::SpaceS) - ui::ItemSpacing().y));

        const bool searching = m_filter.IsActive();
        m_shown.clear();

        const std::vector<ConstEntity> listed = m_context.Session.GetListed();

        if (searching)
        {
            for (const ConstEntity top : listed)
                CollectMatches(top.GetRaw());
        }

        m_rows.clear();

        for (const ConstEntity top : listed)
            DrawEntity(top.GetRaw(), 0);

        DropOnRows();

        if (searching && m_shown.empty())
            ui::EmptyHint("No entity has that in its name");
        else if (CanAddTo(top) && top.Get<RelationshipComponent>().Children.empty())
            ui::EmptyHint("Right-click to create an entity, or drop a mesh here or into the Scene view");

        // The rest of the panel: clicking clears the selection
        ui::RestArea("##HierarchyBackground");

        if (ui::item::Clicked())
            m_context.Session.SelectEntity({});

        if (const ui::ContextMenu menu("##HierarchyContext"); menu)
        {
            const ui::Disabled disabled(!CanAddTo(top));

            if (const ui::Menu create("Create"); create)
                DrawCreateMenu(top);

            ui::MenuSeparator();

            if (ui::MenuItem("Paste", ToText(kPaste)))
                PasteFromClipboard({}, false);
        }

        // The entity may have gone while its name was being edited
        if (m_renaming != entt::null && !scene.Entities().Valid(m_renaming))
            m_renaming = entt::null;

        for (const auto& action : m_deferred)
            action();

        m_deferred.clear();
    }

    void HierarchyPanel::Ping(ConstEntity entity)
    {
        if (!entity)
            return;

        Reveal(entity);
        m_pinged = entity.Get<IdComponent>().Id;
        m_pingStart = ui::input::Time();
    }

    void HierarchyPanel::Reveal(ConstEntity entity)
    {
        if (m_filter.IsActive() && !m_shown.contains(entity.GetRaw()))
            m_filter.Clear();

        const Scene& scene = m_context.Session.GetScene();

        for (ConstEntity above = scene.GetEntity(entity.Get<RelationshipComponent>().Parent); above; above = scene.GetEntity(above.Get<RelationshipComponent>().Parent))
            m_closed.erase(above.Get<IdComponent>().Id);

        m_revealed = entity.Get<IdComponent>().Id;

        // Opens the panel if it is closed, and brings its tab to the front
        Show();
    }

    // Scrolls to the row that was drawn last if it is one to be shown
    void HierarchyPanel::DrawPing(ConstEntity entity)
    {
        if (entity.Get<IdComponent>().Id != m_revealed)
            return;

        ui::ScrollHere(0.5f);
        m_revealed = {};
    }

    // How much is left of the mark of the entity a field pointed at
    float HierarchyPanel::PingLeft(ConstEntity entity) const
    {
        if (entity.Get<IdComponent>().Id != m_pinged)
            return 0.0f;

        return std::max(0.0f, 1.0f - static_cast<float>(ui::input::Time() - m_pingStart) / kPingSeconds);
    }

    void HierarchyPanel::DeleteEntity(ConstEntity entity)
    {
        // Not the panel's own list, as the panel may be closed when the key is pressed
        m_context.Deferred.emplace_back([this, entity] { m_context.Session.GetSceneEditor().Destroy(entity); });
    }

    // They wait for the end of the frame like the Scene view's do, as a menu runs them while the panel may not be drawn. The
    // clipboard is read when they run.
    void HierarchyPanel::CopyToClipboard(ConstEntity entity)
    {
        m_context.Deferred.emplace_back([this, entity]
        {
            const std::string text = entity_commands::Copy(m_context.Session, entity);
            if (!text.empty())
                ui::input::SetClipboard(text);
        });
    }

    void HierarchyPanel::PasteFromClipboard(ConstEntity target, bool asChild)
    {
        m_context.Deferred.emplace_back([this, target, asChild]
        {
            entity_commands::Paste(m_context.Session, ui::input::GetClipboard(), target, asChild);
        });
    }

    void HierarchyPanel::DuplicateEntity(ConstEntity entity)
    {
        m_context.Deferred.emplace_back([this, entity] { entity_commands::Duplicate(m_context.Session, entity); });
    }

    void HierarchyPanel::DrawSearch()
    {
        ui::NextItemFills();
        ui::SearchBox("##Search", m_filter, "Search");
    }

    // Marks an entity to be shown when its name matches or something under it does, and says whether it is
    bool HierarchyPanel::CollectMatches(entt::entity handle)
    {
        const ConstEntity entity = m_context.Session.GetScene().GetEntity(handle);

        bool shown = m_filter.Matches(EntityName(m_context.Session, entity));

        // Every child, not only up to the first match, as each one can be shown on its own
        for (const entt::entity child : entity.Get<RelationshipComponent>().Children)
            shown = CollectMatches(child) || shown;

        if (shown)
            m_shown.insert(handle);

        return shown;
    }

    void HierarchyPanel::DrawEntity(entt::entity handle, int depth)
    {
        // A search shows only what matches and what leads to it, opened up to it
        const bool searching = m_filter.IsActive();
        if (searching && !m_shown.contains(handle))
            return;

        const Scene& scene = m_context.Session.GetScene();
        const ConstEntity entity = scene.GetEntity(handle);

        const auto& relationship = entity.Get<RelationshipComponent>();
        const std::string name = EntityName(m_context.Session, entity);
        const EntityID id = entity.Get<IdComponent>().Id;

        // What comes from an instance's scene can only be looked at
        const bool readOnly = entity.Has<InstancedComponent>();
        const bool isInstance = entity.Has<SceneInstanceComponent>();
        const bool isTop = entity == m_context.Session.GetTop();

        const ui::IdScope scope(static_cast<int>(std::hash<EntityID>{}(id)));
        const bool renaming = handle == m_renaming;

        const KindLook look = EntityLook(m_context.Session, entity);
        const std::string tooltip = IconTooltip(entity);
        const auto dragged = ui::drag_drop::Dragged<entt::entity>(entity_drag::kPayload);

        // Double-clicking looks at it, so only the arrow opens and closes. Held over, a row opens by DropOnRows.
        const ui::TreeRow row("##Entity", ui::TreeRowOptions{
            .Icon = look.Icon,
            .IconColor = look.Color,
            .Label = name,
            .Selected = m_context.Session.GetSelected() == entity,
            .Leaf = relationship.Children.empty(),
            .Open = searching || !m_closed.contains(id),
            .Muted = readOnly || entity.Has<InactiveInHierarchyComponent>() || (!isTop && !entity.Has<NameComponent>()),
            .Ping = PingLeft(entity),
            .Renaming = renaming,
            .Dragged = dragged == handle,
            .DropInto = m_dropInto == id,
            .IconTooltip = tooltip,
            .OpensWhenHeld = false
        });

        m_rows.push_back({ .Entity = handle, .Box = ui::item::Bounds(), .Depth = depth, .Closed = !row.IsOpen() && !relationship.Children.empty() });

        if (row.Toggled() && !m_closed.erase(id))
            m_closed.insert(id);

        if (row.Clicked())
            m_context.Session.SelectEntity(entity);

        if (!renaming && ui::item::DoubleClicked() && !ui::item::ToggledOpen())
        {
            m_context.Session.SelectEntity(entity);
            m_context.FocusEntity(entity);
        }

        DrawPing(entity);
        entity_drag::DragFromLastItem(m_context.Session, entity);

        if (!readOnly)
        {
            if (const ui::ContextMenu menu("##EntityContext"); menu)
            {
                const bool canMove = entity_commands::CanMove(m_context.Session, entity);

                if (CanAddTo(entity))
                {
                    if (const ui::Menu create("Create"); create)
                        DrawCreateMenu(entity);

                    ui::MenuSeparator();
                }

                if (ui::MenuItem("Copy", ToText(kCopy)))
                    CopyToClipboard(entity);

                if (ui::MenuItem("Paste", ToText(kPaste), entity_commands::CanPaste(m_context.Session, entity, false)))
                    PasteFromClipboard(entity, false);

                if (ui::MenuItem("Paste as Child", ToText(kPasteAsChild), entity_commands::CanPaste(m_context.Session, entity, true)))
                    PasteFromClipboard(entity, true);

                if (ui::MenuItem("Duplicate", ToText(kDuplicate), canMove))
                    DuplicateEntity(entity);

                if (isInstance)
                {
                    ui::MenuSeparator();

                    const bool canUnpack = entity_commands::CanUnpack(m_context.Session, entity);

                    if (ui::MenuItem("Unpack", {}, canUnpack))
                        m_context.Deferred.emplace_back([this, entity] { m_context.Session.GetSceneEditor().Unpack(entity); });

                    if (!canUnpack)
                        ui::Tooltip("Its scene is missing, can't be read or contains this one, so there is nothing to unpack");
                }

                ui::MenuSeparator();

                if (ui::MenuItem("Rename", ToText(kRename)))
                    BeginRename(entity);

                if (ui::MenuItem("Delete", ToText(kDelete), canMove))
                    DeleteEntity(entity);
            }
        }

        if (renaming)
            DrawRenameField(entity, row);

        if (row.IsOpen())
        {
            for (const entt::entity child : relationship.Children)
                DrawEntity(child, depth + 1);
        }
    }

    std::string HierarchyPanel::IconTooltip(ConstEntity entity) const
    {
        if (const auto* instance = entity.TryGet<SceneInstanceComponent>())
        {
            const AssetInfo* info = m_context.Session.GetAssets().Database().GetInfo(instance->Scene);
            return info ? info->Path : "A placed scene that is missing";
        }

        std::string components;

        for (const TypeInfo& type : Components(m_context.Session.GetTypes()))
        {
            if (type.InlineInFile || !entity.Find(type))
                continue;

            components += (components.empty() ? "" : "\n") + std::string(type.Name);
        }

        return components.empty() ? "No components" : components;
    }

    std::vector<hierarchy_drop::Row> HierarchyPanel::DropRows(entt::entity dragged, const std::function<bool(ConstEntity)>& holds,
        const std::function<bool(ConstEntity)>& takes) const
    {
        std::vector<hierarchy_drop::Row> rows;
        int draggedDepth = -1; // while walking what is under what is dragged

        for (const ShownRow& shown : m_rows)
        {
            const ConstEntity entity = m_context.Session.GetScene().GetEntity(shown.Entity);

            if (shown.Depth <= draggedDepth)
                draggedDepth = -1;
            if (shown.Entity == dragged)
                draggedDepth = shown.Depth;

            const bool isDragged = shown.Entity == dragged || (draggedDepth >= 0 && shown.Depth > draggedDepth);
            rows.push_back({ .Depth = shown.Depth, .Holds = holds(entity), .Takes = takes(entity), .Dragged = isDragged });
        }

        return rows;
    }

    std::optional<hierarchy_drop::Target> HierarchyPanel::ChooseDrop(std::span<const hierarchy_drop::Row> rows, int depth, bool between)
    {
        const ui::Rect& first = m_rows.front().Box;

        m_target = hierarchy_drop::Choose(rows, { .Y = ui::input::MousePosition().y - first.Min.y, .RowHeight = first.Size().y,
                                                  .Hold = ui::theme::Scaled(3.0f), .Depth = depth, .Between = between }, m_hover);
        return m_target;
    }

    void HierarchyPanel::DropOnRows()
    {
        const auto dragged = ui::drag_drop::Dragged<entt::entity>(entity_drag::kPayload);
        const auto asset = ui::drag_drop::Dragged<AssetID>(asset_drag::kPayload);
        m_target.reset();
        m_dropInto = {};

        if ((!dragged && !asset) || m_rows.empty())
        {
            m_hover = {};
            m_heldOver = {};
            return;
        }

        const Scene& scene = m_context.Session.GetScene();
        const ui::Rect& first = m_rows.front().Box;

        // From the first row to the bottom of the panel, and at least to under the last row
        const float bottom = std::max(ui::Cursor().y + ui::Available().y, m_rows.back().Box.Max.y + first.Size().y * 0.5f);
        const ui::Rect area{ first.Min, glm::vec2(first.Max.x, bottom) };

        if (dragged)
        {
            const bool canMove = entity_commands::CanMove(m_context.Session, scene.GetEntity(*dragged));
            const auto holds = [](ConstEntity entity) { return CanAddTo(entity); };
            const std::vector<hierarchy_drop::Row> rows = DropRows(*dragged, holds, holds);

            // It keeps the level it has, until it is moved sideways from where it was grabbed
            const auto own = std::ranges::find(m_rows, *dragged, &ShownRow::Entity);
            const int depth = (own == m_rows.end() ? 1 : own->Depth)
                + hierarchy_drop::LevelsMoved(ui::input::MousePosition().x - ui::drag_drop::GrabbedAt().x, ui::tree::Indent());

            const auto dropped = ui::drag_drop::AcceptArea<entt::entity>(entity_drag::kPayload, area,
                [&](entt::entity) { return canMove && ChooseDrop(rows, depth, true).has_value(); });

            if (dropped)
                Move(*dropped, *m_target);
        }
        else if (const AssetInfo* info = m_context.Session.GetAssets().Database().GetInfo(*asset); info && asset_drop::Takes(m_context, *info->Type))
        {
            const bool makes = asset_drop::MakesEntity(m_context, *info->Type);
            const bool can = !makes || asset_drop::CanMake(m_context, *info);

            const auto holds = [can](ConstEntity entity) { return can && CanAddTo(entity); };
            const auto takes = [&](ConstEntity entity) { return makes ? holds(entity) : asset_drop::CanGive(m_context, entity, *info->Type); };
            const std::vector<hierarchy_drop::Row> rows = DropRows(entt::null, holds, takes);

            // An asset has no level of its own, so the mouse's place says which
            const float fromFirst = ui::input::MousePosition().x - first.Min.x - ui::tree::IconStart(1);
            const int depth = 1 + static_cast<int>(std::lround(fromFirst / ui::tree::Indent()));

            const auto dropped = ui::drag_drop::AcceptArea<AssetID>(asset_drag::kPayload, area,
                [&](const AssetID&) { return ChooseDrop(rows, depth, makes).has_value(); });

            if (dropped)
                DropAsset(*dropped, *m_target);
        }

        ui::drag_drop::ScrollAtEdges();
        OpenHeldRow();

        if (!m_target)
            return;

        if (m_target->Into)
            m_dropInto = scene.GetEntity(m_rows[m_target->Parent].Entity).Get<IdComponent>().Id;
        else
            ui::drag_drop::InsertionLine(first.Min.x + ui::tree::IconStart(m_target->Depth), first.Min.y + static_cast<float>(m_target->Line) * first.Size().y);
    }

    void HierarchyPanel::OpenHeldRow()
    {
        constexpr double kSeconds = 0.5;

        if (!m_target || !m_target->Into || !m_rows[m_target->Parent].Closed)
        {
            m_heldOver = {};
            return;
        }

        const EntityID id = m_context.Session.GetScene().GetEntity(m_rows[m_target->Parent].Entity).Get<IdComponent>().Id;

        if (id != m_heldOver)
        {
            m_heldOver = id;
            m_heldSince = ui::input::Time();
        }
        else if (ui::input::Time() - m_heldSince >= kSeconds)
        {
            m_closed.erase(id);
        }
    }

    // Among the parent's children without the one that is moved, as SceneEditor::Place counts them
    size_t HierarchyPanel::IndexUnder(ConstEntity parent, const hierarchy_drop::Target& target, entt::entity moved) const
    {
        std::vector<entt::entity> children = parent.Get<RelationshipComponent>().Children;

        // After itself is where it is
        if (!target.Into && target.After >= 0 && m_rows[target.After].Entity == moved)
            return static_cast<size_t>(std::ranges::find(children, moved) - children.begin());

        std::erase(children, moved);

        if (target.Into)
            return children.size();
        if (target.After < 0)
            return 0;

        return static_cast<size_t>(std::ranges::find(children, m_rows[target.After].Entity) - children.begin()) + 1;
    }

    void HierarchyPanel::Move(entt::entity moved, const hierarchy_drop::Target& target)
    {
        const Scene& scene = m_context.Session.GetScene();
        const ConstEntity entity = scene.GetEntity(moved);
        const ConstEntity parent = scene.GetEntity(m_rows[target.Parent].Entity);

        m_context.Deferred.emplace_back([this, entity, parent, index = IndexUnder(parent, target, moved)]
        {
            if (!entity || !parent || !m_context.Session.GetSceneEditor().Place(entity, parent, index))
                return;

            m_closed.erase(parent.Get<IdComponent>().Id);
            m_context.Session.SelectEntity(entity);
        });
    }

    void HierarchyPanel::DropAsset(AssetID asset, const hierarchy_drop::Target& target)
    {
        const Scene& scene = m_context.Session.GetScene();
        const ConstEntity parent = scene.GetEntity(m_rows[target.Parent].Entity);
        const AssetInfo* info = m_context.Session.GetAssets().Database().GetInfo(asset);
        if (!info)
            return;

        const bool makes = asset_drop::MakesEntity(m_context, *info->Type);
        const size_t index = makes ? IndexUnder(parent, target, entt::null) : 0;

        m_context.Deferred.emplace_back([this, asset, parent, index, makes]
        {
            if (!parent)
                return;

            if (!makes)
            {
                asset_drop::Give(m_context, asset, parent);
                m_context.Session.SelectEntity(parent);
                return;
            }

            const ConstEntity made = asset_drop::Make(m_context, asset, parent);
            if (!made)
                return;

            m_context.Session.GetSceneEditor().Place(made, parent, index);
            m_closed.erase(parent.Get<IdComponent>().Id);
            m_context.Session.SelectEntity(made);
        });
    }

    // It starts with what the row shows, also for an entity without a name
    void HierarchyPanel::BeginRename(ConstEntity entity)
    {
        Reveal(entity);
        m_renameName = EntityName(m_context.Session, entity);
        m_renaming = entity.GetRaw();
        m_focusRename = true;
    }

    // Enter or clicking away keeps the new name, Escape keeps the old one
    void HierarchyPanel::DrawRenameField(ConstEntity entity, const ui::TreeRow& row)
    {
        const bool entered = row.Rename(m_renameName, m_focusRename);
        m_focusRename = false;

        if (!entered && !ui::item::Deactivated())
            return;

        m_renaming = entt::null;

        if (!entered && ui::input::KeyPressed(Key::Escape))
            return;

        // A name of only spaces would leave nothing to click in the tree
        std::string name = m_renameName;
        name.erase(0, name.find_first_not_of(" \t"));
        name.erase(name.find_last_not_of(" \t") + 1);

        if (!name.empty())
            m_deferred.emplace_back([this, entity, name = std::move(name)]
            {
                if (!entity)
                    return;

                // What it is called without a name isn't one
                if (name == NameWhenNone(m_context.Session, entity))
                    m_context.Session.GetSceneEditor().Remove(entity, TypeOf<NameComponent>(), "Rename");
                else
                    m_context.Session.GetSceneEditor().Put(entity, AnyValue::Of(NameComponent{ name }), "Rename");
            });
    }

    std::vector<HierarchyPanel::CreateOption> HierarchyPanel::ListCreateOptions() const
    {
        std::vector<CreateOption> options{ CreateOption{ .Name = "Empty", .Icon = ui::MenuIcon{ ui::icons::kEntity } } };

        // A submenu for each menu the components' presets name, in the order the components were registered
        const TypeRegistry& types = m_context.Session.GetTypes();

        std::vector<std::string_view> menus;
        for (const TypeInfo& type : Components(types))
        {
            for (const ComponentPreset& preset : ComponentOf(type)->Presets)
            {
                if (std::ranges::find(menus, preset.Menu) == menus.end())
                    menus.push_back(preset.Menu);
            }
        }

        // What is looked for the most comes first, and what is registered later at the end
        const auto rank = [](const CreateOption& option)
        {
            const TypeInfo* const order[] = { &TypeOf<MeshRendererComponent>(), &TypeOf<LightComponent>(), &TypeOf<CameraComponent>(),
                                              &TypeOf<ColliderComponent>(), &TypeOf<TriggerComponent>() };
            return std::ranges::find(order, option.Type) - std::begin(order);
        };

        std::vector<std::vector<CreateOption>> groups;

        for (const std::string_view menu : menus)
        {
            std::vector<CreateOption>& group = groups.emplace_back();

            for (const TypeInfo& type : Components(types))
            {
                for (const ComponentPreset& preset : ComponentOf(type)->Presets)
                {
                    if (preset.Menu == menu)
                        group.push_back(CreateOption{ .Menu = std::string(menu), .Name = preset.Name, .Type = &type, .Preset = &preset,
                                                      .Icon = PresetIcon(type, preset) });
                }
            }

            // In a submenu it is on the submenu's line, and on the items only where it tells them apart, like the kinds of light
            if (menu.empty())
                continue;

            const std::optional<ui::MenuIcon> first = group.front().Icon;
            const bool differ = std::ranges::any_of(group, [&](const CreateOption& option)
            {
                return option.Icon && first && option.Icon->Icon != first->Icon;
            });

            for (CreateOption& option : group)
            {
                option.SubmenuIcon = first;

                if (!differ)
                    option.Icon.reset();
            }
        }

        std::ranges::stable_sort(groups, {}, [&](const std::vector<CreateOption>& group) { return rank(group.front()); });

        for (const std::vector<CreateOption>& group : groups)
            options.insert(options.end(), group.begin(), group.end());

        return options;
    }

    // The icon of what the preset makes, in the color of its kind
    std::optional<ui::MenuIcon> HierarchyPanel::PresetIcon(const TypeInfo& type, const ComponentPreset& preset) const
    {
        AnyValue component = AnyValue::New(type);
        component.Patch([&](MutAnyPtr target) { preset.Apply(target, m_context.Session.GetAssets().Database()); });

        const char* const icon = TypeIcon(type, component.View());
        if (!icon)
            return std::nullopt;

        std::optional<ui::Color> color;
        if (&type == &TypeOf<MeshRendererComponent>())
            color = ui::theme::KindMesh;
        else if (&type == &TypeOf<LightComponent>())
            color = ui::theme::KindLight;
        else if (&type == &TypeOf<CameraComponent>())
            color = ui::theme::KindCamera;
        else if (&type == &TypeOf<ColliderComponent>() || &type == &TypeOf<TriggerComponent>())
            color = ui::theme::KindPhysics;

        return ui::MenuIcon{ icon, color };
    }

    void HierarchyPanel::Create(const CreateOption& option, ConstEntity parent)
    {
        m_deferred.emplace_back([this, option, parent]
        {
            SceneEditor& editor = m_context.Session.GetSceneEditor();

            const ConstEntity created = editor.Create(option.Preset ? option.Preset->Name : "Entity", parent);
            if (!created)
                return;

            if (option.Type)
            {
                AnyValue component = AnyValue::New(*option.Type);
                component.Patch([&](MutAnyPtr target) { option.Preset->Apply(target, m_context.Session.GetAssets().Database()); });
                editor.Put(created, std::move(component));
            }

            m_context.Session.SelectEntity(created);
        });
    }

    void HierarchyPanel::DrawCreateMenu(ConstEntity parent)
    {
        const std::vector<CreateOption> options = ListCreateOptions();

        for (size_t i = 0; i < options.size();)
        {
            if (options[i].Menu.empty())
            {
                if (ui::MenuItem(options[i].Name, {}, true, options[i].Icon))
                    Create(options[i], parent);

                ++i;
                continue;
            }

            // The options of a menu are next to each other
            size_t end = i;
            while (end < options.size() && options[end].Menu == options[i].Menu)
                ++end;

            if (const ui::Menu menu(options[i].Menu, options[i].SubmenuIcon); menu)
            {
                for (size_t j = i; j < end; ++j)
                {
                    if (ui::MenuItem(options[j].Name, {}, true, options[j].Icon))
                        Create(options[j], parent);
                }
            }

            i = end;
        }
    }
}
