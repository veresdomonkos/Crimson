#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <entt/core/any.hpp>
#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/asset_references.hpp"
#include "crimson/asset_manager/asset_store.hpp"
#include "crimson/asset_manager/field_info.hpp"
#include "crimson/asset_manager/import_source.hpp"
#include "crimson/scene/component_types.hpp"
#include "crimson/scene/entity.hpp"

namespace crimson
{
    class AssetManager;

    template <typename T>
    class TypeBuilder;

    class RuntimeComponentBuilder;

    // What only a component has: how an entity gets, adds and removes one, and how two are compared and copied
    struct ComponentFacet
    {
        bool Addable = true;       // through the editor's Add Component, which a transform isn't as every entity has one
        bool InlineInFile = false; // its fields are the node's own in scene files, like the transform's

        std::function<bool(Entity)> Has;
        std::function<void*(Entity)> Get; // null if the entity doesn't have it
        std::function<void(Entity)> Add;  // with its fields' defaults
        std::function<void(Entity)> Remove;

        // The same as Get for registries that can't be changed, like a scene being written
        std::function<const void*(const entt::registry& registry, entt::entity entity)> Peek;

        // Copies the component the first entity has onto the second, which gets it or has its own replaced. Nothing if the
        // first doesn't have it.
        std::function<void(const entt::registry& from, entt::entity source, entt::registry& to, entt::entity target)> Copy;

        // Whether the two entities have the same component, by each field. Both not having one is the same.
        std::function<bool(const entt::registry& a, entt::entity first, const entt::registry& b, entt::entity second)> Equal;

        // Runs after its fields are set, to keep them consistent, like a spot light's inner cone inside its outer one
        std::function<void(void* component)> Constrain;

        // Run by AssignField, after a field of the hook's got a value
        std::vector<AssignedHook> Assigned;

        std::vector<ComponentPreset> Presets;
    };

    // What a value of the type can do as a whole, which a type that can be copied and compared has. The edit history and
    // the import settings are kept this way.
    struct ValueHooks
    {
        std::function<entt::any()> Construct; // with its fields' defaults
        std::function<entt::any(const void* object)> Copy;
        std::function<bool(const void* a, const void* b)> Equal;
        std::function<void(void* to, const void* from)> Assign;
    };

    // What an asset type has: the file it is read from when that is the asset itself, and how it is stored
    struct AssetFacet
    {
        // Only a data asset, one saved whole in a file of its own, lists them. An imported one is read from the files of its importer.
        std::vector<std::string> Extensions;

        std::function<std::unique_ptr<IAssetStore>()> MakeStore;

        // For a data asset: reads the file through the type's fields and hands over the asset
        std::function<bool(const nlohmann::ordered_json& file, const DocumentContext& context, ImportSource& source, ImportOutputs& outputs)> Load;

        // Runs on an asset that was read, and says false for one that can't be used, which fails the import. It can log, and change it.
        std::function<bool(void* asset, ImportSource& source)> Check;

        // The text of a new file, for a type that can be created
        std::function<std::optional<std::string>(const AssetManager& assets)> NewFile;

        [[nodiscard]] bool IsData() const { return !Extensions.empty(); }
    };

    // A type of asset that an import can make besides its main one, and the settings field that names, by output, the asset
    // used in place of one
    struct SubAssetKind
    {
        AssetType Type;

        // The key of the settings field the rows are in
        std::string Field;

        // The outputs the settings, as the meta has them, hand out something else for, by the ids written there, which are
        // empty for none. Nothing is looked up, as the database reads them before it knows the assets.
        std::function<std::vector<std::pair<std::string, AssetID>>(const nlohmann::json& settings)> Remapped;

        // Sets the output of that name to hand out the asset, in the settings
        std::function<void(void* settings, const std::string& name, AssetID asset, const AssetDatabase& assets)> Remap;
    };

    // What an importer has: the files it reads, and what it makes of them. Its fields are the import settings.
    struct ImporterFacet
    {
        std::vector<std::string> Extensions;
        AssetType Main;
        std::vector<SubAssetKind> SubAssets;

        // Changes when what it makes of the same file and settings does, which imports every source of it again
        uint32_t Version = 1;

        // The version of the outside tools whose output the import keeps, which a cached result and the stamp depend on,
        // like Version. Null: it has none.
        std::string_view (*Tools)() = nullptr;

        std::function<bool(const void* settings, ImportSource& source, ImportOutputs& outputs)> Import;

        // The text of a new source file, for an importer whose files can be created
        std::function<std::optional<std::string>()> NewFile;

        // Keeps the settings of each source it imported
        std::function<std::unique_ptr<IAssetStore>()> MakeStore;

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
        [[nodiscard]] const SubAssetKind* SubAssetOf(AssetType type) const
        {
            const auto found = std::ranges::find(SubAssets, type, &SubAssetKind::Type);
            return found != SubAssets.end() ? &*found : nullptr;
        }
    };

    // Everything about one type, written once: components, assets and importers are all described this way, and the editor
    // draws any of them from it
    struct TypeRegistration
    {
        AssetType Key;
        std::string Id;   // in files, never to change once something was saved with it
        std::string Name; // in the editor

        // Taken back (Unregister), which leaves it where it is for what points to it, but nothing finds it anymore
        bool Retired = false;

        // The Lucide name of its icon, which can depend on its values. Null for none.
        std::function<std::string_view(const void* object)> Icon;
        std::optional<glm::vec3> Color; // in sRGB

        std::vector<FieldInfo> Fields;
        std::optional<ValueHooks> Value;

        std::optional<ComponentFacet> Component;
        std::optional<AssetFacet> Asset;
        std::optional<ImporterFacet> Importer;

        // Its index in Fields, if it has one with that key
        [[nodiscard]] std::optional<size_t> FindField(std::string_view key) const;
    };

    // The types of one project, which scene files, the asset manager and the editor know. Native ones are registered when
    // the project is opened, and others, like a script's, can be later. It outlives everything that uses it.
    class TypeRegistry
    {
    public:
        TypeRegistry() = default;

        TypeRegistry(const TypeRegistry&) = delete;

        // Only so a registry can be returned from where it is made: what is registered stays where it is, as a deque keeps
        // its elements when it is moved, which what refers to them relies on
        TypeRegistry(TypeRegistry&&) = default;
        TypeRegistry& operator=(TypeRegistry&&) = delete;

        // A C++ type, whose facets and fields are added through the builder it gives. Defined in type_builder.hpp. An id or a
        // key that is taken is logged, and then what is added goes nowhere.
        template <typename T>
        TypeBuilder<T> Register(std::string id, std::string name);

        // A component that only exists as data. Its values are kept by the scene. The builder is of no type if the id is
        // taken, and then adds nothing.
        RuntimeComponentBuilder RegisterRuntimeComponent(std::string id, std::string name);

        [[nodiscard]] const TypeRegistration* Find(AssetType type) const;
        [[nodiscard]] const TypeRegistration* Find(std::string_view id) const;

        template <typename T>
        [[nodiscard]] const TypeRegistration* Find() const { return Find(AssetType::Of<T>()); }

        // What the type is called, or "Unknown" for one that isn't registered
        [[nodiscard]] std::string_view NameOf(AssetType type) const;

        // Takes a type back, as when a script that registered it is reloaded. Everything that looks types up goes by what is
        // registered when it does, and notices by Version. Returns whether there was such a type.
        bool Unregister(AssetType type);

        // Changes when a type is registered or taken back, for what keeps something worked out from the types. A type's facets
        // and fields are added by the builder right after, so look at them when the registry is used, not when this changed.
        [[nodiscard]] uint64_t Version() const { return m_version; }

        // In the order they were registered, which is the order an entity's components are saved and shown in, with the ones
        // that were taken back
        [[nodiscard]] const std::deque<TypeRegistration>& Types() const { return m_types; }

        [[nodiscard]] auto Components() const { return m_types | std::views::filter([](const TypeRegistration& type) { return !type.Retired && type.Component.has_value(); }); }
        [[nodiscard]] auto AssetTypes() const { return m_types | std::views::filter([](const TypeRegistration& type) { return !type.Retired && type.Asset.has_value(); }); }
        [[nodiscard]] auto Importers() const { return m_types | std::views::filter([](const TypeRegistration& type) { return !type.Retired && type.Importer.has_value(); }); }

        // What a node of a scene file has for itself, which a component's id can't be: its id, name, active, instance
        // and children, and the fields of the components that are inline
        [[nodiscard]] bool IsNodeKey(std::string_view key) const;
    private:
        // Nothing if the key or the id is taken, or the id is a node key
        TypeRegistration* Add(AssetType key, std::string id, std::string name);

        // Where what is given to a refused registration goes
        TypeRegistration& Refused();

        std::deque<TypeRegistration> m_types; // a deque, for the types to stay where they are as more are added
        std::deque<TypeRegistration> m_refused;
        std::unordered_map<AssetType, TypeRegistration*> m_byKey;
        uint64_t m_version = 0;

        template <typename T>
        friend class TypeBuilder;
        friend class RuntimeComponentBuilder;
    };

    // The engine's own types: the asset kinds and their importers, and the components
    void RegisterNativeTypes(TypeRegistry& registry);
}
