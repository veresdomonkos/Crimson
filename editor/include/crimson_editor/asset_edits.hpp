#pragma once
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include <entt/core/any.hpp>

#include <crimson/asset_manager/asset_manager.hpp>

#include "crimson_editor/edit_history.hpp"

namespace crimson::editor
{
    // Edits of assets, which take part in the edit history. An edit is made in the asset manager right away, and shows in
    // the scene when the assets that are drawn are synced, but only reaches the file on Save, and the asset is unsaved
    // until then. What can be edited needs only an Inspector that calls Set.
    //
    // What an edit holds is what the asset manager stores for the asset (AssetManager::StoredObject): a material itself, or
    // the settings a texture is imported with, so a step doesn't copy what is imported from it, like a texture's pixels. The
    // object is made, copied and compared by its type's value hooks. What it was before a step is recorded by Set itself, and
    // the history's Commit takes it as a change. Undoing and redoing a change is an edit like any other.
    class AssetEdits final : public EditSource
    {
    public:
        explicit AssetEdits(AssetManager& assets) : m_assets(assets) {}

        // The asset as it is being edited. Null if it isn't imported.
        template <typename T>
        [[nodiscard]] const T* Get(TypedAssetID<T> id) const { return m_assets.Find(id); }

        // Makes what is stored for the asset what it is given, which is of the type StoredObject says, or does nothing if it
        // is that already, or the asset can't be changed
        void Set(AssetID id, const void* object);

        // The same for a data asset, which is what it stores
        template <typename T>
        void Set(TypedAssetID<T> id, const T& asset) { Set(AssetID(id), &asset); }

        // Drops what was recorded of an asset, as it is called for whatever was removed
        void Forget(AssetID id);

        void Collect(std::vector<std::unique_ptr<EditChange>>& changes) override;
        void Discard() override;
        void RetargetReferences(const RefRetarget& retarget) override;
    private:
        // One asset's stored object as a step found it and left it
        class AssetChange final : public EditChange
        {
        public:
            AssetChange(AssetManager& assets, AssetID id, const TypeRegistration& type, entt::any before, entt::any after)
                : Before(std::move(before)), After(std::move(after)), m_assets(assets), m_id(id), m_type(type) {}

            // An asset that is gone is skipped
            void Undo() override { Restore(Before); }
            void Redo() override { Restore(After); }
            void RetargetReferences(const RefRetarget& retarget) override;

            entt::any Before;
            entt::any After;
        private:
            void Restore(const entt::any& state);

            AssetManager& m_assets;
            AssetID m_id;
            const TypeRegistration& m_type;
        };

        AssetManager& m_assets;

        // The changes of the step being recorded, one for each asset, and null once one is set back. Where each is is by asset.
        std::vector<std::unique_ptr<EditChange>> m_pending;
        std::unordered_map<AssetID, size_t> m_pendingByAsset;
    };
}
