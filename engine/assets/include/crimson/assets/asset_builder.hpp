#pragma once
#include <algorithm>
#include <concepts>
#include <cstdint>
#include <functional>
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

    // What an asset type has: the file it is read from when that is the asset itself, and how it is stored
    struct AssetFacet
    {
        // Only a data asset, one saved whole in a file of its own, lists them. An imported one is read from the files of its importer.
        std::vector<std::string> Extensions;

        std::function<std::unique_ptr<AssetStore>()> MakeStore;

        // For a data asset: reads the file through the type's fields and hands over the asset
        std::function<bool(const nlohmann::ordered_json& file, const DocumentContext& context, ImportSource& source, ImportOutputs& outputs)> Load;

        // Runs on an asset that was read, and says false for one that can't be used, which fails the import. It can log, and change it.
        std::function<bool(MutAnyPtr asset, ImportSource& source)> Check;

        // The text of a new file, for a type that can be created
        std::function<std::optional<std::string>(const AssetManager& assets)> NewFile;

        [[nodiscard]] bool IsData() const { return !Extensions.empty(); }
    };

    template <>
    struct TypeDescription<AssetFacet>
    {
        static constexpr std::string_view kId = "crimson.facet.asset";
        static constexpr std::string_view kName = "Asset";
    };

    // A type of asset that an import can make besides its main one, and the settings field that names, by output, the asset
    // used in place of one
    struct SubAssetKind
    {
        const TypeInfo* Type = nullptr;

        // The key of the settings field the rows are in
        std::string Field;

        // The outputs the settings, as the meta has them, hand out something else for, by the ids written there, which are
        // empty for none. Nothing is looked up, as the database reads them before it knows the assets.
        std::function<std::vector<std::pair<std::string, AssetID>>(const nlohmann::json& settings)> Remapped;

        // Sets the output of that name to hand out the asset, in the settings
        std::function<void(MutAnyPtr settings, const std::string& name, AssetID asset, const AssetDatabase& assets)> Remap;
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

        // Keeps the settings of each source it imported
        std::function<std::unique_ptr<AssetStore>()> MakeStore;

        // The settings without the rows of sub-assets. What an importer caches doesn't depend on them, as they only say what
        // the model hands out, so a cache of it can be found without them.
        [[nodiscard]] nlohmann::json CachedSettings(const nlohmann::json& settings) const
        {
            nlohmann::json kept = settings;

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

    template <>
    struct TypeDescription<ImporterFacet>
    {
        static constexpr std::string_view kId = "crimson.facet.importer";
        static constexpr std::string_view kName = "Importer";
    };

    // What a type is as an asset or an importer, or null if it isn't
    [[nodiscard]] inline const AssetFacet* AssetOf(const TypeInfo& type) { return type.Facets.Find<AssetFacet>(); }
    [[nodiscard]] inline const ImporterFacet* ImporterOf(const TypeInfo& type) { return type.Facets.Find<ImporterFacet>(); }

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

            // The fields are the type's by the time it runs
            const TypeInfo* self = &type;

            facet.Load = [self](const nlohmann::ordered_json& file, const DocumentContext& context, ImportSource& source, ImportOutputs& outputs)
            {
                T asset{};
                if (!documents::ReadFields(self->Fields, file, &asset, context, source.Info().Path))
                    return false;

                const AssetFacet* facet = self->Facets.Find<AssetFacet>();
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
                T* object = static_cast<T*>(detail::ErasedAccess::Data(asset, TypeOf<T>()));
                return object && check(*object, source);
            };
            return *this;
        }

        // Makes new files of the type: what one starts as, or nothing if it can't be made, which logs why
        AssetBuilder& Creatable(std::function<std::optional<T>(const AssetManager&)> make)
        {
            const TypeInfo* self = &this->m_type;

            this->m_type.Facets.template Add<AssetFacet>().NewFile = [self, make = std::move(make)](const AssetManager& assets) -> std::optional<std::string>
            {
                const std::optional<T> value = make(assets);
                if (!value)
                    return std::nullopt;

                return documents::Dump(documents::WriteFields(self->Fields, &*value, ContextOf(assets)));
            };

            return *this;
        }
    };

    // An importer, whose fields are its import settings, and which makes an asset of a type from the files it reads
    template <typename T>
    class ImporterBuilder : public FacetBuilder<T, ImporterBuilder<T>>
    {
    public:
        ImporterBuilder(TypeInfo& type, std::vector<std::string> extensions) : FacetBuilder<T, ImporterBuilder<T>>(type)
        {
            static_assert(NativeImporter<T>, "An importer needs a 'bool Import(ImportSource&, ImportOutputs&) const'");

            ImporterFacet& facet = type.Facets.Add<ImporterFacet>();
            facet = ImporterFacet{};
            facet.Extensions = std::move(extensions);
            facet.MakeStore = [] { return std::make_unique<TypedAssetStore<T>>(); };

            facet.Import = [](ConstAnyPtr settings, ImportSource& source, ImportOutputs& outputs)
            {
                const T* importer = static_cast<const T*>(detail::ErasedAccess::Data(settings, TypeOf<T>()));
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
        // in, and what the Inspector draws as one row per output
        template <typename A>
        ImporterBuilder& SubAssets(std::string id, std::string name, SubAssetRemap<A> T::* member)
        {
            this->m_type.Facets.template Add<ImporterFacet>().SubAssets.push_back(SubAssetKind{
                .Type = &TypeOf<A>(),
                .Field = id,
                .Remapped = [id](const nlohmann::json& settings)
                {
                    std::vector<std::pair<std::string, AssetID>> remapped;

                    const auto found = settings.is_object() ? settings.find(id) : settings.end();
                    if (found == settings.end() || !found->is_object())
                        return remapped;

                    for (const auto& [output, ref] : found->items())
                    {
                        // None is a row of its own, as no row at all is the sub-asset
                        if (ref.is_null())
                            remapped.emplace_back(output, AssetID{});
                        else if (const AssetID asset = asset_references::WrittenId(nlohmann::ordered_json(ref)))
                            remapped.emplace_back(output, asset);
                    }

                    return remapped;
                },
                .Remap = [member](MutAnyPtr settings, const std::string& output, AssetID asset, const AssetDatabase& assets)
                {
                    T* object = static_cast<T*>(detail::ErasedAccess::Data(settings, TypeOf<T>()));
                    if (!object)
                        return;

                    // The asset is of the type the output is, or none
                    (object->*member).Assets[output] = asset ? assets.TryAs<A>(asset).value_or(TypedAssetID<A>{}) : TypedAssetID<A>{};
                } });

            return this->Field(std::move(id), std::move(name), member);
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
