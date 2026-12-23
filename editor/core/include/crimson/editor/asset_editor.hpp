#pragma once
#include <concepts>
#include <functional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <crimson/assets/asset_manager.hpp>

namespace crimson::editor
{
    class EditHistory;

    // The one way the editor changes the project's assets. Panels have a const manager, so what they change goes through here,
    // which records how to undo an edit. What a step holds is a data asset itself, like a material, or the settings a source
    // is imported with, and not what is imported from it, like the pixels. What is done to files (making, renaming, deleting)
    // can't be undone.
    class AssetEditor
    {
    public:
        // The callbacks are told which assets are gone, and which were imported again from their file
        using Listener = std::function<void(std::span<const AssetID>)>;

        AssetEditor(AssetManager& assets, EditHistory& history, Listener onRemoved, Listener onReimported)
            : m_assets(assets), m_history(history), m_onRemoved(std::move(onRemoved)), m_onReimported(std::move(onReimported)) {}

        AssetEditor(const AssetEditor&) = delete;
        AssetEditor& operator=(const AssetEditor&) = delete;

        // The assets as they are, to be read
        [[nodiscard]] const AssetManager& GetAssets() const { return m_assets; }

        // Whether Edit changes the asset: one the manager can patch, of a type that can be copied, which undo needs. A scene
        // can't, and is edited while it is open (SceneEditor).
        [[nodiscard]] bool CanEdit(AssetID id) const;

        // Runs change on a copy of the asset, and stores that only if it is different. What it refers to is loaded. Returns
        // whether it was an edit.
        bool Edit(AssetID id, const std::function<void(MutAnyPtr asset)>& change, std::string_view step = {});

        template <std::copyable T, std::invocable<T&> F>
        bool Edit(TypedAssetID<T> id, F&& change, std::string_view step = {})
        {
            return Edit(AssetID(id), [&change](MutAnyPtr asset) { std::forward<F>(change)(asset.As<T>()); }, step);
        }

        // Applies other import settings to a source, which imports it again. Returns what AssetManager::PatchSettings does.
        bool EditSettings(AssetID source, const std::function<void(MutAnyPtr settings)>& change);

        bool Load(AssetID id) { return m_assets.Load(id); }
        void LoadReferences(ConstAnyPtr value) { m_assets.LoadReferences(value); }

        AssetID CreateNew(const TypeInfo& type, std::string_view path) { return m_assets.CreateNew(type, path); }

        template <typename T>
        TypedAssetID<T> Create(std::string_view path, const T& asset) { return m_assets.Create<T>(path, asset); }
        AssetID Extract(AssetID subAsset, std::string_view path) { return m_assets.Extract(subAsset, path); }
        std::vector<AssetID> Extract(std::span<const SubAssetExtraction> extractions) { return m_assets.Extract(extractions); }
        bool Rename(AssetID id, std::string_view newPath) { return m_assets.Rename(id, newPath); }
        bool Delete(AssetID id);

        // Looks at the project's folder again, for files that appeared, moved or went
        void Refresh();

        // Imports the asset again from its file, which gives up what wasn't saved. One that can't be imported keeps it.
        bool Reimport(AssetID id);
    private:
        AssetManager& m_assets;
        EditHistory& m_history;
        Listener m_onRemoved;
        Listener m_onReimported;
    };
}
