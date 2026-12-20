#include "crimson/editor/asset_edits.hpp"

#include <algorithm>

#include <crimson/core/log.hpp>

namespace crimson::editor
{
    void AssetEdits::AssetChange::Restore(const AnyValue& state)
    {
        const auto assign = [&](MutAnyPtr target) { m_type.Value->Assign(target, state.View()); };

        if (m_part == Part::Settings)
            m_assets.PatchSettings(m_id, assign);
        else
            m_assets.Patch(m_id, assign);
    }

    void AssetEdits::Set(AssetID id, ConstAnyPtr object)
    {
        const AssetInfo* info = m_assets.Database().GetInfo(id);
        if (!info || !object)
            return;

        // What is set is of the asset's own type or its importer's, or it would be an edit of nothing
        const bool settings = object.Type() == info->Importer;
        const Part part = settings ? Part::Settings : Part::Asset;

        if (!settings && object.Type() != info->Type)
        {
            LOG_ERROR("[AssetEdits] A {} was given for an asset of type {}", object.Type() ? object.Type()->Name : "value of no type", info->Type->Name);
            return;
        }

        // Only what can be copied and compared whole can be edited
        const ConstAnyPtr current = settings ? m_assets.FindSettings(id) : m_assets.Find(id);
        if (!current || !(settings ? m_assets.CanPatchSettings(id) : m_assets.CanPatch(id)))
            return;

        const ValueHooks& value = *current.Type()->Value;
        if (value.Equal(current, object))
            return;

        // Only the first state in a step counts, so a drag keeps what it started from
        const auto pending = std::ranges::find_if(m_pending, [&](const std::unique_ptr<AssetChange>& change) { return change->Id() == id && change->PartOf() == part; });

        if (pending != m_pending.end())
        {
            (*pending)->After = value.Copy(object);

            // Set back before the step ends, which is no step
            if (value.Equal((*pending)->Before.View(), (*pending)->After.View()))
                m_pending.erase(pending);
        }
        else
        {
            m_pending.push_back(std::make_unique<AssetChange>(m_assets, id, part, *current.Type(), value.Copy(current), value.Copy(object)));
        }

        const auto assign = [&](MutAnyPtr edited) { value.Assign(edited, object); };

        if (settings)
            m_assets.PatchSettings(id, assign);
        else
            m_assets.Patch(id, assign);
    }

    void AssetEdits::Forget(AssetID id)
    {
        std::erase_if(m_pending, [id](const std::unique_ptr<AssetChange>& change) { return change->Id() == id; });
    }

    void AssetEdits::Collect(std::vector<std::unique_ptr<EditChange>>& changes)
    {
        for (std::unique_ptr<AssetChange>& change : m_pending)
            changes.push_back(std::move(change));

        Discard();
    }

    void AssetEdits::Discard()
    {
        m_pending.clear();
    }
}
