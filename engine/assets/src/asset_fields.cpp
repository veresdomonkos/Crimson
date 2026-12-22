#include "crimson/assets/asset_fields.hpp"

#include "crimson/assets/asset_manager.hpp"
#include "crimson/core/log.hpp"

namespace crimson
{
    const AssetRefFacet* DropReferenceOf(const TypeInfo& type)
    {
        const ListFacet* list = type.Facets.Find<ListFacet>();
        return (list ? *list->Element : type).Facets.Find<AssetRefFacet>();
    }

    bool SetSubAssetRow(MutAnyPtr remap, const std::string& output, AssetID asset, const AssetDatabase& assets)
    {
        const MapFacet& rows = *remap.Type()->Facets.Find<MapFacet>();
        AnyValue row = rows.Element->Value->Construct();
        bool set = false;

        row.Patch([&](MutAnyPtr element) { set = rows.Element->Facets.Find<AssetRefFacet>()->Set(element, asset, assets); });

        if (set)
            rows.Insert(remap, output, row.View());

        return set;
    }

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
