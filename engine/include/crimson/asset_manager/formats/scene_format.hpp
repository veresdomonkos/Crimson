#pragma once
#include "crimson/asset_manager/asset_format.hpp"
#include "crimson/asset_manager/scene_data.hpp"
#include "crimson/scene/component_registry.hpp"

namespace crimson
{
    // .scene files: JSON with the entities nested the way the hierarchy is. Which fields of a component are references
    // is the component registry's to say, so the walk and the values it reads and writes go through it.
    class SceneFormat final : public DataFormat<SceneData>
    {
    public:
        explicit SceneFormat(const ComponentRegistry& components) : m_components(components) {}

        std::span<const std::string_view> Extensions() const override;
        nlohmann::json DefaultSettings() const override { return nlohmann::json::object(); }

        // A copy of the engine's template scene, with ids of its own
        std::string_view NewFileTemplate() const override;
        std::optional<std::string> NewFile(const nlohmann::ordered_json& templateFile, const ResolvedRefs& refs) const override;

        // The asset fields of the components that are registered (those of the others can't be told from other values),
        // and every entity's instance, in the children too
        bool Walk(nlohmann::ordered_json& file, const RefVisitor& visit) const override;

        // Like a dump with two spaces, except for lists of numbers staying on one line, for vectors to read as vectors
        std::string Dump(const nlohmann::ordered_json& file) const override;

        // Every entity needs an id, and this gives the ones that lack it, first among their keys as ToJson has it
        bool FillIds(nlohmann::ordered_json& file) const override;

        // Invalid JSON, a newer version or a wrongly typed field give nothing, for a broken file not to be saved over.
        // A reference to an asset that isn't there keeps its id, and is written back as it was.
        std::optional<SceneData> FromJson(const nlohmann::ordered_json& file, const ResolvedRefs& refs, std::string_view name) const override;
        nlohmann::ordered_json ToJson(const SceneData& data) const override;
    private:
        const ComponentRegistry& m_components;
    };
}
