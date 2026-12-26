#include "crimson/editor/panels/hierarchy_panel.hpp"

#include <algorithm>
#include <filesystem>
#include <string>

#include <crimson/scene/component_types.hpp>
#include <crimson/scene/components.hpp>

#include "crimson/editor/entity_commands.hpp"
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
        // A text field doesn't claim Ctrl+D, so typing in the search or rename field must not reach the entities
        AddCommand({ .MenuPath = "Edit/Copy", .Priority = kCopyPriority, .Shortcuts = { kCopy },
                     .Enabled = [this] { return !ui::input::IsTyping() && entity_commands::CanCopy(m_context.Session.GetSelected()); },
                     .Run = [this] { CopyToClipboard(m_context.Session.GetSelected()); } });

        AddCommand({ .MenuPath = "Edit/Paste", .Priority = kPastePriority, .Shortcuts = { kPaste },
                     .Enabled = [this] { return !ui::input::IsTyping() && entity_commands::CanPaste(m_context.Session, m_context.Session.GetSelected(), false); },
                     .Run = [this] { PasteFromClipboard(m_context.Session.GetSelected(), false); } });

        AddCommand({ .MenuPath = "Edit/Paste as Child", .Priority = kPasteAsChildPriority, .Shortcuts = { kPasteAsChild },
                     .Enabled = [this] { return !ui::input::IsTyping() && entity_commands::CanPaste(m_context.Session, m_context.Session.GetSelected(), true); },
                     .Run = [this] { PasteFromClipboard(m_context.Session.GetSelected(), true); } });

        AddCommand({ .MenuPath = "Edit/Duplicate", .Priority = kDuplicatePriority, .Shortcuts = { kDuplicate },
                     .Enabled = [this] { return !ui::input::IsTyping() && entity_commands::CanMove(m_context.Session, m_context.Session.GetSelected()); },
                     .Run = [this] { DuplicateEntity(m_context.Session.GetSelected()); } });

        AddCommand({ .MenuPath = "Edit/Rename", .Priority = kRenamePriority, .Shortcuts = { kRename },
                     .Enabled = [this] { return entity_commands::CanCopy(m_context.Session.GetSelected()); },
                     .Run = [this] { BeginRename(m_context.Session.GetSelected()); } });

        AddCommand({ .MenuPath = "Edit/Delete", .Priority = kDeletePriority, .Shortcuts = { kDelete },
                     .Enabled = [this] { return entity_commands::CanMove(m_context.Session, m_context.Session.GetSelected()); },
                     .Run = [this] { DeleteEntity(m_context.Session.GetSelected()); } });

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

    void HierarchyPanel::Draw()
    {
        const Scene& scene = m_context.Session.GetScene();
        const ConstEntity top = m_context.Session.GetTop();

        if (const AssetInfo* info = m_context.Session.GetAssets().Database().GetInfo(m_context.Session.GetSceneAsset()))
        {
            const std::string name = std::filesystem::path(info->Path).stem().string();
            ui::Text((m_context.Session.IsSceneChanged() ? "* " : "") + name, ui::TextStyle::Muted);
            ui::Tooltip(info->Path);
        }
        else
        {
            ui::Text("No scene is open, this won't be saved", ui::TextStyle::Muted);
        }

        DrawSearch();
        ui::Separator();

        const bool searching = m_filter.IsActive();
        m_shown.clear();

        const std::vector<ConstEntity> listed = m_context.Session.GetListed();

        if (searching)
        {
            for (const ConstEntity top : listed)
                CollectMatches(top.GetRaw());
        }

        for (const ConstEntity top : listed)
            DrawEntity(top.GetRaw());
        m_openOnce.clear();

        if (searching && m_shown.empty())
            ui::EmptyHint("No entity has that in its name");
        else if (CanAddTo(top) && top.Get<RelationshipComponent>().Children.empty())
            ui::EmptyHint("Right-click to create an entity, or drop a mesh into the Scene view");

        // The rest of the panel: clicking clears the selection, dropping puts it last under the top, unless it is there already
        ui::RestArea("##HierarchyBackground");

        if (ui::item::Clicked())
            m_context.Session.SelectEntity({});

        AcceptIntoTop();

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

        if (m_filter.IsActive() && !m_shown.contains(entity.GetRaw()))
            m_filter.Clear();

        const Scene& scene = m_context.Session.GetScene();

        for (ConstEntity above = scene.GetEntity(entity.Get<RelationshipComponent>().Parent); above; above = scene.GetEntity(above.Get<RelationshipComponent>().Parent))
            m_openOnce.insert(above.GetRaw());

        m_pinged = entity.Get<IdComponent>().Id;
        m_pingStart = ui::input::Time();
        m_scrollToPinged = true;

        // Opens the panel if it is closed, and brings its tab to the front
        Show();
    }

    // Scrolls to the row that was drawn last if it is the entity a field pointed at
    void HierarchyPanel::DrawPing(ConstEntity entity)
    {
        if (entity.Get<IdComponent>().Id != m_pinged || !m_scrollToPinged)
            return;

        ui::ScrollHere(0.5f);
        m_scrollToPinged = false;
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
        m_deferred.emplace_back([this, entity] { m_context.Session.GetSceneEditor().Destroy(entity); });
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

    void HierarchyPanel::DrawEntity(entt::entity handle)
    {
        // A search shows only what matches and what leads to it, opened up to it
        const bool searching = m_filter.IsActive();
        if (searching && !m_shown.contains(handle))
            return;

        const Scene& scene = m_context.Session.GetScene();
        const ConstEntity entity = scene.GetEntity(handle);

        const auto& relationship = entity.Get<RelationshipComponent>();
        const std::string name = EntityName(m_context.Session, entity);

        // What comes from an instance's scene can only be looked at
        const bool readOnly = entity.Has<InstancedComponent>();
        const bool isInstance = entity.Has<SceneInstanceComponent>();
        const bool isTop = entity == m_context.Session.GetTop();

        // By the entity's id and not its handle, so that what is open stays open in the copy that play mode shows
        const ui::IdScope scope(static_cast<int>(std::hash<EntityID>{}(entity.Get<IdComponent>().Id)));
        const bool renaming = handle == m_renaming;

        // Double-clicking renames, so only the arrow opens and closes
        const ui::TreeRow row("##Entity", ui::TreeRowOptions{
            .Icon = EntityIcon(entity, m_context.Session.GetTypes()),
            .Label = isInstance ? name + " [scene]" : name,
            .Selected = m_context.Session.GetSelected() == entity,
            .Leaf = relationship.Children.empty(),
            .DefaultOpen = true,
            .ForceOpen = searching || m_openOnce.contains(handle),
            .Muted = readOnly || entity.Has<InactiveInHierarchyComponent>() || (!isTop && !entity.Has<NameComponent>()),
            .Ping = PingLeft(entity),
            .Renaming = renaming
        });

        if (row.Clicked())
            m_context.Session.SelectEntity(entity);

        if (!readOnly && !renaming && ui::item::DoubleClicked() && !ui::item::ToggledOpen())
            BeginRename(entity);

        DrawPing(entity);
        entity_drag::DragFromLastItem(m_context.Session, entity);

        if (isTop)
            AcceptIntoTop();
        else if (!readOnly)
            AcceptOnRow(entity, row.IsOpen());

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
                DrawEntity(child);
        }
    }

    // Dropping between rows puts the entity there, and onto one makes it a child, which an instance has no room for
    void HierarchyPanel::AcceptOnRow(ConstEntity entity, bool isOpen)
    {
        const Scene& scene = m_context.Session.GetScene();
        const auto canDrop = [&](entt::entity payload) { return payload != entity.GetRaw() && entity_commands::CanMove(m_context.Session, scene.GetEntity(payload)); };

        if (const auto dropped = ui::drag_drop::AcceptRow<entt::entity>(entity_drag::kPayload, CanAddTo(entity), canDrop))
        {
            m_deferred.emplace_back([this, moved = dropped->first, zone = dropped->second, entity, isOpen]
            {
                entity_commands::Reorder(m_context.Session, m_context.Session.GetScene().GetEntity(moved), entity, zone, isOpen);
            });
        }
    }

    void HierarchyPanel::AcceptIntoTop()
    {
        const Scene& scene = m_context.Session.GetScene();
        const auto canDrop = [&](entt::entity payload) { return CanAddTo(m_context.Session.GetTop()) && entity_commands::CanMove(m_context.Session, scene.GetEntity(payload)); };

        if (const auto dropped = ui::drag_drop::Accept<entt::entity>(entity_drag::kPayload, canDrop))
        {
            m_deferred.emplace_back([this, moved = *dropped]
            {
                entity_commands::Reorder(m_context.Session, m_context.Session.GetScene().GetEntity(moved), m_context.Session.GetTop(), ui::drag_drop::RowZone::Into, true);
            });
        }
    }

    // It starts with what the row shows, also for an entity without a name
    void HierarchyPanel::BeginRename(ConstEntity entity)
    {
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
                                              &TypeOf<ColliderComponent>() };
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
        else if (&type == &TypeOf<ColliderComponent>())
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
