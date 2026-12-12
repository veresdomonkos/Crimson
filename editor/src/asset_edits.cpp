#include "crimson_editor/asset_edits.hpp"

namespace crimson::editor
{
    void AssetEdits::Forget(AssetID id)
    {
        const auto pending = m_pendingByAsset.find(id);
        if (pending == m_pendingByAsset.end())
            return;

        m_pending[pending->second].reset();
        m_pendingByAsset.erase(pending);
    }

    void AssetEdits::Collect(std::vector<std::unique_ptr<EditChange>>& changes)
    {
        for (std::unique_ptr<EditChange>& change : m_pending)
        {
            if (change)
                changes.push_back(std::move(change));
        }

        Discard();
    }

    void AssetEdits::Discard()
    {
        m_pending.clear();
        m_pendingByAsset.clear();
    }
}
