#pragma once
#include "crimson/assets/asset_id.hpp"

namespace crimson
{
    // What the asset manager tells about the changes made through its public Patch and PatchSettings, for whoever keeps them
    // (the editor's undo). Each is called after the change is allowed and before its callback runs, so the observer can read
    // the old value. Import, reimport, revert, UpdateReferencesTo, Extract and source changes write the stores directly and
    // tell it nothing, and so does Save(id, write), as a save is not an edit. An observer that applies changes itself
    // ignores what it is told while it does. It reads what it is told about and doesn't change the asset.
    class AssetObserver
    {
    public:
        virtual ~AssetObserver() = default;

        // The data asset is about to be patched
        virtual void BeforePatch(AssetID asset) = 0;

        // The source's import settings are about to be patched, which applies them
        virtual void BeforePatchSettings(AssetID source) = 0;
    };
}
