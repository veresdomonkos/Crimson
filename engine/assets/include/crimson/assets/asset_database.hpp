#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "crimson/assets/asset_id.hpp"
#include "crimson/assets/asset_types.hpp"
#include "crimson/core/embedded_resource.hpp"

namespace crimson
{
    // A reference to an asset that isn't there, with what it was written as, for a save to write it back the same way
    struct MissingAsset
    {
        std::string Path;
        bool PathOnly = false; // written by hand without a guid, so its id was made up from the path
        const TypeInfo* Type = nullptr; // what it was read as, so it keeps a typed id while its asset is away
    };

    // What a scan found out, for the caller to act on
    struct AssetScan
    {
        std::vector<AssetID> Gone; // their files are gone, but they are still known until they are removed
        std::unordered_map<std::string, AssetID> Moved; // the old path of each asset whose file moved, to its id
        std::vector<AssetID> Added; // assets this scan gave a new id, as their file or its meta is new
        bool Again = false; // a file has the id of one that is gone and is something else, so it is found once that is removed
    };

    class TypeRegistry;

    // Knows which assets exist, where they are and what type they are, and does the file operations on them. It knows no
    // formats and loads nothing: a file type, which an extension maps to, is told to it by whoever registers the type.
    //
    // Asset paths are relative to the folder, with forward slashes. The engine's own shaders, materials and scenes are
    // always known too, read-only, under "engine/", and none of the file operations work on them. What an import made
    // besides the asset, its sub-assets, are known too, as "<path>#<name>", and are part of their source: they go with it,
    // and no file operation works on one. An invalid id gives
    // nothing without logging, so a component's empty asset slot needs no check.
    class AssetDatabase
    {
    public:
        AssetDatabase(const TypeRegistry& types, std::filesystem::path root);

        // Whose types the assets are, for their names
        [[nodiscard]] const TypeRegistry& Types() const { return m_types; }

        // What a new file of the registered types has in its meta, and which types the files of each extension are of, are
        // asked of the registry when they are needed, so a type registered later is known from then on (SyncTypes).

        // The registry's types as they are now, for the files they are of: a file that has no importer yet is known as one that
        // is not imported, and is made an asset once there is one (the ones Added). The assets whose type or importer was retired
        // are dropped, which are not assets anymore until it is back (the ones Dropped, as they were). Nothing if the
        // registry is as it was.
        struct TypeSync
        {
            std::vector<AssetID> Added;
            std::vector<AssetInfo> Dropped;
        };

        TypeSync SyncTypes();

        // Makes the engine's own files of the registered file types known. The files must outlive the database, as
        // the records point into them.
        void AddEngineResources(std::span<const EmbeddedFile> files);

        // The files AddEngineResources was given, for what reads an engine file besides the records
        [[nodiscard]] std::span<const EmbeddedFile> EngineResources() const { return m_engineResources; }

        // Looks at the folder: new files become assets, and files moved along with their meta keep their id, also when their
        // new extension makes them another type, which takes one more scan (AssetScan::Again). It removes nothing, as what uses
        // an asset whose file is gone has to be read first. Remove forgets those.
        AssetScan Scan();

        // Forgets the assets, which stay known as missing references, to work again if their files are back
        void Remove(std::span<const AssetID> ids);

        // What exists. None of these load anything.
        [[nodiscard]] const AssetInfo* GetInfo(AssetID id) const;
        [[nodiscard]] AssetID FindId(std::string_view path) const; // an engine asset's old path finds it under its new one

        // The id an engine asset that was renamed has now, for one that was saved with its old id. Any other id stays.
        [[nodiscard]] AssetID Redirect(AssetID id) const;
        [[nodiscard]] std::vector<const AssetInfo*> List(const TypeInfo& type) const; // sorted by path
        [[nodiscard]] std::vector<const AssetInfo*> ListAll() const; // sorted by path
        [[nodiscard]] const std::filesystem::path& GetRoot() const { return m_root; }
        [[nodiscard]] std::filesystem::path GetFilePath(AssetID id) const; // empty for an engine asset and a sub-asset

        // The executable's copy of an engine asset's file, and null for any other, or if there is no such asset
        [[nodiscard]] const EmbeddedFile* GetEmbedded(AssetID id) const;

        // An engine asset's old path to its id, for the files that still name it
        [[nodiscard]] const std::unordered_map<std::string, AssetID>& RenamedEnginePaths() const { return m_renamedPaths; }

        // Changes when assets are added, removed or renamed. For whatever keeps something worked out from the assets.
        [[nodiscard]] uint64_t Version() const { return m_version; }

        // A reference that was read while its asset wasn't there keeps its id, for it to be saved and work again once the
        // file is back. Reading a reference is only a read of the project, so remembering one counts as const.
        [[nodiscard]] bool IsMissing(AssetID id) const { return id && !GetInfo(id); }
        [[nodiscard]] const MissingAsset* GetMissing(AssetID id) const; // null unless IsMissing
        bool RememberMissing(AssetID id, MissingAsset ref) const; // whether it is new, for a warning only the first time

        // The type of an asset, and of a missing one what it was read as, so a material can keep a texture that isn't there, and
        // save it. Null for an empty id and one that nothing is known of.
        [[nodiscard]] const TypeInfo* GetType(AssetID id) const;

        // The id with its type, or nothing if GetType is another one or null
        template <typename T>
        [[nodiscard]] std::optional<TypedAssetID<T>> TryAs(AssetID id) const
        {
            return GetType(id) == &TypeOf<T>() ? std::optional(TypedAssetID<T>(id)) : std::nullopt;
        }

        // The same for an id that is known to be of the type, which is empty for an empty or unknown id, as a reference to an
        // asset that was never there is ordinary data. A known or missing asset of another type is a mistake in the caller: it
        // is logged, and the program ends.
        template <typename T>
        [[nodiscard]] TypedAssetID<T> As(AssetID id) const
        {
            if (const std::optional<TypedAssetID<T>> typed = TryAs<T>(id))
                return *typed;

            if (id && (GetInfo(id) || GetMissing(id)))
                AbortNotOfType(id, TypeOf<T>());

            return {};
        }

        // The asset at the path if it is a T, and none for another type and a path with nothing
        template <typename T>
        [[nodiscard]] TypedAssetID<T> Find(std::string_view path) const { return TryAs<T>(FindId(path)).value_or(TypedAssetID<T>{}); }

        // The file operations. These report failures in the log, and leave the references to the asset to the caller.

        // Whether a file of the type can be made at the path. Logs if not.
        [[nodiscard]] bool CanCreate(std::string_view path, const TypeInfo& type) const;

        // Writes the file with its meta and makes the asset for it. Project assets can't go under "engine/".
        AssetID CreateFile(std::string_view path, const TypeInfo& type, std::string_view contents);

        // Moves the file with its meta, and keeps its extension, as that decides what it is
        bool Rename(AssetID id, std::string_view newPath);

        // Removes the file and its meta, but the asset stays known until Remove
        bool DeleteFile(AssetID id);

        bool WriteFile(AssetID id, std::string_view contents);

        // Makes the settings what the asset's meta file holds, and with them what its outputs hand out. They are of the type of
        // the asset's importer.
        bool SetSettings(AssetID id, AnyValue settings);

        // What the source's import made besides its asset, by name, which its meta keeps. Each output is a sub-asset, part of
        // the source, known by an id that comes from the source's and its name, so it is the same for every import. The
        // outputs that went are missing references.
        bool SetOutputs(AssetID source, std::vector<ImportedOutput> outputs);

        // What the source's last import made besides its asset, and nothing for anything else
        [[nodiscard]] std::span<const ImportedOutput> OutputsOf(AssetID source) const;

        // What the source's settings hand out in place of its output of that name: nothing if there is no row for it, as the
        // sub-asset itself is what it hands out then, and else the row's asset, which is empty for none
        [[nodiscard]] std::optional<AssetID> Replacement(AssetID source, std::string_view name) const;

        // What the source hands out for its output of that name: the row's asset or none if the settings have one, else the
        // sub-asset. Empty too if the source made no output of that name.
        [[nodiscard]] AssetID Output(AssetID source, std::string_view name) const;

        // The id the source's output of that name gets once its import has made it, for what an import makes to refer to its
        // own outputs, which aren't known before it is done. It says nothing of whether there is one, or what the settings
        // hand out for it (Output does).
        template <typename T>
        [[nodiscard]] TypedAssetID<T> PlannedOutput(AssetID source, std::string_view name) const { return TypedAssetID<T>(AssetID::FromName(source, name)); }

        // The sub-assets of the source, which are its outputs, in the order it made them
        [[nodiscard]] std::vector<const AssetInfo*> SubAssetsOf(AssetID source) const;
    private:
        // What is known about every asset
        struct Record
        {
            AssetInfo Info;
            const EmbeddedFile* Embedded = nullptr;
        };

        // What the files of an extension are
        struct FileType
        {
            const TypeInfo* Type = nullptr;     // what a file of it is
            const TypeInfo* Importer = nullptr; // what reads it, null for a file that is the asset
        };

        // What a new file of the type has as settings: its importer's defaults, and nothing for a file that is the asset
        [[nodiscard]] AnyValue DefaultSettings(const FileType& fileType) const;

        // The type of the files with the extension (lowercase, with its dot), by what is registered now
        [[nodiscard]] const FileType* FileTypeOf(const std::string& extension) const;

        void ScanFolder(std::unordered_set<AssetID>& seen, std::vector<AssetID>& added);
        AssetID RegisterFile(const std::filesystem::path& file, std::unordered_set<AssetID>& seen); // the new id it gave, if any

        // Writes the meta of an asset, with its settings as they are, or with the ones given for an asset whose settings
        // are not read yet
        void WriteMeta(const AssetInfo& info) const;
        void WriteMeta(const AssetInfo& info, const nlohmann::json& settings) const;

        // Reads the settings that the scan took from the metas as their importer's type, which needs every asset to be known
        // for the ids they hold. What they lack to stay the same is written into the meta.
        void ReadSettings();

        // The records of the source's sub-assets, made again from its outputs, after the ones of the outputs it had before
        // are taken away
        [[noreturn]] void AbortNotOfType(AssetID id, const TypeInfo& expected) const;

        void RebuildOutputs(const AssetInfo& source, std::span<const ImportedOutput> before);
        void EraseOutputs(AssetID source, std::span<const ImportedOutput> outputs);

        const TypeRegistry& m_types;
        std::filesystem::path m_root;
        mutable std::unordered_map<std::string, FileType> m_fileTypes; // by lowercased extension, of the registry as of m_fileTypesVersion
        mutable uint64_t m_fileTypesVersion = ~0ull;
        uint64_t m_syncedVersion = ~0ull;
        std::span<const EmbeddedFile> m_engineResources;
        std::unordered_set<std::string> m_unimported; // the files that have no importer, by their absolute path

        std::unordered_map<AssetID, Record> m_assets;
        std::unordered_map<std::string, AssetID> m_idsByPath;
        std::unordered_map<std::string, AssetID> m_renamedPaths; // an engine asset's old path to its id
        std::unordered_map<AssetID, AssetID> m_renamedIds; // the id made from an engine asset's old path to its id
        mutable std::unordered_map<AssetID, MissingAsset> m_missing;

        // The settings of the assets the scan found, as written in their metas, until ReadSettings
        std::vector<std::pair<AssetID, nlohmann::json>> m_unreadSettings;

        bool m_scanAgain = false; // what AssetScan::Again says, while the scan goes on

        uint64_t m_version = 0;
    };
}
