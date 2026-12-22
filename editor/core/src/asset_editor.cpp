#include "crimson/editor/asset_editor.hpp"

#include <memory>
#include <string>

#include "crimson/editor/edit_history.hpp"

namespace crimson::editor
{
    namespace
    {
        // What of an asset a change is of
        enum class Part
        {
            Asset,
            Settings
        };

        ConstAnyPtr Current(const AssetManager& assets, AssetID id, Part part)
        {
            return part == Part::Settings ? assets.FindSettings(id) : assets.Find(id);
        }

        // One asset, or the settings of a source, before and after
        class AssetChange final : public EditChange
        {
        public:
            AssetChange(AssetManager& assets, AssetID id, Part part, AnyValue before, AnyValue after)
                : m_assets(assets), m_id(id), m_part(part), m_before(std::move(before)), m_after(std::move(after)) {}

            bool Undo() override { return Apply(m_before); }
            bool Redo() override { return Apply(m_after); }

            // Applying settings leaves nothing unsaved, so there is no document to be saved or not
            AssetID Document() const override { return m_part == Part::Asset ? m_id : AssetID{}; }

            bool Merge(EditChange& later) override
            {
                auto* same = dynamic_cast<AssetChange*>(&later);
                if (!same || same->m_id != m_id || same->m_part != m_part || same->m_after.Type() != m_after.Type())
                    return false;

                m_after = std::move(same->m_after);
                return true;
            }

            bool SetsValue() const override { return true; }

            // An asset that went has nothing to go back to
            bool IsNoOp() const override { return !Current(m_assets, m_id, m_part) || Equal(m_before.View(), m_after.View()); }
        private:
            bool Apply(const AnyValue& state)
            {
                // A source whose meta was given to another file can have another importer now, which these settings are not for
                const ConstAnyPtr current = Current(m_assets, m_id, m_part);
                if (!current || current.Type() != state.Type())
                    return false;

                const auto assign = [&](MutAnyPtr target) { state.Type()->Object.Assign(target, state.View()); };

                if (m_part == Part::Settings)
                    m_assets.PatchSettings(m_id, assign);
                else
                    m_assets.Patch(m_id, assign);

                return true;
            }

            AssetManager& m_assets;
            AssetID m_id;
            Part m_part;
            AnyValue m_before;
            AnyValue m_after;
        };
    }

    bool AssetEditor::CanEdit(AssetID id) const
    {
        return m_assets.CanPatch(id) && m_assets.Find(id).Type()->Object.Clone;
    }

    bool AssetEditor::Edit(AssetID id, const std::function<void(MutAnyPtr asset)>& change, std::string_view step)
    {
        if (!CanEdit(id))
            return false;

        AnyValue before = AnyValue::CopyOf(m_assets.Find(id));
        AnyValue after = before;
        after.Patch(change);

        if (Equal(before.View(), after.View()))
            return false;

        const TypeInfo& type = *after.Type();

        m_assets.LoadReferences(after.View());
        m_assets.Patch(id, [&](MutAnyPtr stored) { type.Object.Assign(stored, after.View()); });

        m_history.Record(std::make_unique<AssetChange>(m_assets, id, Part::Asset, std::move(before), std::move(after)),
                         step.empty() ? "Edit " + type.Name : std::string(step));
        return true;
    }

    bool AssetEditor::EditSettings(AssetID source, const std::function<void(MutAnyPtr settings)>& change)
    {
        AnyValue before = AnyValue::CopyOf(m_assets.FindSettings(source));
        const bool imported = m_assets.PatchSettings(source, change);

        // By what they are now, as they are written even when the import with them fails
        AnyValue after = AnyValue::CopyOf(m_assets.FindSettings(source));

        if (before && after && !Equal(before.View(), after.View()))
            m_history.Record(std::make_unique<AssetChange>(m_assets, source, Part::Settings, std::move(before), std::move(after)), "Apply Import Settings");

        return imported;
    }

    bool AssetEditor::Delete(AssetID id)
    {
        if (!m_assets.Delete(id))
            return false;

        m_onRemoved({ &id, 1 });
        return true;
    }

    void AssetEditor::Refresh()
    {
        m_onRemoved(m_assets.Refresh());
    }

    bool AssetEditor::Reimport(AssetID id)
    {
        // An edit of it that isn't a step yet would be recorded over what the file says
        m_history.Commit();

        if (!m_assets.Reimport(id))
            return false;

        m_onReimported({ &id, 1 });
        return true;
    }
}
