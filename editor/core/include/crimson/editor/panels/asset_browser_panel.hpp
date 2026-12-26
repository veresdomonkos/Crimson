#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <crimson/core/window.hpp>

#include "crimson/editor/editor_context.hpp"
#include "crimson/editor/panels/asset_tiles.hpp"
#include "crimson/editor/ui/drag_drop.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/panel.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    // Whether a folder, as a path in the assets, is the engine's: "engine" or under it
    [[nodiscard]] bool IsEngineFolder(std::string_view folder);

    // Whether the Assets panel lists an asset: all but the renderer's own
    [[nodiscard]] bool ListsAsset(const AssetInfo& info);

    // Browses the project's assets, and the engine's under a root of their own
    class AssetBrowserPanel : public ui::Panel
    {
    public:
        AssetBrowserPanel(EditorContext& context, const Window& window)
            : ui::Panel({ .Title = "Assets", .Icon = ui::icons::kFolder, .Slot = ui::DockSlot::Bottom, .Flush = true }),
              m_context(context), m_window(window) {}

        // Shows an asset in the grid, and flashes it, as when a field points at it. Opens the panel if it is closed.
        void Ping(AssetID asset);
        // The folder the grid shows, empty for the top. One that isn't there shows the top.
        [[nodiscard]] const std::string& Folder() const { return m_currentFolder; }
        void SetFolder(const std::string& folder);

        // Sizes in pixels at 100%
        [[nodiscard]] float TileSize() const { return m_tileSize; }
        void SetTileSize(float size);
        [[nodiscard]] float TreeWidth() const { return m_treeWidth; }
        void SetTreeWidth(float width) { m_treeWidth = width; }
    protected:
        void Draw() override;
    private:
        enum class Dialog
        {
            None,
            NewFolder,
            NewAsset,
            Extract,
            ExtractAll,
            RenameAsset,
            RenameFolder,
            DeleteAsset,
            DeleteFolder
        };

        void Rebuild();
        void RefreshFromDisk();
        void RefreshWhenRefocused();

        void DrawToolbar();
        void DrawFolderTree(const std::string& parent);
        // Turns a folder of the tree round after its row asked for it
        void ToggleFolder(const ui::TreeRow& row, const std::string& folder);
        void DrawFolderRoots();
        void DrawFooter();
        void DrawGrid();
        void DrawFolderTile(const std::string& folder);
        void DrawAssetTile(const asset_tiles::Tile& item, ui::TileRole role);
        void DrawSubAssetMenu(const asset_tiles::Tile& item);
        [[nodiscard]] std::vector<AssetID> ExtractableSubAssets(AssetID source) const;
        void DrawNewMenu(const std::string* folder); // the folder they are made in, or the one shown
        void DrawFolderMenu(const std::string& folder);
        void DrawBackgroundMenu();
        void DrawDialogs();
        // What is wrong with the name typed into the open dialog, or empty
        [[nodiscard]] std::string DialogNameProblem() const;
        void AcceptMovedAsset(const std::string& folder, ui::drag_drop::DropLook look);
        void AcceptEntity(const std::string& folder, ui::drag_drop::DropLook look);
        void AcceptIntoFolder(const std::string& folder, ui::drag_drop::DropLook look);

        void OpenDialog(Dialog dialog, std::string name);
        void Confirm();
        void MoveAssetToFolder(AssetID asset, const std::string& folder);
        [[nodiscard]] std::string JoinToCurrent(const std::string& name) const;
    private:
        EditorContext& m_context;
        const Window& m_window;

        bool m_builtOnce = false;
        uint64_t m_builtVersion = 0;
        bool m_reservedFolderFound = false; // the project has a folder named engine, whose files can't be assets
        bool m_wasFocused = true;

        asset_tiles::Index m_index;
        std::unordered_set<AssetID> m_unfolded; // the sources whose main asset and sub-assets show after them, for the session
        std::vector<std::string> m_folders;
        std::string m_currentFolder; // empty for the top
        std::unordered_set<std::string> m_openFolders{ "" }; // of the tree, with the project's root open at first

        ui::SearchFilter m_filter;
        float m_tileSize = ui::TileGrid::kDefaultPicture;
        float m_treeWidth = 190.0f; // in pixels at 100%, as dragged
        std::string m_countText;    // of what the grid shows, for the line under it

        AssetID m_pinged; // flashes in the grid for a moment, after a field pointed at it
        double m_pingStart = 0.0;
        bool m_scrollToPinged = false;

        Dialog m_dialog = Dialog::None;
        std::string m_dialogName;
        AssetID m_dialogAsset;
        std::string m_dialogFolder;
        const TypeInfo* m_dialogType = nullptr; // of what a new asset is made
    };
}
