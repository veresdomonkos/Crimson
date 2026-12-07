#pragma once
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/asset_manager/asset_references.hpp"

namespace crimson
{
    // Where a format's references are, written only here, for reading, updating after a move and filling guids
    class ReferenceWalk
    {
    public:
        virtual ~ReferenceWalk() = default;

        // Visits each reference of the file with the type it is expected to be and where it is. Returns whether any visit did.
        virtual bool Walk(nlohmann::ordered_json& file, const RefVisitor& visit) const = 0;

        // The text of the file, for when it is written back. Two spaces of indent, and a line feed at the end.
        [[nodiscard]] virtual std::string Dump(const nlohmann::ordered_json& file) const;

        // Gives the file the ids it needs besides its references to stay the same across loads (a scene's entity ids).
        // Returns whether it changed anything.
        virtual bool FillIds(nlohmann::ordered_json& /*file*/) const { return false; }
    };

    // What the files of a type of asset are: their extensions, the import settings a new asset starts with, and what a
    // new file holds. A type that has references has a walk of them. It knows nothing of the asset system and never
    // loads anything: turning references into ids and back is done around it, by the facade.
    class AssetFormat
    {
    public:
        virtual ~AssetFormat() = default;

        [[nodiscard]] virtual std::span<const std::string_view> Extensions() const = 0;
        [[nodiscard]] virtual nlohmann::json DefaultSettings() const = 0;

        // The path of the asset a new file is made from, such as a template scene, or empty if it needs none. The format
        // doesn't read it, as it knows no sources: the one that makes the file does, resolves its references over the
        // walk, and passes both to NewFile.
        [[nodiscard]] virtual std::string_view NewFileTemplate() const { return {}; }

        // The contents of a new file of this type, made from the template's JSON and its resolved references (null and
        // none if there is no template). A reference may be written bare or as only a path, as the one that makes the
        // file completes it. Nothing means the type can't be created.
        [[nodiscard]] virtual std::optional<std::string> NewFile(const nlohmann::ordered_json& /*templateFile*/, const ResolvedRefs& /*refs*/) const { return std::nullopt; }

        // Null for files that name no assets
        [[nodiscard]] virtual const ReferenceWalk* References() const { return nullptr; }
    };

    // The JSON object the text holds. Nothing if it isn't one, which is logged under the name.
    [[nodiscard]] std::optional<nlohmann::ordered_json> ReadJsonObject(std::string_view text, std::string_view name);

    // A format of files that hold data, such as MaterialData. It only says what the JSON holds: FromJson reads ids from
    // the references that were resolved before, and ToJson writes each reference as a bare id (asset_references::Bare).
    // Parsing and writing text are the same for every format, so they are ParseData and WriteData below.
    template <typename Data>
    class DataFormat : public AssetFormat, public ReferenceWalk
    {
    public:
        [[nodiscard]] const ReferenceWalk* References() const final { return this; }

        // Nothing for data that can't be read, which logs why. A reference to an asset that isn't there keeps its id.
        [[nodiscard]] virtual std::optional<Data> FromJson(const nlohmann::ordered_json& file, const ResolvedRefs& refs, std::string_view name) const = 0;

        [[nodiscard]] virtual nlohmann::ordered_json ToJson(const Data& data) const = 0;
    };

    namespace asset_references
    {
        // What the text says as data, with its references resolved against the assets first. Missing references leave
        // their fields empty, and only a file that can't be read gives nothing. The name is what errors report.
        template <typename Data>
        [[nodiscard]] std::optional<Data> ParseData(const DataFormat<Data>& format, std::string_view text, const AssetDatabase& assets, std::string_view name)
        {
            std::optional<nlohmann::ordered_json> file = ReadJsonObject(text, name);
            if (!file)
                return std::nullopt;

            const ResolvedRefs refs = Resolve(format, *file, assets, name);
            return format.FromJson(*file, refs, name);
        }

        // The text of the data, its references written with both id and path, so they survive either changing
        template <typename Data>
        [[nodiscard]] std::string WriteData(const DataFormat<Data>& format, const Data& data, const AssetDatabase& assets)
        {
            nlohmann::ordered_json file = format.ToJson(data);
            Expand(format, file, assets);
            return format.Dump(file);
        }
    }
}
