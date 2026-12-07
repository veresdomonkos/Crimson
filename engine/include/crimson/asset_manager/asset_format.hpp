#pragma once
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

#include <nlohmann/json.hpp>

#include "crimson/asset_manager/asset_id.hpp"

namespace crimson
{
    class AssetDatabase;
    class ReferenceWalk;
    class ResolvedRefs;

    namespace asset_references
    {
        // Resolve is declared here for ResolvedRefs to befriend, and defined with the rest in asset_references.hpp. Bare
        // needs no database, so formats write with it.
        [[nodiscard]] ResolvedRefs Resolve(const ReferenceWalk& walk, nlohmann::ordered_json& file, const AssetDatabase& assets, std::string_view name);

        // What a format's ToJson writes for a reference, the id alone, for Expand to give the rest. Null for no asset.
        [[nodiscard]] nlohmann::ordered_json Bare(AssetID id);
    }

    // Gets one reference of a file, the type it is expected to be, and where in the file it sits (like a texture's slot,
    // empty if the file has no more than one place for it). Returns whether it changed the reference.
    using RefVisitor = std::function<bool(nlohmann::ordered_json& ref, AssetType expected, std::string_view place)>;

    // The assets a file's references name, found by where each is in the file, with the type each was expected to be. It
    // holds no database: a format reads ids from it and nothing else of the asset system. The JSON must not change
    // between resolving and reading, as that is what the addresses it is keyed by belong to. Only Resolve fills it, so no
    // id of the wrong type gets in.
    class ResolvedRefs
    {
    public:
        // Invalid for a node the walk didn't visit
        [[nodiscard]] AssetID At(const nlohmann::ordered_json& ref) const
        {
            const auto found = m_refs.find(&ref);
            return found != m_refs.end() ? found->second.Id : AssetID{};
        }

        // Invalid too for one that was expected to be another type than T
        template <typename T>
        [[nodiscard]] TypedAssetID<T> At(const nlohmann::ordered_json& ref) const
        {
            const auto found = m_refs.find(&ref);
            return found != m_refs.end() && found->second.Type.Is<T>() ? TypedAssetID<T>(found->second.Id) : TypedAssetID<T>();
        }
    private:
        friend ResolvedRefs asset_references::Resolve(const ReferenceWalk&, nlohmann::ordered_json&, const AssetDatabase&, std::string_view);

        struct Entry
        {
            AssetID Id;
            AssetType Type;
        };

        void Add(const nlohmann::ordered_json& ref, AssetID id, AssetType expected) { m_refs[&ref] = { id, expected }; }

        std::unordered_map<const nlohmann::ordered_json*, Entry> m_refs;
    };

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

        // A type that holds data is its own source, edited and saved. One that doesn't is imported from an outside file
        // using its import settings.
        [[nodiscard]] virtual bool HoldsData() const { return false; }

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
    // Parsing and writing text are the same for every format, so they are ParseData and WriteData, in asset_references.hpp.
    template <typename Data>
    class DataFormat : public AssetFormat, public ReferenceWalk
    {
    public:
        [[nodiscard]] const ReferenceWalk* References() const final { return this; }
        [[nodiscard]] bool HoldsData() const final { return true; }

        // Nothing for data that can't be read, which logs why. A reference to an asset that isn't there keeps its id.
        [[nodiscard]] virtual std::optional<Data> FromJson(const nlohmann::ordered_json& file, const ResolvedRefs& refs, std::string_view name) const = 0;

        [[nodiscard]] virtual nlohmann::ordered_json ToJson(const Data& data) const = 0;
    };
}
