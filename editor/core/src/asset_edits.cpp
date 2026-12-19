#include "crimson/editor/asset_edits.hpp"

#include <crimson/core/log.hpp>

namespace crimson::editor
{
    void AssetEdits::AssetChange::Restore(const AnyValue& state)
    {
        m_assets.PatchStored(m_id, [&](MutAnyPtr stored)
        {
            if (stored.Type() == &m_type)
                m_type.Value->Assign(stored, state.View());
        });
    }

    void AssetEdits::Set(AssetID id, ConstAnyPtr object)
    {
        const ConstAnyPtr current = m_assets.FindStored(id);
        const AssetInfo* info = m_assets.Database().GetInfo(id);

        // Only what can be copied and compared whole can be edited
        if (!current || !current.Type()->Value || !info || !CanEdit(*info))
            return;

        // What is set is of the asset's own type, or it would be an edit of nothing
        if (object.Type() != current.Type())
        {
            LOG_ERROR("[AssetEdits] A {} was given for an asset of type {}", object.Type() ? object.Type()->Name : "value of no type", current.Type()->Name);
            return;
        }

        const ValueHooks& value = *current.Type()->Value;
        if (value.Equal(current, object))
            return;

        // Only the first state in a step counts, so a drag keeps what it started from
        if (const auto pending = m_pendingByAsset.find(id); pending != m_pendingByAsset.end())
        {
            auto& change = static_cast<AssetChange&>(*m_pending[pending->second]);
            change.After = value.Copy(object);

            // Set back before the step ends, which is no step
            if (value.Equal(change.Before.View(), change.After.View()))
            {
                m_pending[pending->second].reset();
                m_pendingByAsset.erase(pending);
            }
        }
        else
        {
            m_pending.push_back(std::make_unique<AssetChange>(m_assets, id, *current.Type(), value.Copy(current), value.Copy(object)));
            m_pendingByAsset.emplace(id, m_pending.size() - 1);
        }

        m_assets.PatchStored(id, [&](MutAnyPtr edited) { value.Assign(edited, object); });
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

    void AssetEdits::Discard()
    {
        m_pending.clear();
        m_pendingByAsset.clear();
    }
}
