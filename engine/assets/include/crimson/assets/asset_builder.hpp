#pragma once
#include <algorithm>
#include <concepts>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/asset_fields.hpp"
#include "crimson/assets/asset_references.hpp"
#include "crimson/assets/asset_store.hpp"
#include "crimson/assets/import_source.hpp"
#include "crimson/assets/value_json.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    class AssetManager;

    // An importer is a class whose members are its settings, and which reads one source into the outputs it declared
    template <typename T>
    concept NativeImporter = requires(const T& importer, ImportSource& source, ImportOutputs& outputs)
    {
        { importer.Import(source, outputs) } -> std::same_as<bool>;
    };

    // What an asset's file holds besides its fields, under one key. Only a scene has one: its entities.
    struct AssetBody
    {
        std::string Key;

        void (*Read)(const Json& body, MutAnyPtr asset, const ReadPlace& at) = nullptr;
        Json (*Write)(ConstAnyPtr asset, const AssetDatabase& assets) = nullptr;

        // Each value in it that can refer to assets: every component, and the scene of every instance. In the loaded asset, and
        // in the JSON of one that isn't.
        void (*VisitValues)(ConstAnyPtr asset, const TypeRegistry& types, const std::function<void(ConstAnyPtr value)>& visit) = nullptr;
        void (*VisitJson)(Json& body, const TypeRegistry& types, const std::function<void(const TypeInfo& type, Json& value)>& visit) = nullptr;

        // Gives the ids the asset needs to stay the same across loads, for an entity that was written by hand. Returns whether
        // it changed.
        bool (*FillIds)(Json& body) = nullptr;
    };

    // What an asset type has: the file it is read from when that is the asset itself, and how it is stored
    struct AssetFacet
    {
        // Only a data asset, one saved whole in a file of its own, lists them. An imported one is read from the files of its importer.
        std::vector<std::string> Extensions;

        std::function<std::unique_ptr<AssetStore>()> MakeStore;

        // For a data asset: reads the file as the type and hands over the asset
        std::function<bool(const Json& file, ImportSource& source, ImportOutputs& outputs)> Load;

        std::optional<AssetBody> Body;

        // Runs on an asset that was read, and says false for one that can't be used, which fails the import. It can log, and change it.
        std::function<bool(MutAnyPtr asset, ImportSource& source)> Check;

        // What a new file holds, for a type that can be created. Empty if it can't be made, which it logs.
        std::function<AnyValue(const AssetManager& assets)> New;

        [[nodiscard]] bool IsData() const { return !Extensions.empty(); }
    };

    // A type of asset that an import can make besides its main one, and the settings field that names, by output, the asset
    // used in place of one
    struct SubAssetKind
    {
        const TypeInfo* Type = nullptr;

        // The key of the settings field the rows are in, which is a map of the type's ids by output: one with an asset is that
        // asset, one with an empty id is none, and an output without a row is its own sub-asset. A row is only the default the
        // model hands out, so it changes nothing that refers to the sub-asset.
        std::string Field;
    };

    // What an importer has: the files it reads, and what it makes of them. Its fields are the import settings.
    struct ImporterFacet
    {
        std::vector<std::string> Extensions;
        const TypeInfo* Main = nullptr;
        std::vector<SubAssetKind> SubAssets;

        // Changes when what it makes of the same file and settings does, which imports every source of it again
        uint32_t Version = 1;

        // The version of the outside tools whose output the import keeps, which a cached result and the stamp depend on,
        // like Version. Null: it has none.
        std::string_view (*Tools)() = nullptr;

        std::function<bool(ConstAnyPtr settings, ImportSource& source, ImportOutputs& outputs)> Import;

        // The text of a new source file, for an importer whose files can be created
        std::function<std::optional<std::string>()> NewFile;

        // The settings written as their fields, without the rows of sub-assets. What an importer caches doesn't depend on them,
        // as they only say what the model hands out, so a cache of it can be found without them.
        [[nodiscard]] nlohmann::json CachedSettings(ConstAnyPtr settings, const AssetDatabase& assets) const
        {
            nlohmann::json kept = documents::Write(settings, assets);

            if (kept.is_object())
            {
                for (const SubAssetKind& kind : SubAssets)
                    kept.erase(kind.Field);
            }

            return kept;
        }

        // The kind of sub-asset of that type, or null if it makes none
        [[nodiscard]] const SubAssetKind* SubAssetOf(const TypeInfo& type) const
        {
            const auto found = std::ranges::find(SubAssets, &type, &SubAssetKind::Type);
            return found != SubAssets.end() ? &*found : nullptr;
        }
    };

    // What a type is as an asset or an importer, or null if it isn't
    [[nodiscard]] inline const AssetFacet* AssetOf(const TypeInfo& type) { return type.Facets.Find<AssetFacet>(); }
    [[nodiscard]] inline const ImporterFacet* ImporterOf(const TypeInfo& type) { return type.Facets.Find<ImporterFacet>(); }

    // What the type's file holds besides its fields, or null for one that has only those
    [[nodiscard]] inline const AssetBody* BodyOf(const TypeInfo& type)
    {
        const AssetFacet* asset = AssetOf(type);
        return asset && asset->Body ? &*asset->Body : nullptr;
    }

    // Whether the type is an asset that is saved whole in a file of its own
    [[nodiscard]] inline bool IsDataAsset(const TypeInfo& type)
    {
        const AssetFacet* asset = AssetOf(type);
        return asset && asset->IsData();
    }

    // The registered types of assets and of importers, in the order they were registered
    [[nodiscard]] inline auto AssetTypes(const TypeRegistry& types) { return types.With<AssetFacet>(); }
    [[nodiscard]] inline auto Importers(const TypeRegistry& types) { return types.With<ImporterFacet>(); }

    // An asset, which is made by an import: of a file that is the asset (with extensions), or by an importer. Made on a
    // type's builder.
    //
    //   type.Facet<AssetBuilder<Material>>(std::vector<std::string>{ ".mat" }).Check(...).Creatable(...);
    template <typename T>
    class AssetBuilder : public FacetBuilder<T, AssetBuilder<T>>
    {
    public:
        AssetBuilder(TypeInfo& type, std::vector<std::string> extensions = {}) : FacetBuilder<T, AssetBuilder<T>>(type)
        {
            AssetFacet& facet = type.Facets.Add<AssetFacet>();
            facet = AssetFacet{};
            facet.Extensions = std::move(extensions);
            facet.MakeStore = [] { return std::make_unique<TypedAssetStore<T>>(); };

            facet.Load = [](const Json& file, ImportSource& source, ImportOutputs& outputs)
            {
                T asset{};
                if (!documents::Read(file, &asset, source.Database(), source.Info().Path))
                    return false;

                const AssetFacet* facet = AssetOf(TypeOf<T>());
                if (facet->Check && !facet->Check(&asset, source))
                    return false;

                outputs.Main(std::move(asset));
                return true;
            };
        }

        // Looks at an asset that was read, and refuses it with false, which is logged by the check. It can also change it.
        AssetBuilder& Check(std::function<bool(T&, ImportSource&)> check)
        {
            this->m_type.Facets.template Add<AssetFacet>().Check = [check = std::move(check)](MutAnyPtr asset, ImportSource& source)
            {
                T* object = static_cast<T*>(ErasedAccess::Data(asset, TypeOf<T>()));
                return object && check(*object, source);
            };
            return *this;
        }

        // What its file holds besides the fields
        AssetBuilder& Body(AssetBody body)
        {
            this->m_type.Facets.template Add<AssetFacet>().Body = std::move(body);
            return *this;
        }

        // Makes new files of the type: what one starts as, or nothing if it can't be made, which logs why
        AssetBuilder& Creatable(std::function<std::optional<T>(const AssetManager&)> make)
        {
            this->m_type.Facets.template Add<AssetFacet>().New = [make = std::move(make)](const AssetManager& assets)
            {
                std::optional<T> value = make(assets);
                return value ? AnyValue::Of(std::move(*value)) : AnyValue();
            };

            return *this;
        }
    };

    // An importer, whose fields are its import settings, and which makes an asset of a type from the files it reads
    template <NativeImporter T>
    class ImporterBuilder : public FacetBuilder<T, ImporterBuilder<T>>
    {
    public:
        ImporterBuilder(TypeInfo& type, std::vector<std::string> extensions) : FacetBuilder<T, ImporterBuilder<T>>(type)
        {
            ImporterFacet& facet = type.Facets.Add<ImporterFacet>();
            facet = ImporterFacet{};
            facet.Extensions = std::move(extensions);

            facet.Import = [](ConstAnyPtr settings, ImportSource& source, ImportOutputs& outputs)
            {
                const T* importer = static_cast<const T*>(ErasedAccess::Data(settings, TypeOf<T>()));
                return importer && importer->Import(source, outputs);
            };
        }

        // The main asset of an import
        template <typename A>
        ImporterBuilder& Produces()
        {
            this->m_type.Facets.template Add<ImporterFacet>().Main = &TypeOf<A>();
            return *this;
        }

        // A type of asset that an import can make besides the main one, and the settings member that names the asset the model
        // hands out by default for an output of it, which is a field of the settings like any other: what extracting one fills
        // in. The Inspector draws it as one row per output, which a map's own rows don't tell, so it is hidden from the fields.
        template <typename A>
        ImporterBuilder& SubAssets(std::string id, std::string name, std::map<std::string, TypedAssetID<A>> T::* member)
        {
            this->m_type.Facets.template Add<ImporterFacet>().SubAssets.push_back(SubAssetKind{ .Type = &TypeOf<A>(), .Field = id });
            return this->Field(id, name, member).Hidden();
        }

        // Says that what it makes of the same file and settings changed, which imports every source of it again
        ImporterBuilder& Version(uint32_t version)
        {
            this->m_type.Facets.template Add<ImporterFacet>().Version = version;
            return *this;
        }

        // Says which version of the outside tools it keeps the output of, for a change of them to import again
        ImporterBuilder& Tools(std::string_view (*version)())
        {
            this->m_type.Facets.template Add<ImporterFacet>().Tools = version;
            return *this;
        }

        // Makes new source files, which start as the text
        ImporterBuilder& Creatable(std::string_view source)
        {
            this->m_type.Facets.template Add<ImporterFacet>().NewFile = [text = std::string(source)]() -> std::optional<std::string> { return text; };
            return *this;
        }
    };
}
