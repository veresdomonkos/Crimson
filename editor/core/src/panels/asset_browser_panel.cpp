#include "crimson/editor/panels/asset_browser_panel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <filesystem>
#include <optional>
#include <set>
#include <system_error>

#include <crimson/core/log.hpp>
#include <crimson/scene/project/project.hpp>

#include "crimson/editor/entity_commands.hpp"
#include "crimson/editor/system_shell.hpp"
#include "crimson/editor/panels/asset_look.hpp"
#include "crimson/editor/panels/asset_drag.hpp"
#include "crimson/editor/panels/entity_drag.hpp"
#include "crimson/editor/inspector/type_plugin.hpp"
#include "crimson/editor/ui/dialog.hpp"
#include "crimson/editor/ui/bars.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "crimson/editor/ui/split_view.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace fs = std::filesystem;

namespace crimson::editor
{
    constexpr std::string_view kEngineFolder = "engine";
    constexpr float kPingSeconds = 1.5f;

    static std::string ParentOf(const std::string& path)
    {
        const size_t slash = path.find_last_of('/');
        return slash == std::string::npos ? std::string{} : path.substr(0, slash);
    }

    bool IsEngineFolder(std::string_view folder)
    {
        return folder == kEngineFolder || (folder.starts_with(kEngineFolder) && folder.size() > kEngineFolder.size() && folder[kEngineFolder.size()] == '/');
    }

    bool ListsAsset(const AssetInfo& info)
    {
        return !IsInternal(info);
    }

    void AssetBrowserPanel::Rebuild()
    {
        m_builtOnce = true;
        m_builtVersion = m_context.Session.GetAssets().Database().Version();
        m_reservedFolderFound = false;

        m_index = asset_tiles::Build(m_context.Session.GetAssets().Database());
        std::set<std::string> folders;

        const auto addFolderAndParents = [&folders](std::string folder)
        {
            while (!folder.empty())
            {
                folders.insert(folder);
                folder = ParentOf(folder);
            }
        };

        for (const asset_tiles::Tile& file : m_index.Files)
            addFolderAndParents(ParentOf(file.Path));

        // Empty folders exist too, and only the disk knows about them
        std::error_code error;
        const fs::path root = m_context.Session.GetAssets().Database().GetRoot();

        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error))
        {
            if (!it->is_directory(error))
                continue;

            // The project's own engine folder is skipped by the scan, as the engine's assets are there
            const std::string folder = fs::relative(it->path(), root, error).generic_string();
            if (IsEngineFolder(folder))
            {
                m_reservedFolderFound = true;
                it.disable_recursion_pending();
                continue;
            }

            addFolderAndParents(folder);
        }

        m_folders.assign(folders.begin(), folders.end());

        if (!m_currentFolder.empty() && !folders.contains(m_currentFolder))
            m_currentFolder.clear();
    }

    void AssetBrowserPanel::RefreshFromDisk()
    {
        m_context.Deferred.emplace_back([this] { m_context.Session.GetAssetEditor().Refresh(); });
    }

    void AssetBrowserPanel::RefreshWhenRefocused()
    {
        // Files may have been added or changed while the user was in another program
        const bool focused = m_window.IsFocused();
        if (focused && !m_wasFocused)
            RefreshFromDisk();

        m_wasFocused = focused;
    }

    std::string AssetBrowserPanel::JoinToCurrent(const std::string& name) const
    {
        return m_currentFolder.empty() ? name : m_currentFolder + "/" + name;
    }

    void AssetBrowserPanel::SetFolder(const std::string& folder)
    {
        m_currentFolder = folder;

        // And the tree is open down to it
        for (std::string parent = folder; !parent.empty(); parent = ParentOf(parent))
            m_openFolders.insert(ParentOf(parent));
    }

    void AssetBrowserPanel::SetTileSize(float size)
    {
        m_tileSize = std::clamp(size, ui::TileGrid::kLeastPicture, ui::TileGrid::kMostPicture);
    }

    void AssetBrowserPanel::Ping(AssetID asset)
    {
        const AssetInfo* info = m_context.Session.GetAssets().Database().GetInfo(asset);
        if (!info || IsInternal(*info))
            return;

        if (m_filter.IsActive() && !m_filter.Matches(info->Path))
            m_filter.Clear();

        // A sub-asset shows under its source, which is unfolded for it
        if (info->IsSubAsset())
            m_unfolded.insert(info->Source);

        m_currentFolder = ParentOf(info->Path);
        m_pinged = asset;
        m_pingStart = ui::input::Time();
        m_scrollToPinged = true;

        // Opens the panel if it is closed, and brings its tab to the front
        Show();
    }

    void AssetBrowserPanel::Draw()
    {
        RefreshWhenRefocused();

        if (!m_builtOnce || m_builtVersion != m_context.Session.GetAssets().Database().Version())
            Rebuild();

        DrawToolbar();

        const glm::vec2 top = ui::Cursor();
        const glm::vec2 room = ui::Available();
        const ui::Rect body{ top, { top.x + room.x, top.y + room.y - ui::Footer::Height() } };
        const ui::SplitPanes panes = ui::Split("##AssetLayout", body, m_treeWidth, 120.0f, 200.0f);

        ui::SetCursor(panes.First.Min);
        if (const ui::Region folders("##Folders", panes.First.Size()); folders)
            DrawFolderRoots();

        ui::SetCursor(panes.Second.Min);
        if (const ui::Region grid("##Grid", panes.Second.Size()); grid)
            DrawGrid();

        // The region as a whole, for what is dropped beside the folder tiles
        if (!IsEngineFolder(m_currentFolder))
            AcceptEntity(m_currentFolder, ui::drag_drop::DropLook::Default);

        DrawFooter();
        DrawDialogs();
    }

    void AssetBrowserPanel::DrawToolbar()
    {
        const ui::Toolbar toolbar;

        ui::NextItemWidth(toolbar.SearchWidth());
        ui::SearchBox("##Search", m_filter, "Search");
        toolbar.Gap();

        // The path to the current folder, each part leading back to it. The engine's start at a root of their own.
        const bool inEngine = IsEngineFolder(m_currentFolder);
        std::vector<std::string> parts{ inEngine ? "Engine" : "Assets" };
        std::vector<std::string> paths{ inEngine ? std::string(kEngineFolder) : std::string() };

        for (std::string folder = m_currentFolder; folder != paths.front(); folder = ParentOf(folder))
        {
            parts.insert(parts.begin() + 1, AssetFileName(folder));
            paths.insert(paths.begin() + 1, folder);
        }

        if (const std::optional<size_t> clicked = ui::Crumbs(parts))
            m_currentFolder = paths[*clicked];
    }

    void AssetBrowserPanel::DrawFooter()
    {
        const ui::Footer footer;

        if (m_reservedFolderFound)
            footer.Note("The project's engine folder is reserved for the engine's assets, so what's in it doesn't show. Rename it.", ui::theme::Warning);
        else
            footer.Note(m_countText);

        footer.SizeSlider("##TileSize", m_tileSize, ui::TileGrid::kLeastPicture, ui::TileGrid::kMostPicture, "Size of the tiles");
    }

    // Dropping an asset on the last item moves it to the folder. A target with rounded corners draws its own highlight.
    void AssetBrowserPanel::AcceptMovedAsset(const std::string& folder, ui::drag_drop::DropLook look)
    {
        const AssetDatabase& assets = m_context.Session.GetAssets().Database();

        for (const TypeInfo& type : AssetTypes(m_context.Session.GetTypes()))
        {
            if (const AssetID dropped = asset_drag::AcceptOnLastItem(assets, type, look))
                MoveAssetToFolder(dropped, folder);

            if (look == ui::drag_drop::DropLook::None)
                asset_drag::DrawDropHighlight(assets, type, ui::item::Bounds());
        }
    }

    // Dropping an entity on the last item makes a scene of it in the folder
    void AssetBrowserPanel::AcceptEntity(const std::string& folder, ui::drag_drop::DropLook look)
    {
        if (const auto dropped = ui::drag_drop::Accept<entt::entity>(entity_drag::kPayload, look))
        {
            m_context.Deferred.emplace_back([this, handle = *dropped, folder]
            {
                if (const SceneID made = entity_commands::MakeScene(m_context.Session, m_context.Session.GetScene().GetEntity(handle), folder))
                    Ping(made);
            });
        }

        if (look == ui::drag_drop::DropLook::None && ui::drag_drop::Dragged<entt::entity>(entity_drag::kPayload))
            ui::drag_drop::Highlight(ui::item::Bounds());
    }

    // Everything a folder takes
    void AssetBrowserPanel::AcceptIntoFolder(const std::string& folder, ui::drag_drop::DropLook look)
    {
        AcceptMovedAsset(folder, look);
        AcceptEntity(folder, look);
    }

    void AssetBrowserPanel::DrawFolderRoots()
    {
        ui::Spacing();

        // The project's folders, without the engine's
        {
            const ui::TreeRow root("##AssetsRoot", ui::TreeRowOptions{
                .Icon = ui::icons::kFolderOpen, .IconColor = ui::theme::Folder,
                .Label = "Assets", .Selected = m_currentFolder.empty(), .Open = m_openFolders.contains({}) });

            ToggleFolder(root, {});

            if (root.Clicked())
                m_currentFolder.clear();

            AcceptIntoFolder({}, ui::drag_drop::DropLook::Default);

            if (root.IsOpen())
                DrawFolderTree({});
        }

        // The engine's, which can be looked at and used but not changed
        const std::string engine(kEngineFolder);
        const bool selected = m_currentFolder == engine;

        const ui::TreeRow root("##EngineRoot", ui::TreeRowOptions{
            .Icon = selected ? ui::icons::kFolderOpen : ui::icons::kFolder, .IconColor = ui::theme::KindEmpty,
            .Label = "Engine", .Selected = selected, .Open = m_openFolders.contains(engine), .Muted = !selected });

        ToggleFolder(root, engine);

        ui::Tooltip("The engine's built-in assets, which can be used but not changed");

        if (root.Clicked())
            m_currentFolder = engine;

        if (root.IsOpen())
            DrawFolderTree(engine);
    }

    void AssetBrowserPanel::DrawFolderTree(const std::string& parent)
    {
        for (const std::string& folder : m_folders)
        {
            if (ParentOf(folder) != parent || (parent.empty() && IsEngineFolder(folder)))
                continue;

            const bool hasChildren = std::ranges::any_of(m_folders, [&folder](const std::string& other) { return ParentOf(other) == folder; });
            const bool current = folder == m_currentFolder;

            const ui::TreeRow row(folder, ui::TreeRowOptions{
                .Icon = current ? ui::icons::kFolderOpen : ui::icons::kFolder,
                .IconColor = IsEngineFolder(folder) ? ui::theme::KindEmpty : ui::theme::Folder,
                .Label = AssetFileName(folder), .Selected = current, .Leaf = !hasChildren, .Open = m_openFolders.contains(folder) });

            ToggleFolder(row, folder);

            if (row.Clicked())
                m_currentFolder = folder;

            if (!IsEngineFolder(folder))
            {
                AcceptIntoFolder(folder, ui::drag_drop::DropLook::Default);
                DrawFolderMenu(folder);
            }

            if (row.IsOpen())
                DrawFolderTree(folder);
        }
    }

    void AssetBrowserPanel::ToggleFolder(const ui::TreeRow& row, const std::string& folder)
    {
        if (row.Toggled() && !m_openFolders.erase(folder))
            m_openFolders.insert(folder);
    }

    void AssetBrowserPanel::DrawGrid()
    {
        const ui::TileGrid grid(m_tileSize);

        // Searching looks through every folder of the root that is shown
        const bool searching = m_filter.IsActive();
        int folderCount = 0;

        if (!searching)
        {
            for (const std::string& folder : m_folders)
            {
                if (ParentOf(folder) == m_currentFolder && !(m_currentFolder.empty() && IsEngineFolder(folder)))
                {
                    DrawFolderTile(folder);
                    ++folderCount;
                }
            }
        }

        // While searching, sub-assets are found by name, along with their source
        std::function<bool(std::string_view)> matches;
        if (searching)
            matches = [this](std::string_view text) { return m_filter.Matches(text); };

        const std::vector<asset_tiles::Tile> tiles = asset_tiles::InGrid(m_index, m_currentFolder, matches, m_unfolded);
        int fileCount = 0;

        for (size_t i = 0; i < tiles.size(); ++i)
        {
            const bool partNext = i + 1 < tiles.size() && tiles[i + 1].Kind == asset_tiles::TileKind::Sub;
            ui::TileRole role = partNext ? ui::TileRole::Source : ui::TileRole::Alone;

            if (tiles[i].Kind == asset_tiles::TileKind::Sub)
                role = partNext ? ui::TileRole::Part : ui::TileRole::LastPart;
            else
                ++fileCount;

            DrawAssetTile(tiles[i], role);
        }

        // Folders alone are called that, and with files they are assets like them
        const int count = folderCount + fileCount;
        const std::string noun = fileCount == 0 && folderCount > 0 ? " folder" : " asset";
        m_countText = std::to_string(count) + noun + (count == 1 ? "" : "s");

        // Anywhere in the grid that isn't a tile: clicking clears the selection
        if (ui::BackgroundClicked())
            m_context.Session.SelectAsset({});

        DrawBackgroundMenu();
    }

    void AssetBrowserPanel::DrawFolderTile(const std::string& folder)
    {
        const ui::IdScope scope(folder);
        const std::string name = AssetFileName(folder);

        const ui::TileResult tile = ui::Tile("##Folder", { .Name = name, .Icon = ui::icons::kFolder,
            .IconColor = IsEngineFolder(folder) ? ui::theme::KindEmpty : ui::theme::Folder });

        if (tile.DoubleClicked)
            m_currentFolder = folder;

        ui::Tooltip(name);

        if (!IsEngineFolder(folder))
        {
            AcceptIntoFolder(folder, ui::drag_drop::DropLook::None);
            DrawFolderMenu(folder);
        }
    }

    void AssetBrowserPanel::DrawAssetTile(const asset_tiles::Tile& item, ui::TileRole role)
    {
        // By kind too, as a source's main asset has its id
        const ui::IdScope scope(std::hash<AssetID>{}(item.Id));
        const ui::IdScope kindScope(static_cast<int>(item.Kind));

        const TypeRegistry& types = m_context.Session.GetTypes();
        const AssetDatabase& database = m_context.Session.GetAssets().Database();
        const AssetInfo* info = database.GetInfo(item.Id);
        // Without its extension, which the icon stands for. A source keeps it, as a part of it may have its name.
        const std::string shown = info && !item.Foldable ? AssetReferenceName(*info) : item.Name;
        const std::string name = m_context.Session.IsUnsaved(item.Id) ? "* " + shown : shown;

        const ui::TileResult tile = ui::Tile("##Asset", {
            .Name = name,
            .Icon = AssetIcon(types, item.Type),
            .IconColor = AssetColor(types, item.Type),
            // Only pictures that are on screen get loaded
            .Picture = [this, info] { return info ? m_context.Plugins.Thumbnail(*info, m_context) : TextureHandle{}; },
            .Role = role,
            .Selected = m_context.Session.GetSelectedAsset() == item.Id,
            .Arrow = item.Foldable ? std::optional(m_unfolded.contains(item.Id)) : std::nullopt,
            .Ping = item.Id == m_pinged ? 1.0f - static_cast<float>(ui::input::Time() - m_pingStart) / kPingSeconds : 0.0f });

        if (tile.Toggled)
        {
            if (!m_unfolded.erase(item.Id))
                m_unfolded.insert(item.Id);
        }
        else if (tile.Clicked)
        {
            m_context.Session.SelectAsset(item.Id);
        }

        if (item.Id == m_pinged && m_scrollToPinged)
        {
            ui::ScrollHere(0.5f);
            m_scrollToPinged = false;
        }

        // Opening is what the type's plugin says: a scene opens in the editor, a shader in the script editor from the
        // preferences, and textures and meshes in the program the system has for them. A material's editor is the Inspector.
        if (tile.DoubleClicked && info && item.Kind != asset_tiles::TileKind::Sub && m_context.Plugins.CanOpen(*info, m_context))
            m_context.Plugins.Open(*info, m_context);

        ui::Tooltip(info ? AssetTooltip(*info) : item.Path);

        if (info)
            asset_drag::DragFromLastItem(types, *info);

        if (item.Kind == asset_tiles::TileKind::Sub)
        {
            DrawSubAssetMenu(item);
            return;
        }

        // An engine asset is built into the editor, so there is no file to open or show
        const fs::path file = database.GetFilePath(item.Id);
        const bool onDisk = !file.empty();
        const bool opens = info && m_context.Plugins.HasOpen(*info, m_context.Session.GetTypes());

        // The menu leaves out what never applies, and an empty one isn't shown
        if (!onDisk && !opens && item.ReadOnly)
            return;

        const ui::ContextMenu menu("##AssetMenu");
        if (!menu)
            return;

        if (opens)
        {
            const bool canOpen = m_context.Plugins.CanOpen(*info, m_context);

            if (ui::MenuItem("Open", {}, canOpen))
                m_context.Plugins.Open(*info, m_context);

            if (!canOpen && item.ReadOnly)
                ui::Tooltip("Built into the editor, so it can only be used");
        }

        if (onDisk && ui::MenuItem(shell::RevealInFileManagerLabel()))
            shell::RevealInFileManager(file);

        if (item.ReadOnly)
            return;

        // Imports it again from its file, so what its file gained since shows, such as a material in an .mtl, and what
        // was edited and not saved is given up
        if (ui::MenuItem("Reimport"))
            m_context.Reimport(item.Id);

        ui::Tooltip("Imports it again from its file, so what its file gained since shows, like a material the .mtl gained");

        if (!ExtractableSubAssets(item.Id).empty() && ui::MenuItem("Extract All..."))
        {
            m_dialogAsset = item.Id;
            OpenDialog(Dialog::ExtractAll, item.Name);
        }

        ui::Tooltip("Copies each material the import made that isn't set yet to a file next to this one, which the model hands out from then on. The imported ones stay.");

        ui::MenuSeparator();

        if (ui::MenuItem("Rename..."))
        {
            m_dialogAsset = item.Id;
            OpenDialog(Dialog::RenameAsset, fs::path(item.Path).stem().string());
        }

        if (ui::MenuItem("Delete..."))
        {
            m_dialogAsset = item.Id;
            OpenDialog(Dialog::DeleteAsset, AssetFileName(item.Path));
        }
    }

    std::vector<AssetID> AssetBrowserPanel::ExtractableSubAssets(AssetID source) const
    {
        std::vector<AssetID> found;

        const auto sub = m_index.SubAssets.find(source);
        if (sub == m_index.SubAssets.end())
            return found;

        const AssetDatabase& database = m_context.Session.GetAssets().Database();

        for (const asset_tiles::Tile& tile : sub->second)
        {
            const TypeInfo* type = m_context.Session.GetTypes().Listed(tile.Type);

            // One whose row is set already stays as it is, or every call would make another copy
            if (tile.Kind == asset_tiles::TileKind::Sub && type && IsDataAsset(*type) && !tile.ReadOnly && !database.Replacement(source, tile.Name))
                found.push_back(tile.Id);
        }

        return found;
    }

    void AssetBrowserPanel::DrawSubAssetMenu(const asset_tiles::Tile& item)
    {
        const ui::ContextMenu menu("##SubAssetMenu");
        if (!menu)
            return;

        // Part of its source, so it can be copied to a file of its own, and nothing else is done to it
        const TypeInfo* type = m_context.Session.GetTypes().Listed(item.Type);
        const AssetInfo* source = m_context.Session.GetAssets().Database().GetInfo(item.Source);
        const bool canExtract = type && IsDataAsset(*type) && source && !source->ReadOnly;

        if (ui::MenuItem(canExtract ? "Extract..." : "Extract", {}, canExtract))
        {
            m_dialogAsset = item.Id;
            OpenDialog(Dialog::Extract, item.Name);
        }

        if (!canExtract)
            ui::Tooltip("Only what is saved as a file of its own, like a material, from the project's files, can be extracted");
        else
            ui::Tooltip("Copies it to a file of its own, which the model hands out from then on, so it can be changed. The imported one stays.");
    }

    // The new asset types the menu offers, each "New" and the name of what it makes
    void AssetBrowserPanel::DrawNewMenu(const std::string* folder)
    {
        for (const asset_tiles::NewEntry& entry : asset_tiles::NewMenu(m_context.Session.GetAssets()))
        {
            if (ui::MenuItem(entry.Label + "..."))
            {
                if (folder)
                    m_currentFolder = *folder;

                m_dialogType = entry.Type;
                OpenDialog(Dialog::NewAsset, entry.Label);
            }
        }
    }

    void AssetBrowserPanel::DrawFolderMenu(const std::string& folder)
    {
        const ui::ContextMenu menu("##FolderMenu");
        if (!menu)
            return;

        // New things go where the folder is, so that is where the grid shows them
        DrawNewMenu(&folder);

        if (ui::MenuItem("New Folder..."))
        {
            m_currentFolder = folder;
            OpenDialog(Dialog::NewFolder, "New Folder");
        }

        ui::MenuSeparator();

        if (ui::MenuItem(shell::RevealInFileManagerLabel()))
            shell::RevealInFileManager(m_context.Session.GetAssets().Database().GetRoot() / fs::path(folder));

        ui::MenuSeparator();

        if (ui::MenuItem("Rename..."))
        {
            m_dialogFolder = folder;
            OpenDialog(Dialog::RenameFolder, AssetFileName(folder));
        }

        if (ui::MenuItem("Delete..."))
        {
            m_dialogFolder = folder;
            OpenDialog(Dialog::DeleteFolder, AssetFileName(folder));
        }
    }

    void AssetBrowserPanel::DrawBackgroundMenu()
    {
        if (IsEngineFolder(m_currentFolder))
            return;

        const ui::BackgroundContextMenu menu("##BackgroundMenu");
        if (!menu)
            return;

        DrawNewMenu(nullptr);

        if (ui::MenuItem("New Folder..."))
            OpenDialog(Dialog::NewFolder, "New Folder");

        ui::MenuSeparator();

        // The folder being shown, opened in the file manager
        if (ui::MenuItem(shell::RevealInFileManagerLabel()))
            shell::OpenInDefaultApp(m_context.Session.GetAssets().Database().GetRoot() / fs::path(m_currentFolder));
    }

    void AssetBrowserPanel::OpenDialog(Dialog dialog, std::string name)
    {
        m_dialog = dialog;
        m_dialogName = std::move(name);
    }

    std::string AssetBrowserPanel::DialogNameProblem() const
    {
        if (std::string problem = Project::ValidateName(m_dialogName); !problem.empty())
            return problem;

        const AssetDatabase& database = m_context.Session.GetAssets().Database();
        std::string path;
        std::string current;

        switch (m_dialog)
        {
            case Dialog::NewFolder:
                path = JoinToCurrent(m_dialogName);
                break;

            case Dialog::NewAsset:
                path = JoinToCurrent(m_dialogName + asset_tiles::NewFileExtension(m_context.Session.GetTypes(), m_dialogType));
                break;

            case Dialog::Extract:
                path = asset_tiles::ExtractPath(database, m_context.Session.GetTypes(), m_dialogAsset, m_dialogName);
                break;

            case Dialog::RenameAsset:
                if (const AssetInfo* info = database.GetInfo(m_dialogAsset))
                {
                    const std::string folder = ParentOf(info->Path);
                    const std::string file = m_dialogName + fs::path(info->Path).extension().string();
                    path = folder.empty() ? file : folder + "/" + file;
                    current = info->Path;
                }
                break;

            case Dialog::RenameFolder:
            {
                const std::string parent = ParentOf(m_dialogFolder);
                path = parent.empty() ? m_dialogName : parent + "/" + m_dialogName;
                current = m_dialogFolder;
                break;
            }

            default:
                break;
        }

        std::error_code error;
        if (path != current && fs::exists(database.GetRoot() / fs::path(path), error))
            return "There is already one with this name";

        return {};
    }

    void AssetBrowserPanel::DrawDialogs()
    {
        const auto getTitle = [this]() -> std::string
        {
            switch (m_dialog)
            {
                case Dialog::NewFolder:    return "New Folder";
                case Dialog::NewAsset:     return "New " + m_dialogType->Name;
                case Dialog::Extract:      return "Extract";
                case Dialog::ExtractAll:   return "Extract All";
                case Dialog::RenameAsset:
                case Dialog::RenameFolder: return "Rename";
                case Dialog::DeleteAsset:
                case Dialog::DeleteFolder: return "Delete " + m_dialogName + "?";
                case Dialog::None:         break;
            }

            return "";
        };

        ui::Dialog dialog(getTitle(), "AssetDialog", [this] { return m_dialog != Dialog::None; });
        if (!dialog)
            return;

        std::optional<ui::DialogRole> pressed;

        if (m_dialog == Dialog::DeleteAsset || m_dialog == Dialog::DeleteFolder)
        {
            dialog.Paragraph(m_dialog == Dialog::DeleteFolder ? "Everything in it goes too. This can't be undone." : "This can't be undone.");
            pressed = dialog.Buttons({ { "Delete", ui::DialogRole::Delete }, { "Cancel", ui::DialogRole::Cancel } });
        }
        else if (m_dialog == Dialog::ExtractAll)
        {
            dialog.Paragraph("Extract " + std::to_string(ExtractableSubAssets(m_dialogAsset).size()) + " from " + m_dialogName + "?");
            dialog.Paragraph("Each becomes a file of its own next to it, named after it.");
            pressed = dialog.Buttons({ { "Extract" }, { "Cancel", ui::DialogRole::Cancel } });
        }
        else
        {
            dialog.Name(m_dialogName, DialogNameProblem());

            const std::string_view action = m_dialog == Dialog::RenameAsset || m_dialog == Dialog::RenameFolder ? "Rename"
                                          : m_dialog == Dialog::Extract ? "Extract" : "Create";
            pressed = dialog.Buttons({ { action }, { "Cancel", ui::DialogRole::Cancel } });
        }

        if (pressed == ui::DialogRole::Main || pressed == ui::DialogRole::Delete)
            Confirm();

        if (pressed)
            m_dialog = Dialog::None;
    }

    void AssetBrowserPanel::Confirm()
    {
        const std::string name = m_dialogName;
        const fs::path root = m_context.Session.GetAssets().Database().GetRoot();

        const auto refreshAfter = [this](std::function<void()> action)
        {
            m_context.Deferred.emplace_back([this, action = std::move(action)]
            {
                action();
                m_context.Session.GetAssetEditor().Refresh();
            });
        };

        switch (m_dialog)
        {
            case Dialog::NewFolder:
                refreshAfter([root, path = JoinToCurrent(name)]
                {
                    std::error_code error;
                    fs::create_directories(root / fs::path(path), error);

                    if (error)
                        LOG_ERROR("[Assets] Can't create {}: {}", path, error.message());
                });
                break;

            case Dialog::NewAsset:
                refreshAfter([this, type = m_dialogType, path = JoinToCurrent(name + asset_tiles::NewFileExtension(m_context.Session.GetTypes(), m_dialogType))]
                {
                    if (const AssetID id = m_context.Session.GetAssetEditor().CreateNew(*type, path))
                        m_context.Session.SelectAsset(id);
                });
                break;

            case Dialog::Extract:
                refreshAfter([this, sub = m_dialogAsset, path = asset_tiles::ExtractPath(m_context.Session.GetAssets().Database(), m_context.Session.GetTypes(), m_dialogAsset, name)]
                {
                    if (const AssetID id = m_context.Session.GetAssetEditor().Extract(sub, path))
                        m_context.Session.SelectAsset(id);
                });
                break;

            case Dialog::ExtractAll:
                refreshAfter([this, subs = ExtractableSubAssets(m_dialogAsset)]
                {
                    m_context.Session.GetAssetEditor().Extract(asset_tiles::ExtractPaths(m_context.Session.GetAssets().Database(), m_context.Session.GetTypes(), subs));
                });
                break;

            case Dialog::RenameAsset:
                refreshAfter([this, id = m_dialogAsset, name]
                {
                    if (const AssetInfo* info = m_context.Session.GetAssets().Database().GetInfo(id))
                    {
                        const fs::path current(info->Path);
                        const std::string folder = ParentOf(info->Path);
                        const std::string file = name + current.extension().string();

                        m_context.Session.GetAssetEditor().Rename(id, folder.empty() ? file : folder + "/" + file);
                    }
                });
                break;

            case Dialog::RenameFolder:
                refreshAfter([this, root, folder = m_dialogFolder, name]
                {
                    const std::string parent = ParentOf(folder);
                    const std::string renamed = parent.empty() ? name : parent + "/" + name;

                    std::error_code error;
                    if (fs::exists(root / fs::path(renamed), error))
                    {
                        LOG_ERROR("[Assets] '{}' already exists", renamed);
                        return;
                    }

                    fs::rename(root / fs::path(folder), root / fs::path(renamed), error);

                    if (error)
                        LOG_ERROR("[Assets] Can't rename {}: {}", folder, error.message());
                    else if (m_currentFolder == folder)
                        m_currentFolder = renamed;
                });
                break;

            case Dialog::DeleteAsset:
                m_context.Deferred.emplace_back([this, id = m_dialogAsset] { m_context.Session.GetAssetEditor().Delete(id); });
                break;

            case Dialog::DeleteFolder:
                refreshAfter([root, folder = m_dialogFolder]
                {
                    std::error_code error;
                    fs::remove_all(root / fs::path(folder), error);

                    if (error)
                        LOG_ERROR("[Assets] Can't delete {}: {}", folder, error.message());
                });
                break;

            case Dialog::None:
                break;
        }
    }

    void AssetBrowserPanel::MoveAssetToFolder(AssetID asset, const std::string& folder)
    {
        m_context.Deferred.emplace_back([this, asset, folder]
        {
            const AssetInfo* info = m_context.Session.GetAssets().Database().GetInfo(asset);
            if (!info || info->ReadOnly || ParentOf(info->Path) == folder)
                return;

            m_context.Session.GetAssetEditor().Rename(asset, folder.empty() ? AssetFileName(info->Path) : folder + "/" + AssetFileName(info->Path));
        });
    }
}
