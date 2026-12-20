#include "crimson/editor/asset_edits.hpp"

#include <algorithm>

namespace crimson::editor
{
    AssetEdits::AssetEdits(AssetManager& assets) : m_assets(assets)
    {
        m_assets.SetObserver(this);
    }

    AssetEdits::~AssetEdits()
    {
        m_assets.SetObserver(nullptr);
    }

    ConstAnyPtr AssetEdits::Current(AssetID id, Part part) const
    {
        return part == Part::Settings ? m_assets.FindSettings(id) : m_assets.Find(id);
    }

    void AssetEdits::Keep(AssetID id, Part part)
    {
        if (m_applying)
            return;

        const bool kept = std::ranges::any_of(m_pending, [&](const Pending& pending) { return pending.Id == id && pending.Of == part; });
        if (kept)
            return;

        // Only what can be copied and compared whole is patched, so it has the hooks
        const ConstAnyPtr current = Current(id, part);
        m_pending.push_back(Pending{ id, part, current.Type()->Value->Copy(current) });
    }

    void AssetEdits::AssetChange::Restore(const AnyValue& state)
    {
        const ConstAnyPtr current = m_edits.Current(m_id, m_part);
        if (!current)
            return;

        const bool was = std::exchange(m_edits.m_applying, true);
        const auto assign = [&](MutAnyPtr target) { current.Type()->Value->Assign(target, state.View()); };

        if (m_part == Part::Settings)
            m_edits.m_assets.PatchSettings(m_id, assign);
        else
            m_edits.m_assets.Patch(m_id, assign);

        m_edits.m_applying = was;
    }

    void AssetEdits::Forget(AssetID id)
    {
        std::erase_if(m_pending, [id](const Pending& pending) { return pending.Id == id; });
    }

    void AssetEdits::Collect(std::vector<std::unique_ptr<EditChange>>& changes)
    {
        for (Pending& pending : m_pending)
        {
            // An asset that went in the step has nothing to be after
            const ConstAnyPtr current = Current(pending.Id, pending.Of);
            if (!current)
                continue;

            const ValueHooks& value = *current.Type()->Value;

            // Written back to what it was, which is no change
            if (!value.Equal(pending.Before.View(), current))
                changes.push_back(std::make_unique<AssetChange>(*this, pending.Id, pending.Of, std::move(pending.Before), value.Copy(current)));
        }

        Discard();
    }

    void AssetEdits::Discard()
    {
        m_pending.clear();
    }
}
