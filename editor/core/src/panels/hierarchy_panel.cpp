#include "crimson/editor/panels/hierarchy_panel.hpp"

#include <algorithm>
#include <filesystem>
#include <string>

#include "crimson/editor/entity_commands.hpp"
#include "crimson/editor/component_edits.hpp"
#include "crimson/editor/panels/component_fields.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/drag_drop.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    constexpr const char* kEntityPayload = "CRIMSON_ENTITY";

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
    constexpr int kRenamePriority = 120;
    constexpr int kDeletePriority = 121;
    constexpr int kCreateEmptyPriority = 200;
    constexpr int kCreatePresetPriority = 210;

    // What kind of entity it is, at a glance
    static const char* EntityIcon(Entity entity, const TypeRegistry& types)
    {
        if (entity.Has<SceneInstanceComponent>())
            return ui::icons::kSceneInstance;

        // The first component with an icon, in the order they were registered, which puts a light before a mesh
        for (const TypeInfo& type : Components(types))
        {
            if (type.InlineInFile)
                continue;

            if (const ConstAnyPtr component = entity.Find(type))
            {
                if (const char* icon = TypeIcon(type, component))
                    return icon;
            }
        }

        return ui::icons::kEntity;
    }

    HierarchyPanel::HierarchyPanel(EditorContext& context)
        : ui::Panel({ .Title = "Hierarchy", .Icon = ui::icons::kEntity, .Slot = ui::DockSlot::Left }),
          m_context(context)
    {
        // A text field doesn't claim Ctrl+D, so typing in the search or rename field must not reach the entities
        AddCommand({ .MenuPath = "Edit/Copy", .Priority = kCopyPriority, .Shortcuts = { kCopy },
                     .Enabled = [this] { return !ui::input::IsTyping() && entity_commands::CanCopy(m_context.Session); },
                     .Run = [this] { CopyToClipboard(m_context.Session.GetSelected()); } });

        AddCommand({ .MenuPath = "Edit/Paste", .Priority = kPastePriority, .Shortcuts = { kPaste },
                     .Enabled = [this] { return !ui::input::IsTyping() && entity_commands::CanPaste(m_context.Session); },
                     .Run = [this] { PasteFromClipboard(m_context.Session.GetSelected(), false); } });

        AddCommand({ .MenuPath = "Edit/Paste as Child", .Priority = kPasteAsChildPriority, .Shortcuts = { kPasteAsChild },
                     .Enabled = [this] { return !ui::input::IsTyping() && entity_commands::CanPasteAsChild(m_context.Session); },
                     .Run = [this] { PasteFromClipboard(m_context.Session.GetSelected(), true); } });

        AddCommand({ .MenuPath = "Edit/Duplicate", .Priority = kDuplicatePriority, .Shortcuts = { kDuplicate },
                     .Enabled = [this] { return !ui::input::IsTyping() && entity_commands::CanCopy(m_context.Session); },
                     .Run = [this] { DuplicateEntity(m_context.Session.GetSelected()); } });

        AddCommand({ .MenuPath = "Edit/Rename", .Priority = kRenamePriority, .Shortcuts = { kRename },
                     .Enabled = [this] { return IsSelectionEditable(); },
                     .Run = [this] { BeginRename(m_context.Session.GetSelected()); } });

        AddCommand({ .MenuPath = "Edit/Delete", .Priority = kDeletePriority, .Shortcuts = { kDelete },
                     .Enabled = [this] { return IsSelectionEditable(); },
                     .Run = [this] { DeleteEntity(m_context.Session.GetSelected()); } });

        const std::vector<CreateOption> options = ListCreateOptions();

        for (size_t i = 0; i < options.size(); ++i)
        {
            const CreateOption option = options[i];
            const std::string path = option.Menu.empty() ? "Create/" + option.Name : "Create/Create " + option.Menu + "/" + option.Name;

            AddCommand({ .MenuPath = path, .Priority = i == 0 ? kCreateEmptyPriority : kCreatePresetPriority + static_cast<int>(i) - 1,
                         .Run = [this, option] { Create(option, {}); } });
        }
    }

    bool HierarchyPanel::IsSelectionEditable() const
    {
        const Entity selected = m_context.Session.GetSelected();
        return selected && !selected.Has<InstancedComponent>();
    }

    void HierarchyPanel::Draw()
    {
        Scene& scene = m_context.Session.GetScene();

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

        if (searching)
        {
            for (const entt::entity root : scene.GetRoots())
                CollectMatches(root);
        }

        for (const entt::entity root : scene.GetRoots())
            DrawEntity(root);

        if (scene.GetRoots().empty())
            ui::EmptyHint("Right-click to create an entity, or drop a mesh into the Scene view");
        else if (searching && m_shown.empty())
            ui::EmptyHint("No entity has that in its name");

        // The rest of the panel: clicking clears the selection, dropping makes a root
        const glm::vec2 available = ui::Available();
        ui::HitArea("##HierarchyBackground", glm::vec2(std::max(available.x, 1.0f), std::max(available.y, 1.0f)));

        if (ui::item::Clicked())
            m_context.Session.SelectEntity({});

        if (const auto dropped = ui::drag_drop::Accept<entt::entity>(kEntityPayload))
        {
            m_deferred.emplace_back([this, dropped = *dropped]
            {
                const Entity moved = m_context.Session.GetScene().GetEntity(dropped);
                m_context.Session.GetScene().SetParent(moved, {});
                m_context.Session.GetHistory().Label("Reparent");
            });
        }

        if (const ui::ContextMenu menu("##HierarchyContext"); menu)
        {
            DrawCreateMenu({});
            ui::Separator();

            if (ui::MenuItem("Paste", ToText(kPaste)))
                PasteFromClipboard({}, false);
        }

        // The entity may have gone while its name was being edited
        if (m_renaming != entt::null && !scene.Entities().Valid(m_renaming))
            m_renaming = entt::null;

        // They are edits made at once, so they are steps of their own right away
        if (!m_deferred.empty())
            m_context.Session.MarkEdited();

        for (const auto& action : m_deferred)
            action();

        m_deferred.clear();
    }

    void HierarchyPanel::DeleteEntity(Entity entity)
    {
        m_deferred.emplace_back([this, entity]
        {
            m_context.Session.GetScene().DestroyEntity(entity);
            m_context.Session.GetHistory().Label("Delete");
        });
    }

    // The commands act on the selection, so the entity they are asked for is selected first. They wait for the end of the
    // frame like the Scene view's do, as a menu runs them while the panel may not be drawn. The clipboard is read when they
    // run.
    void HierarchyPanel::CopyToClipboard(Entity entity)
    {
        m_context.Deferred.emplace_back([this, entity]
        {
            m_context.Session.SelectEntity(entity);

            const std::string text = entity_commands::Copy(m_context.Session);
            if (!text.empty())
                ui::input::SetClipboard(text);
        });
    }

    void HierarchyPanel::PasteFromClipboard(Entity target, bool asChild)
    {
        m_context.Deferred.emplace_back([this, target, asChild]
        {
            entity_commands::Paste(m_context.Session, ui::input::GetClipboard(), target, asChild);
        });
    }

    void HierarchyPanel::DuplicateEntity(Entity entity)
    {
        m_context.Deferred.emplace_back([this, entity]
        {
            m_context.Session.SelectEntity(entity);
            entity_commands::Duplicate(m_context.Session);
        });
    }

    void HierarchyPanel::DrawSearch()
    {
        ui::NextItemFills();
        ui::SearchBox("##Search", m_filter, std::string(ui::icons::kSearch) + "  Search");
    }

    // Marks an entity to be shown when its name matches or something under it does, and says whether it is
    bool HierarchyPanel::CollectMatches(entt::entity handle)
    {
        const Entity entity = m_context.Session.GetScene().GetEntity(handle);

        bool shown = m_filter.Matches(DisplayName(entity));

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

        Scene& scene = m_context.Session.GetScene();
        const Entity entity = scene.GetEntity(handle);

        const auto& relationship = entity.Get<RelationshipComponent>();
        const std::string name(DisplayName(entity));

        // What comes from an instance's scene can only be looked at
        const bool readOnly = entity.Has<InstancedComponent>();
        const bool isInstance = entity.Has<SceneInstanceComponent>();

        const ui::IdScope scope(static_cast<int>(entt::to_integral(handle)));
        const bool renaming = handle == m_renaming;

        // Double-clicking renames, so only the arrow opens and closes
        const ui::TreeRow row("##Entity", ui::TreeRowOptions{
            .Icon = EntityIcon(entity, m_context.Session.GetTypes()),
            .IconColor = ui::theme::TextMuted,
            .Label = renaming ? std::string() : isInstance ? name + " [scene]" : name,
            .Selected = m_context.Session.GetSelected() == entity,
            .Leaf = relationship.Children.empty(),
            .DefaultOpen = true,
            .ForceOpen = searching,
            .Muted = readOnly || !entity.Get<TransformComponent>().ActiveInHierarchy || !entity.Has<NameComponent>()
        });

        if (row.Clicked())
            m_context.Session.SelectEntity(entity);

        if (!readOnly && !renaming && ui::item::DoubleClicked() && !ui::item::ToggledOpen())
            BeginRename(entity);

        if (!readOnly)
            ui::drag_drop::Source(kEntityPayload, handle, name);

        // Dropping between rows puts the entity there, and onto one makes it a child, which an instance has no room for
        if (!readOnly)
        {
            if (const auto dropped = ui::drag_drop::AcceptRow<entt::entity>(kEntityPayload, !isInstance, [handle](entt::entity payload) { return payload != handle; }))
            {
                m_deferred.emplace_back([this, moved = dropped->first, zone = dropped->second, entity, open = row.IsOpen()]
                {
                    entity_commands::Reorder(m_context.Session, m_context.Session.GetScene().GetEntity(moved), entity, zone, open);
                });
            }
        }

        if (!readOnly)
        {
            if (const ui::ContextMenu menu("##EntityContext"); menu)
            {
                if (!isInstance)
                {
                    DrawCreateMenu(entity);
                    ui::Separator();
                }

                if (ui::MenuItem("Copy", ToText(kCopy)))
                    CopyToClipboard(entity);

                if (ui::MenuItem("Paste", ToText(kPaste)))
                    PasteFromClipboard(entity, false);

                if (ui::MenuItem("Paste as Child", ToText(kPasteAsChild), !isInstance))
                    PasteFromClipboard(entity, true);

                if (ui::MenuItem("Duplicate", ToText(kDuplicate)))
                    DuplicateEntity(entity);

                ui::Separator();

                if (ui::MenuItem("Rename", ToText(kRename)))
                    BeginRename(entity);

                if (ui::MenuItem("Delete", ToText(kDelete)))
                    DeleteEntity(entity);
            }
        }

        if (renaming)
            DrawRenameField(entity);

        if (row.IsOpen())
        {
            for (const entt::entity child : relationship.Children)
                DrawEntity(child);
        }
    }

    void HierarchyPanel::BeginRename(Entity entity)
    {
        m_renameName = std::string(DisplayName(entity));
        m_renaming = entity.GetRaw();
        m_focusRename = true;
    }

    // Enter or clicking away keeps the new name, Escape keeps the old one
    void HierarchyPanel::DrawRenameField(Entity entity)
    {
        // The icon is drawn over the node and takes no room, so the field starts after it
        const char* icon = EntityIcon(entity, m_context.Session.GetTypes());

        ui::Row row(true);
        row.Gap(ui::TextSize(icon).x + ui::InnerSpacing().x * 2.0f);
        ui::NextItemFills();

        const bool entered = ui::InputText("##Rename", m_renameName, ui::InputOptions{ .AutoSelectAll = true, .EnterConfirms = true, .Focus = m_focusRename });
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
                // An entity without a name shows a fallback, which keeping is no edit either
                const NameComponent* component = entity.TryGet<NameComponent>();
                if (name == (component ? std::string_view(component->Name) : DisplayName(entity)))
                    return;

                // An entity without a name gets one
                if (component)
                    entity.Patch<NameComponent>([&](NameComponent& current) { current.Name = name; });
                else
                    entity.Emplace<NameComponent>(name);

                m_context.Session.GetHistory().Label("Rename");
            });
    }

    std::vector<HierarchyPanel::CreateOption> HierarchyPanel::ListCreateOptions() const
    {
        std::vector<CreateOption> options{ CreateOption{ .Name = "Create Empty" } };

        // A submenu for each menu the components' presets name, in the order the components were registered
        const TypeRegistry& types = m_context.Session.GetTypes();

        std::vector<std::string_view> menus;
        for (const TypeInfo& type : Components(types))
        {
            for (const ComponentPreset& preset : ComponentHintsOf(type).Presets)
            {
                if (std::ranges::find(menus, preset.Menu) == menus.end())
                    menus.push_back(preset.Menu);
            }
        }

        for (const std::string_view menu : menus)
        {
            for (const TypeInfo& type : Components(types))
            {
                for (const ComponentPreset& preset : ComponentHintsOf(type).Presets)
                {
                    if (preset.Menu == menu)
                        options.push_back(CreateOption{ .Menu = std::string(menu), .Name = preset.Name, .Type = &type, .Preset = &preset });
                }
            }
        }

        return options;
    }

    void HierarchyPanel::Create(const CreateOption& option, Entity parent)
    {
        m_deferred.emplace_back([this, option, parent]
        {
            const Entity created = m_context.Session.GetScene().CreateEntity(option.Preset ? option.Preset->Name : "Entity", parent);
            if (option.Type)
            {
                ApplyPreset(*option.Type, *option.Preset, created, m_context.Session.GetAssets().Database());

                // What the preset set it to, like a mesh, is what is drawn
                LoadComponentAssets(m_context.Session.GetAssets(), created);
            }

            m_context.Session.SelectEntity(created);
            m_context.Session.GetHistory().Label("Create " + std::string(DisplayName(created)));
        });
    }

    void HierarchyPanel::DrawCreateMenu(Entity parent)
    {
        const std::vector<CreateOption> options = ListCreateOptions();

        for (size_t i = 0; i < options.size();)
        {
            if (options[i].Menu.empty())
            {
                if (ui::MenuItem(options[i].Name))
                    Create(options[i], parent);

                ++i;
                continue;
            }

            // The options of a menu are next to each other
            size_t end = i;
            while (end < options.size() && options[end].Menu == options[i].Menu)
                ++end;

            if (const ui::Menu menu("Create " + options[i].Menu); menu)
            {
                for (size_t j = i; j < end; ++j)
                {
                    if (ui::MenuItem(options[j].Name))
                        Create(options[j], parent);
                }
            }

            i = end;
        }
    }
}
