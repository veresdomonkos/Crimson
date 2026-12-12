#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <nlohmann/json.hpp>

#include "crimson/asset_manager/asset_types.hpp"
#include "crimson/core/embedded_resource.hpp"

namespace crimson
{
    // A reference to an asset that isn't there, with what it was written as, for a save to write it back the same way
    struct MissingAssetRef
    {
        std::string Path;
        bool PathOnly = false; // written by hand without a guid, so its id was made up from the path
        AssetType Type; // what it was read as, so it keeps a typed id while its asset is away
    };

    // What a scan found out, for the caller to act on
    struct AssetScan
    {
        std::vector<AssetID> Gone; // their files are gone, but they are still known until they are removed
        std::unordered_map<std::string, AssetID> Moved; // the old path of each asset whose file moved, to its id
        std::vector<AssetID> Added; // assets this scan gave a new id, as their file or its meta is new
    };

    // Knows which assets exist, where they are and what type they are, and does the file operations on them. It knows no
    // formats and loads nothing: a file type, which an extension maps to, is told to it by whoever registers the type.
    //
    // Asset paths are relative to the folder, with forward slashes. The engine's own shaders, materials and scenes are
    // always known too, read-only, under "engine/", and none of the file operations work on them. An invalid id gives
    // nothing without logging, so a component's empty asset slot needs no check.
    class AssetDatabase
    {
    public:
        explicit AssetDatabase(std::filesystem::path root);

        // Makes the files with these extensions assets of the type, with the settings a new one starts with. Refused, with an
        // error in the log and none of the extensions added, when one of them is a file type already.
        bool AddFileType(AssetType type, std::span<const std::string_view> extensions, nlohmann::json defaultSettings);

        // Makes the engine's own files of the registered file types known
        void AddEngineResources();

        // Looks at the folder: new files become assets, and files moved along with their meta keep their id. It removes
        // nothing, as what uses an asset whose file is gone has to be read first. Remove forgets those.
        AssetScan Scan();

        // Forgets the assets, which stay known as missing references, to work again if their files are back
        void Remove(std::span<const AssetID> ids);

        // What exists. None of these load anything.
        [[nodiscard]] const AssetInfo* GetInfo(AssetID id) const;
        [[nodiscard]] AssetID FindId(std::string_view path) const; // an engine asset's old path finds it under its new one

        // The id an engine asset that was renamed has now, for one that was saved with its old id. Any other id stays.
        [[nodiscard]] AssetID Redirect(AssetID id) const;
        [[nodiscard]] std::vector<const AssetInfo*> List(AssetType type) const; // sorted by path
        [[nodiscard]] std::vector<const AssetInfo*> ListAll() const; // sorted by path
        [[nodiscard]] const std::filesystem::path& GetRoot() const { return m_root; }
        [[nodiscard]] std::filesystem::path GetFilePath(AssetID id) const; // empty for an engine asset

        // The executable's copy of an engine asset's file, and null for any other, or if there is no such asset
        [[nodiscard]] const EmbeddedFile* GetEmbedded(AssetID id) const;

        // An engine asset's old path to its id, for the files that still name it
        [[nodiscard]] const std::unordered_map<std::string, AssetID>& RenamedEnginePaths() const { return m_renamedPaths; }

        // Changes when assets are added, removed or renamed. For whatever keeps something worked out from the assets.
        [[nodiscard]] uint64_t Version() const { return m_version; }

        // A reference that was read while its asset wasn't there keeps its id, for it to be saved and work again once the
        // file is back. Reading a reference is only a read of the project, so remembering one counts as const.
        [[nodiscard]] bool IsMissing(AssetID id) const { return id && !GetInfo(id); }
        [[nodiscard]] const MissingAssetRef* GetMissing(AssetID id) const; // null unless IsMissing
        bool RememberMissing(AssetID id, MissingAssetRef ref) const; // whether it is new, for a warning only the first time

        // The id with its type, or an empty one if there is no such asset or it is of another type. A missing one has the
        // type it was read as, so a material can keep a texture that isn't there, and save it.
        template <typename T>
        [[nodiscard]] TypedAssetID<T> As(AssetID id) const
        {
            if (const AssetInfo* info = GetInfo(id))
                return info->Type.Is<T>() ? TypedAssetID<T>(id) : TypedAssetID<T>();

            const MissingAssetRef* missing = GetMissing(id);
            return missing && missing->Type.Is<T>() ? TypedAssetID<T>(id) : TypedAssetID<T>();
        }

        template <typename T>
        [[nodiscard]] TypedAssetID<T> Find(std::string_view path) const { return As<T>(FindId(path)); }

        // The file operations. These report failures in the log, and leave the references to the asset to the caller.

        // Whether a file of the type can be made at the path. Logs if not.
        [[nodiscard]] bool CanCreate(std::string_view path, AssetType type) const;

        // Writes the file with its meta and makes the asset for it. Project assets can't go under "engine/".
        AssetID CreateFile(std::string_view path, AssetType type, std::string_view contents);

        // Moves the file with its meta, and keeps its extension, as that decides what it is
        bool Rename(AssetID id, std::string_view newPath);

        // Removes the file and its meta, but the asset stays known until Remove
        bool DeleteFile(AssetID id);

        bool WriteFile(AssetID id, std::string_view contents);

        // Stores the settings in the asset's meta file
        bool SetSettings(AssetID id, nlohmann::json settings);

        // Stores the files an import of the asset made in its meta file. What exists doesn't change, so Version() doesn't either.
        bool SetCompanions(AssetID id, std::vector<AssetCompanion> companions);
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
            AssetType Type;
            nlohmann::json DefaultSettings;
        };

        void ScanFolder(std::unordered_set<AssetID>& seen, std::vector<AssetID>& added);
        AssetID RegisterFile(const std::filesystem::path& file, std::unordered_set<AssetID>& seen); // the new id it gave, if any
        void WriteMeta(const AssetInfo& info) const;

        std::filesystem::path m_root;
        std::unordered_map<std::string, FileType> m_fileTypes; // by lowercased extension

        std::unordered_map<AssetID, Record> m_assets;
        std::unordered_map<std::string, AssetID> m_idsByPath;
        std::unordered_map<std::string, AssetID> m_renamedPaths; // an engine asset's old path to its id
        std::unordered_map<AssetID, AssetID> m_renamedIds; // the id made from an engine asset's old path to its id
        mutable std::unordered_map<AssetID, MissingAssetRef> m_missing;

        uint64_t m_version = 0;
    };
}
