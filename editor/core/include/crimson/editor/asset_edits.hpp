#pragma once
#include <memory>
#include <utility>
#include <vector>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/assets/asset_observer.hpp>

#include "crimson/editor/edit_history.hpp"

namespace crimson::editor
{
    // The edit history's source of asset changes. It is the asset manager's observer, so every Patch and PatchSettings
    // is recorded as it is made, and there is nothing to call: change an asset with Patch and undo comes for free. What a
    // step holds is a data asset itself, like a material, or the settings a source is imported with, like a texture's, so a
    // step doesn't copy what is imported from it, like the pixels. The value is copied and compared by its type's value
    // hooks. Applying settings leaves nothing unsaved, so a step that only did that has no document.
    //
    // The first write to an asset or its settings in a step keeps what it was, and the history's Commit takes it with what it
    // is by then as a change, unless they are equal. Undoing and redoing a change patch the asset like any edit, and are not
    // recorded. What isn't a value change (a file made, moved or deleted) is an EditChange of its own.
    class AssetEdits final : public EditSource, public AssetObserver
    {
    public:
        // Takes the manager's changes from now on, until it is gone
        explicit AssetEdits(AssetManager& assets);
        ~AssetEdits() override;

        AssetEdits(const AssetEdits&) = delete;
        AssetEdits& operator=(const AssetEdits&) = delete;

        // Drops what was recorded of an asset, as it is called for whatever was removed
        void Forget(AssetID id);

        void BeforePatch(AssetID asset) override { Keep(asset, Part::Asset); }
        void BeforePatchSettings(AssetID source) override { Keep(source, Part::Settings); }

        void Collect(std::vector<std::unique_ptr<EditChange>>& changes) override;
        void Discard() override;
    private:
        // What of an asset a change is of
        enum class Part
        {
            Asset,
            Settings
        };

        // What an asset's object was when a step first wrote to it
        struct Pending
        {
            AssetID Id;
            Part Of;
            AnyValue Before;
        };

        // One asset's object as a step found it and left it
        class AssetChange final : public EditChange
        {
        public:
            AssetChange(AssetEdits& edits, AssetID id, Part part, AnyValue before, AnyValue after)
                : m_edits(edits), m_id(id), m_part(part), m_before(std::move(before)), m_after(std::move(after)) {}

            // An asset that is gone is skipped
            void Undo() override { Restore(m_before); }
            void Redo() override { Restore(m_after); }

            // Applying settings leaves nothing unsaved, so there is no document to be saved or not
            AssetID Document() const override { return m_part == Part::Asset ? m_id : AssetID{}; }
        private:
            void Restore(const AnyValue& state);

            AssetEdits& m_edits;
            AssetID m_id;
            Part m_part;
            AnyValue m_before;
            AnyValue m_after;
        };

        // The object as it is now
        [[nodiscard]] ConstAnyPtr Current(AssetID id, Part part) const;

        void Keep(AssetID id, Part part);

        AssetManager& m_assets;

        // The writes of the step being recorded, one for each asset and part
        std::vector<Pending> m_pending;

        // While an undo or redo writes, which isn't a change to record
        bool m_applying = false;
    };
}
