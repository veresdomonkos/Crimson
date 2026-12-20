#pragma once
#include <memory>
#include <utility>
#include <vector>

#include <crimson/assets/asset_manager.hpp>

#include "crimson/editor/edit_history.hpp"

namespace crimson::editor
{
    // Edits of assets, which take part in the edit history. An edit is made in the asset manager right away, and shows in
    // the scene when the assets that are drawn are synced, but only reaches the file on Save, and the asset is unsaved
    // until then. What can be edited needs only an Inspector that calls Set.
    //
    // What an edit holds is a data asset itself, like a material, or the settings a source is imported with, like a
    // texture's, so a step doesn't copy what is imported from it, like the pixels. The object is made, copied and compared
    // by its type's value hooks. Setting settings applies them, which writes the meta and imports the source again, so
    // nothing is left unsaved by it. What it was before a step is recorded by Set itself, and the history's Commit takes it
    // as a change. Undoing and redoing a change is an edit like any other.
    class AssetEdits final : public EditSource
    {
    public:
        explicit AssetEdits(AssetManager& assets) : m_assets(assets) {}

        // The asset as it is being edited. Null if it isn't imported.
        template <typename T>
        [[nodiscard]] const T* Get(TypedAssetID<T> id) const { return m_assets.Find(id); }

        // Makes the asset what it is given, which is a data asset of its own type (AssetManager::Patch), or the settings of
        // its importer (PatchSettings). Does nothing if it is that already, or the asset can't be changed that way.
        void Set(AssetID id, ConstAnyPtr object);

        // The same for a data asset
        template <typename T>
        void Set(TypedAssetID<T> id, const T& asset) { Set(AssetID(id), ConstAnyPtr(&asset)); }

        // Drops what was recorded of an asset, as it is called for whatever was removed
        void Forget(AssetID id);

        void Collect(std::vector<std::unique_ptr<EditChange>>& changes) override;
        void Discard() override;
    private:
        // What of an asset a change is of
        enum class Part
        {
            Asset,
            Settings
        };

        // One asset's object as a step found it and left it
        class AssetChange final : public EditChange
        {
        public:
            AssetChange(AssetManager& assets, AssetID id, Part part, const TypeInfo& type, AnyValue before, AnyValue after)
                : Before(std::move(before)), After(std::move(after)), m_assets(assets), m_id(id), m_part(part), m_type(type) {}

            // An asset that is gone is skipped
            void Undo() override { Restore(Before); }
            void Redo() override { Restore(After); }

            // Applying settings leaves nothing unsaved, so there is no document to be saved or not
            AssetID Document() const override { return m_part == Part::Asset ? m_id : AssetID{}; }

            [[nodiscard]] AssetID Id() const { return m_id; }
            [[nodiscard]] Part PartOf() const { return m_part; }

            AnyValue Before;
            AnyValue After;
        private:
            void Restore(const AnyValue& state);

            AssetManager& m_assets;
            AssetID m_id;
            Part m_part;
            const TypeInfo& m_type;
        };

        AssetManager& m_assets;

        // The changes of the step being recorded, one for each asset and part
        std::vector<std::unique_ptr<AssetChange>> m_pending;
    };
}
