#pragma once
#include <concepts>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>
#include "crimson/asset_manager/asset_types.hpp"
#include "crimson/core/embedded_resource.hpp"
#include "crimson/renderer/resource_manager.hpp"

namespace crimson
{
    class AssetManager;
    class ImportCache;

    // What loading a type of asset gives, and what its file says, as the type's struct names them
    template <typename T>
    using LoadedAsset = typename T::Loaded;

    template <typename T>
    using AssetData = typename T::Data;

    enum class AssetUpdate
    {
        Failed,
        Updated,  // the asset's handle is the same
        Replaced  // the asset was made again, with a new handle, which lookups give from now on
    };

    struct ImportContext
    {
        GpuResourceManager& Gpu;
        AssetManager&       Assets;
        ImportCache&        Cache; // where this import's results are kept, chosen by where its source comes from
        std::vector<std::filesystem::path> Dependencies{}; // other files the asset was made from, for reloading it when they change
        std::vector<AssetID> Uses{}; // the assets this one was made from, for it to be updated when they change
    };

    // The asset an importer is loading. Importers get its bytes from here instead of opening the file,
    // as an engine resource has no file.
    struct AssetSource
    {
        const AssetInfo& Info;
        std::filesystem::path File; // empty for an engine resource
        const EmbeddedFile* Embedded = nullptr;

        // Logs when it fails
        [[nodiscard]] std::optional<std::string> Read() const;
    };

    // What the manager does to a type's files without parsing them, as the type's struct names it: point references at
    // assets that moved, and write in the ids the files need to stay the same across loads. Null where a type has none.
    // Each takes the file's text and gives the changed text, or nothing if there is nothing to change.
    struct AssetFileEdits
    {
        std::optional<std::string> (*UpdateReferences)(std::string_view text, const std::unordered_map<std::string, AssetID>& moved, const AssetManager&) = nullptr; // moved is old path to id
        std::optional<std::string> (*AddMissingIds)(std::string_view text) = nullptr; // ids of the file's own, like a scene's entities
        std::optional<std::string> (*AddMissingGuids)(std::string_view text, const AssetManager&, std::string_view name) = nullptr; // of references found by path

        // Takes each one the type's struct has
        template <typename T>
        static constexpr AssetFileEdits Of()
        {
            AssetFileEdits edits;

            if constexpr (requires { T::UpdateReferences; })
                edits.UpdateReferences = T::UpdateReferences;

            if constexpr (requires { T::AddMissingIds; })
                edits.AddMissingIds = T::AddMissingIds;

            if constexpr (requires { T::AddMissingGuids; })
                edits.AddMissingGuids = T::AddMissingGuids;

            return edits;
        }
    };

    // What makes files of some extensions into assets of a type
    class AssetImporterBase
    {
    public:
        virtual ~AssetImporterBase() = default;

        [[nodiscard]] virtual AssetType Type() const = 0;
        [[nodiscard]] virtual std::span<const std::string_view> Extensions() const = 0;
        [[nodiscard]] virtual nlohmann::json DefaultSettings() const = 0;

        // The contents of a new file of this type. Nothing means the type can't be created.
        [[nodiscard]] virtual std::optional<std::string> NewFile(const AssetManager&) const { return std::nullopt; }

        // Whether a change to the file on disk should load the asset again
        [[nodiscard]] virtual bool ReloadsWhenChanged() const { return false; }

        // Frees what the importer made to share between its assets, once they are all unloaded
        virtual void ReleaseShared(GpuResourceManager&) {}
    };

    // One that also loads them. Errors go to the log and give nothing.
    template <typename T>
    class AssetImporter : public AssetImporterBase
    {
    public:
        [[nodiscard]] AssetType Type() const final { return AssetType::Of<T>(); }

        virtual std::optional<LoadedAsset<T>> Load(const AssetSource& source, ImportContext& ctx) = 0;
        virtual void Unload(LoadedAsset<T>& asset, GpuResourceManager& gpu) = 0;

        // Makes the asset from data that may have been edited, instead of from its file. Nothing if the type can't.
        virtual std::optional<LoadedAsset<T>> Create(const AssetData<T>&, const AssetSource&, ImportContext&) { return std::nullopt; }

        // Shows other data on the loaded asset without making it again. False means it has to be made again.
        virtual bool Update(LoadedAsset<T>&, const AssetData<T>& /*from*/, const AssetData<T>& /*to*/, ImportContext&) { return false; }

        // Points the asset at one it uses that was loaded again or removed. False means it has to be made again.
        virtual bool UpdateUse(LoadedAsset<T>&, const AssetInfo&, AssetID /*used*/, ImportContext&) { return false; }
    };

    // Whether a type of asset loads as something. Scenes don't: they are read as data instead.
    template <typename T>
    concept LoadableAsset = requires { typename T::Loaded; };

    // What the struct of an asset type has to say for AssetManager::RegisterType to take it: what it is called,
    // what its file holds, how to parse and write that if it holds any, and the types it is made from. A type whose
    // files hold references names how both to move and to fill them (see AssetFileEdits).
    template <typename T>
    concept CompleteAssetType =
        requires
        {
            typename T::Data;
            { T::Uses } -> std::convertible_to<std::span<const AssetType>>;
        }
        && std::same_as<decltype(T::Name), const std::string_view> // a constant, as it is the type's identity
        && (std::is_same_v<typename T::Data, NoAssetData> || requires { T::Parse; T::Write; })
        && (requires { T::UpdateReferences; } == requires { T::AddMissingGuids; });

    // Whether an importer can make the assets of a type: it is made without arguments, and loads what the type says it loads
    template <typename Importer, typename T>
    concept ImporterFor = std::derived_from<Importer, AssetImporterBase> && std::default_initializable<Importer>
        && (!LoadableAsset<T> || std::derived_from<Importer, AssetImporter<T>>);
}
