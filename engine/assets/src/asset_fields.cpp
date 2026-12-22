#include "crimson/assets/asset_fields.hpp"

#include "crimson/assets/asset_manager.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    const DocumentContext* DocumentOf(ConstAnyPtr document)
    {
        const DocumentContext* context = document.TryAs<DocumentContext>();
        if (!context)
            LOG_ERROR("[Assets] A field with an asset was read or written without the document it is part of");

        return context;
    }

    DocumentContext ContextOf(const AssetManager& assets)
    {
        return assets.Context();
    }
}
