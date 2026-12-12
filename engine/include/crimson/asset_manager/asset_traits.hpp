#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/asset_types.hpp"
#include "crimson/asset_manager/import_cache.hpp"
#include "crimson/core/embedded_resource.hpp"

namespace crimson
{
    class AssetManager;
    struct Texture;

    template <typename T>
    class FieldBuilder;

    // Where an asset's document is kept
    enum class DocumentFile
    {
        Meta, // in the "settings" of its .meta file, for a kind that is imported from an outside file, like an image
        Asset // the file itself, for a kind whose file is the document, like a material
    };

    // What an import can make of a file besides the asset. Temporary, with CompanionFile: it carries over what companions
    // do today until their own redesign.
    struct CompanionContents
    {
        std::string Text; // what the file holds
        std::vector<TypedAssetID<Texture>> LinearTextures; // the textures it uses that hold values, as a normal map does, which need sRGB off
    };

    // A file an import can make besides the asset, such as a material for each one an .mtl names. What its contents need
    // applies only if it is made.
    struct CompanionFile
    {
        std::string Name; // what the source calls it, which tells it from the others and is recorded with the asset
        AssetType Type;
        std::string Path; // where it goes, relative to the asset folder
        std::function<CompanionContents()> Make;
    };

    // What an import reads its inputs through. Every file read becomes a dependency of the asset, so a change to it imports
    // the asset again, and a file that wasn't there when it was read counts too, as creating it changes the result.
    class ImportSource
    {
    public:
        // The cache is where this import's results are kept, chosen by where the asset comes from. The file is empty for
        // an engine resource, which is read from the executable.
        ImportSource(const AssetInfo& info, std::filesystem::path file, const EmbeddedFile* embedded, ImportCache& cache);

        [[nodiscard]] const AssetInfo& Info() const { return m_info; }
        [[nodiscard]] const std::filesystem::path& File() const { return m_file; }

        // The asset's own file, or the engine resource. Logs when it fails.
        [[nodiscard]] std::optional<std::string> Read() const;

        // Another file, which is nothing if it isn't there, without a log as that can be as it should
        [[nodiscard]] std::optional<std::string> Read(const std::filesystem::path& file);

        // What an import stored before for the key, if every file it read is still as it was. A hit counts as having read
        // those files.
        [[nodiscard]] std::optional<ImportCacheHit> FindCached(std::string_view kind, uint64_t key);
        void StoreCached(std::string_view kind, uint64_t key, std::span<const ImportDependency> dependencies, std::string_view bytes);

        // The other files the import read, each once, for the manager to watch
        [[nodiscard]] std::vector<std::filesystem::path> TakeFiles() { return std::move(m_files); }
    private:
        void AddFile(const std::filesystem::path& file);

        const AssetInfo& m_info;
        std::filesystem::path m_file;
        const EmbeddedFile* m_embedded;
        ImportCache& m_cache;
        std::vector<std::filesystem::path> m_files;
    };

    // Everything the engine knows about one kind of asset, written once as a specialization, which a kind's header has:
    //
    //   Name        what its files are called, in metas and in lists
    //   Extensions  the file types it takes
    //   Document    the plain struct that is saved: an image's import settings, or a material itself
    //   Stored      where the document is kept
    //   Fields      what the document has, for saving, loading, walking its references and the Inspector
    //   Import      makes the asset from its document, reading what else it needs through the source. Errors go to the log
    //               and give nothing.
    //   DocumentOf  the document of an asset, for saving it
    //   Companions  the files an import can make besides the asset, which load what they need. Temporary: today's behavior until companions are
    //               redesigned.
    //
    // There is no definition for other types, so a type that isn't one of the engine's kinds can't be an asset.
    template <typename T>
    struct AssetTraits;
}
