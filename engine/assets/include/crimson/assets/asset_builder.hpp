#pragma once
#include <algorithm>
#include <concepts>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "crimson/assets/asset_database.hpp"
#include "crimson/assets/asset_fields.hpp"
#include "crimson/assets/asset_references.hpp"
#include "crimson/assets/asset_store.hpp"
#include "crimson/assets/import_source.hpp"
#include "crimson/assets/value_json.hpp"
#include "crimson/reflection/type_builder.hpp"
#include "crimson/reflection/type_registry.hpp"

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

    // A step that brings the JSON of a file from one version to the next. It goes by the keys as they were then, and by no
    // registered type, as those change and what an old file says doesn't. A value that isn't what it should be is left as it
    // is, for reading the file to refuse.
    using FileUpgrade = void (*)(Json& file);

    // What an asset type has: the file it is read from when that is the asset itself, and how it is stored
    struct AssetTypeInfo final : TypeRole
    {
        // Of the file that is the asset, like ".mat". Empty for one that an importer makes from its files.
        std::string Extension;

        std::function<std::unique_ptr<AssetStore>()> MakeStore;

        // For a data asset: reads the file as the type and hands over the asset
        std::function<bool(const Json& file, ImportSource& source, ImportOutputs& outputs)> Load;

        std::optional<AssetBody> Body;

        // From version 1 on, so the newest version is one more than there are
        std::vector<FileUpgrade> Upgrades;

        // Runs on an asset that was read, and says false for one that can't be used, which fails the import. It can log, and change it.
        std::function<bool(MutAnyPtr asset, ImportSource& source)> Check;

        // What a new file holds, for a type that can be created. Empty if it can't be made, which it logs.
        std::function<AnyValue(const AssetManager& assets)> New;

        [[nodiscard]] bool IsData() const { return !Extension.empty(); }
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
    struct ImporterInfo final : TypeRole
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
        std::optional<std::string> NewFile;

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

    // What the type has as an asset or as an importer, or null if it isn't one
    [[nodiscard]] inline const AssetTypeInfo* AssetOf(const TypeInfo& type) { return dynamic_cast<const AssetTypeInfo*>(type.Role.get()); }
    [[nodiscard]] inline const ImporterInfo* ImporterOf(const TypeInfo& type) { return dynamic_cast<const ImporterInfo*>(type.Role.get()); }

    // What the type's file holds besides its fields, or null for one that has only those
    [[nodiscard]] inline const AssetBody* BodyOf(const TypeInfo& type)
    {
        const AssetTypeInfo* asset = AssetOf(type);
        return asset && asset->Body ? &*asset->Body : nullptr;
    }

    // Whether the type is an asset that is saved whole in a file of its own
    [[nodiscard]] inline bool IsDataAsset(const TypeInfo& type)
    {
        const AssetTypeInfo* asset = AssetOf(type);
        return asset && asset->IsData();
    }

    // The registered types of assets and of importers, in the order they were registered
    [[nodiscard]] inline auto AssetTypes(const TypeRegistry& types)
    {
        return types.Types() | std::views::filter([](const TypeInfo& type) { return AssetOf(type) != nullptr; });
    }

    [[nodiscard]] inline auto Importers(const TypeRegistry& types)
    {
        return types.Types() | std::views::filter([](const TypeInfo& type) { return ImporterOf(type) != nullptr; });
    }

    // Describes an asset. Its fields are what its file says when that is the asset itself, and one that is made from other
    // files, by an importer, has none.
    //
    //   void Describe(AssetBuilder<Material>& material)
    //   {
    //       material.Named("Material", "Material").File(".mat").Export("shader", &Material::Shader);
    //   }
    template <typename T>
    class AssetBuilder : public FieldsBuilder<T, AssetBuilder<T>>
    {
    public:
        explicit AssetBuilder(TypeInfo& type) : FieldsBuilder<T, AssetBuilder<T>>(type), m_asset(type.MakeRole<AssetTypeInfo>())
        {
            m_asset.MakeStore = [] { return std::make_unique<TypedAssetStore<T>>(); };

            m_asset.Load = [](const Json& file, ImportSource& source, ImportOutputs& outputs)
            {
                T asset{};
                if (!documents::Read(file, &asset, source.Database(), source.Info().Path))
                    return false;

                const AssetTypeInfo& info = *AssetOf(TypeOf<T>());
                if (info.Check && !info.Check(&asset, source))
                    return false;

                outputs.Main(std::move(asset));
                return true;
            };
        }

        // It is saved whole, as its fields, in files with the extension
        AssetBuilder& File(std::string extension)
        {
            m_asset.Extension = std::move(extension);
            return *this;
        }

        // What its file holds besides the fields
        AssetBuilder& Body(AssetBody body)
        {
            m_asset.Body = std::move(body);
            return *this;
        }

        // How files of an older version are made the newest one, before anything reads them. A change of what the files say adds
        // a step at the end, and the ones before it stay as they are.
        AssetBuilder& Upgrades(std::vector<FileUpgrade> steps)
        {
            m_asset.Upgrades = std::move(steps);
            return *this;
        }

        // Looks at an asset that was read, and refuses it with false, which is logged by the check. It can also change it.
        AssetBuilder& Check(std::function<bool(T&, ImportSource&)> check)
        {
            m_asset.Check = [check = std::move(check)](MutAnyPtr asset, ImportSource& source) { return check(asset.As<T>(), source); };
            return *this;
        }

        // Makes new files of the type: what one starts as, or nothing if it can't be made, which logs why
        AssetBuilder& Creatable(std::function<std::optional<T>(const AssetManager&)> make)
        {
            m_asset.New = [make = std::move(make)](const AssetManager& assets)
            {
                std::optional<T> value = make(assets);
                return value ? AnyValue::Of(std::move(*value)) : AnyValue();
            };

            return *this;
        }
    private:
        AssetTypeInfo& m_asset;
    };

    // Describes an importer, which makes an asset from the files it reads. Its fields are the import settings.
    //
    //   void Describe(ImporterBuilder<ObjImporter>& importer)
    //   {
    //       importer.Named("ObjImporter", "OBJ Importer").Files({ ".obj" }).Produces<Mesh>().Export("flipV", &ObjImporter::FlipV);
    //   }
    template <NativeImporter T>
    class ImporterBuilder : public FieldsBuilder<T, ImporterBuilder<T>>
    {
    public:
        explicit ImporterBuilder(TypeInfo& type) : FieldsBuilder<T, ImporterBuilder<T>>(type), m_importer(type.MakeRole<ImporterInfo>())
        {
            m_importer.Import = [](ConstAnyPtr settings, ImportSource& source, ImportOutputs& outputs) { return settings.As<T>().Import(source, outputs); };
        }

        // The extensions of the files it reads
        ImporterBuilder& Files(std::vector<std::string> extensions)
        {
            m_importer.Extensions = std::move(extensions);
            return *this;
        }

        // The main asset of an import
        template <typename A>
        ImporterBuilder& Produces()
        {
            m_importer.Main = &TypeOf<A>();
            return *this;
        }

        // A type of asset that an import can make besides the main one, and the settings member that names the asset the model
        // hands out by default for an output of it, which is a field of the settings like any other: what extracting one fills
        // in. The Inspector draws it as one row per output.
        template <typename A>
        ImporterBuilder& SubAssets(std::string_view key, std::map<std::string, TypedAssetID<A>> T::* member)
        {
            m_importer.SubAssets.push_back(SubAssetKind{ .Type = &TypeOf<A>(), .Field = std::string(key) });
            return this->Export(key, member);
        }

        // Says that what it makes of the same file and settings changed, which imports every source of it again
        ImporterBuilder& Version(uint32_t version)
        {
            m_importer.Version = version;
            return *this;
        }

        // Says which version of the outside tools it keeps the output of, for a change of them to import again
        ImporterBuilder& Tools(std::string_view (*version)())
        {
            m_importer.Tools = version;
            return *this;
        }

        // Makes new source files, which start as the text
        ImporterBuilder& Creatable(std::string_view source)
        {
            m_importer.NewFile = std::string(source);
            return *this;
        }
    private:
        ImporterInfo& m_importer;
    };

    template <typename T> requires requires(AssetBuilder<T>& asset) { Describe(asset); }
    void Fill(TypeInfo& info, std::type_identity<T>)
    {
        AssetBuilder<T> builder(info);
        Describe(builder);
    }

    template <typename T> requires requires(ImporterBuilder<T>& importer) { Describe(importer); }
    void Fill(TypeInfo& info, std::type_identity<T>)
    {
        ImporterBuilder<T> builder(info);
        Describe(builder);
    }
}
