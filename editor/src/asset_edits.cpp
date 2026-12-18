#include "crimson_editor/asset_edits.hpp"

namespace crimson::editor
{
    void AssetEdits::AssetChange::Restore(const entt::any& state)
    {
        const MutableStoredRef stored = m_assets.EditStored(m_id);

        if (stored && stored.Type == &m_type)
            m_type.Value->Assign(stored.Object, state.data());
    }

    void AssetEdits::AssetChange::RetargetReferences(const RefRetarget& retarget)
    {
        for (entt::any* state : { &Before, &After })
        {
            for (const FieldInfo& field : m_type.Fields)
                field.RetargetReferences(state->data(), m_assets.Context(), retarget);
        }
    }

    void AssetEdits::Set(AssetID id, const void* object)
    {
        const StoredRef current = m_assets.StoredObject(id);
        const AssetInfo* info = m_assets.Database().GetInfo(id);

        // Only what can be copied and compared whole can be edited
        if (!current || !current.Type->Value || !info || !CanEdit(*info))
            return;

        const ValueHooks& value = *current.Type->Value;
        if (value.Equal(current.Object, object))
            return;

        // Only the first state in a step counts, so a drag keeps what it started from
        if (const auto pending = m_pendingByAsset.find(id); pending != m_pendingByAsset.end())
        {
            auto& change = static_cast<AssetChange&>(*m_pending[pending->second]);
            change.After = value.Copy(object);

            // Set back before the step ends, which is no step
            if (value.Equal(change.Before.data(), change.After.data()))
            {
                m_pending[pending->second].reset();
                m_pendingByAsset.erase(pending);
            }
        }
        else
        {
            m_pending.push_back(std::make_unique<AssetChange>(m_assets, id, *current.Type, value.Copy(current.Object), value.Copy(object)));
            m_pendingByAsset.emplace(id, m_pending.size() - 1);
        }

        const MutableStoredRef edited = m_assets.EditStored(id);
        value.Assign(edited.Object, object);
    }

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

    void AssetEdits::RetargetReferences(const RefRetarget& retarget)
    {
        for (const std::unique_ptr<EditChange>& change : m_pending)
        {
            if (change)
                change->RetargetReferences(retarget);
        }
    }

    void AssetEdits::Discard()
    {
        m_pending.clear();
        m_pendingByAsset.clear();
    }
}
