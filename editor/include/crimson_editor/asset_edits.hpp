#pragma once
#include <concepts>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include <crimson/asset_manager/asset_manager.hpp>

#include "crimson_editor/edit_history.hpp"

namespace crimson::editor
{
    // What an edit holds of an asset has to be copied, for a step to keep how it was before, and compared, to tell a change
    // from none. A scene's document is the scene itself, which is neither, as it is edited where it is open.
    template <typename Document>
    concept EditableDocument = std::copyable<Document> && std::equality_comparable<Document>;

    // Edits of assets, which take part in the edit history. An edit is made in the asset manager right away, and shows in
    // the scene when the assets that are drawn are synced, but only reaches the file on Save, and the asset is unsaved
    // until then. A kind that can be edited needs only an Inspector that calls Get and Set.
    //
    // What an edit holds is the kind's document (a material itself, or the settings a texture is imported with), so a step
    // doesn't copy what is imported from it, like a texture's pixels. The document of an asset from before a step is
    // recorded by Set itself, and the history's Commit takes it as a change. Undoing and redoing a change is an edit like
    // any other.
    class AssetEdits final : public EditSource
    {
    public:
        explicit AssetEdits(AssetManager& assets) : m_assets(assets) {}

        // The asset as it is being edited. Null if it isn't imported.
        template <typename T>
        [[nodiscard]] const T* Get(TypedAssetID<T> id) const { return m_assets.Find(id); }

        // Makes the asset's document what it is given, or does nothing if it is that already
        template <typename T> requires EditableDocument<typename AssetTraits<T>::Document>
        void Set(TypedAssetID<T> id, const typename AssetTraits<T>::Document& document)
        {
            const AssetInfo* info = m_assets.Database().GetInfo(id);
            const T* current = m_assets.Find(id);
            if (!info || info->ReadOnly || !current || AssetTraits<T>::DocumentOf(*current) == document)
                return;

            // Only the first state in a step counts, so a drag keeps what it started from
            if (const auto pending = m_pendingByAsset.find(id); pending != m_pendingByAsset.end())
            {
                auto& change = static_cast<AssetChange<T>&>(*m_pending[pending->second]);
                change.After = document;

                // Set back before the step ends, which is no step
                if (change.After == change.Before)
                {
                    m_pending[pending->second].reset();
                    m_pendingByAsset.erase(pending);
                }
            }
            else
            {
                m_pending.push_back(std::make_unique<AssetChange<T>>(m_assets, id, AssetTraits<T>::DocumentOf(*current), document));
                m_pendingByAsset.emplace(id, m_pending.size() - 1);
            }

            AssetTraits<T>::DocumentOf(m_assets.Edit(id)) = document;
        }

        // Drops what was recorded of an asset, as it is called for whatever was removed
        void Forget(AssetID id);

        void Collect(std::vector<std::unique_ptr<EditChange>>& changes) override;
        void Discard() override;
    private:
        // One asset's document as a step found it and left it
        template <typename T>
        class AssetChange final : public EditChange
        {
        public:
            using Document = typename AssetTraits<T>::Document;

            AssetChange(AssetManager& assets, TypedAssetID<T> id, Document before, Document after)
                : Before(std::move(before)), After(std::move(after)), m_assets(assets), m_id(id) {}

            // An asset that is gone is skipped
            void Undo() override { Restore(Before); }
            void Redo() override { Restore(After); }

            Document Before;
            Document After;
        private:
            void Restore(const Document& state)
            {
                if (m_assets.Find(m_id))
                    AssetTraits<T>::DocumentOf(m_assets.Edit(m_id)) = state;
            }

            AssetManager& m_assets;
            TypedAssetID<T> m_id;
        };

        AssetManager& m_assets;

        // The changes of the step being recorded, one for each asset, and null once one is set back. Where each is is by asset.
        std::vector<std::unique_ptr<EditChange>> m_pending;
        std::unordered_map<AssetID, size_t> m_pendingByAsset;
    };
}
