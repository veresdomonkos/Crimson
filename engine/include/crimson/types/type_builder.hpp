#pragma once
#include <algorithm>
#include <cassert>
#include <concepts>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <entt/core/hashed_string.hpp>
#include <glm/glm.hpp>

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/asset_manager/field_builder.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    // An importer is a class whose members are its settings, and which reads one source into the outputs it declared
    template <typename T>
    concept NativeImporter = requires(const T& importer, ImportSource& source, ImportOutputs& outputs)
    {
        { importer.Import(source, outputs) } -> std::same_as<bool>;
    };


    // What every kind of registration has: an icon, a colour and fields, which the member's type picks the kind of (the
    // FieldBuilder's, which components, assets and importers all use). The facet builders add what is theirs.
    //
    //   types.Register<LightComponent>("light", "Light").Component()
    //       .Icon("sun")
    //       .Field("intensity", "Intensity", &LightComponent::Intensity, { .Range = std::pair(0.0f, 1000.0f) });
    template <typename T, typename Self>
    class FacetBuilder
    {
    public:
        using Options = FieldOptions<T>;

        // The name of a Lucide icon, one for all of them or by the object's values
        Self& Icon(std::string lucideName)
        {
            m_type.Icon = [lucideName = std::move(lucideName)](const void*) -> std::string_view { return lucideName; };
            return Derived();
        }

        Self& Icon(std::function<std::string_view(const T&)> lucideName)
        {
            // Without an object, which is asking for the type's own icon, there is none to give
            m_type.Icon = [lucideName = std::move(lucideName)](const void* object) { return object ? lucideName(*static_cast<const T*>(object)) : std::string_view(); };
            return Derived();
        }

        // In sRGB, for what shows the type in lists
        Self& Color(glm::vec3 color)
        {
            m_type.Color = color;
            return Derived();
        }

        template <typename V>
        Self& Field(std::string key, std::string label, V T::* member, HintsFor<T, V> hints = {}, Options options = {})
        {
            m_fields.Field(std::move(key), std::move(label), member, std::move(hints), std::move(options));
            Derived().FieldAdded(member);
            return Derived();
        }

        // A field that isn't a member but is reached by a function, as FieldBuilder::FieldAt has it
        template <typename V, typename Access, typename Defaults>
        Self& FieldAt(std::string key, std::string label, Access access, Defaults defaults, HintsFor<T, V> hints = {}, Options options = {})
        {
            m_fields.template FieldAt<V>(std::move(key), std::move(label), std::move(access), std::move(defaults), std::move(hints), std::move(options));
            return Derived();
        }

        // The fields of a member struct, declared with a builder of its own, as fields of this one
        template <typename S, typename Declare>
        Self& In(S T::* member, Declare&& declare)
        {
            m_fields.In(member, std::forward<Declare>(declare));
            return Derived();
        }
    protected:
        explicit FacetBuilder(TypeRegistration& type) : m_type(type), m_fields(type.Fields) {}

        // For a builder whose facet cares what member a field is of
        template <typename V>
        void FieldAdded(V T::*) {}

        TypeRegistration& m_type;
    private:
        Self& Derived() { return static_cast<Self&>(*this); }

        FieldBuilder<T> m_fields;
    };

    // A component, which an entity has
    template <typename T>
    class ComponentBuilder : public FacetBuilder<T, ComponentBuilder<T>>
    {
    public:
        explicit ComponentBuilder(TypeRegistration& type) : FacetBuilder<T, ComponentBuilder<T>>(type)
        {
            ComponentFacet& facet = type.Component.emplace();
            const TypeRegistration* self = &type;

            facet.Has = [](Entity entity) { return entity.HasComponent<T>(); };
            facet.Get = [](Entity entity) -> void* { return entity.TryGetComponent<T>(); };
            facet.Add = [](Entity entity) { entity.AddComponent<T>(); };
            facet.Remove = [](Entity entity) { entity.RemoveComponent<T>(); };
            facet.Peek = [](const entt::registry& registry, entt::entity entity) -> const void* { return registry.try_get<T>(entity); };

            facet.Copy = [](const entt::registry& from, entt::entity source, entt::registry& to, entt::entity target)
            {
                if (const T* component = from.try_get<T>(source))
                    to.emplace_or_replace<T>(target, *component);
            };

            facet.Equal = [self](const entt::registry& a, entt::entity first, const entt::registry& b, entt::entity second)
            {
                const T* x = a.try_get<T>(first);
                const T* y = b.try_get<T>(second);

                if (!x || !y)
                    return !x && !y;

                return std::ranges::all_of(self->Fields, [&](const FieldInfo& field) { return !field.Equal || field.Equal(x, y); });
            };
        }

        // Runs after the editor gives the field a value (AssignField): a pick in the Inspector, an asset dropped on an entity
        // or spawned from. Not when a scene is read or on undo, so the defaults it sets are set once. The field is declared
        // before this.
        template <typename V>
        ComponentBuilder& WhenAssigned(V T::* member, std::function<void(T&, const AssetManager&)> run)
        {
            const auto found = std::ranges::find(m_members, static_cast<const void*>(&((*m_defaults).*member)));
            assert(found != m_members.end() && "The field has to be declared before it can be given a hook");

            this->m_type.Component->Assigned.push_back(AssignedHook{
                .Field = static_cast<size_t>(found - m_members.begin()),
                .Run = [run = std::move(run)](void* component, const AssetManager& assets) { run(*static_cast<T*>(component), assets); } });
            return *this;
        }

        // Its fields are the node's own in scene files, and it can't be added or removed, like the transform
        ComponentBuilder& PartOfNode()
        {
            this->m_type.Component->InlineInFile = true;
            this->m_type.Component->Addable = false;
            return *this;
        }

        // Runs after its fields are set, to keep them consistent, like a spot light's inner cone inside its outer one
        ComponentBuilder& Constrain(std::function<void(T&)> constrain)
        {
            this->m_type.Component->Constrain = [constrain = std::move(constrain)](void* component) { constrain(*static_cast<T*>(component)); };
            return *this;
        }

        // A way to set it up that the editor offers when creating an entity, in the submenu of the same menu name
        ComponentBuilder& Preset(std::string menu, std::string name, std::function<void(T&, const AssetDatabase&)> apply)
        {
            this->m_type.Component->Presets.push_back(ComponentPreset{
                .Menu = std::move(menu),
                .Name = std::move(name),
                .Apply = [apply = std::move(apply)](void* component, const AssetDatabase& assets) { apply(*static_cast<T*>(component), assets); } });
            return *this;
        }
    private:
        friend class FacetBuilder<T, ComponentBuilder<T>>;

        // Each field compares by its member, and is found by it
        template <typename V>
        void FieldAdded(V T::* member)
        {
            this->m_type.Fields.back().Equal = [member](const void* a, const void* b)
            {
                return static_cast<const T*>(a)->*member == static_cast<const T*>(b)->*member;
            };

            m_members.push_back(&((*m_defaults).*member));
        }

        // A component with its defaults and the address of each field's member in it, to find a field by its member
        std::shared_ptr<const T> m_defaults = std::make_shared<const T>();
        std::vector<const void*> m_members;
    };

    // An asset, which is made by an import: of a file that is the asset (with extensions), or by an importer
    template <typename T>
    class AssetBuilder : public FacetBuilder<T, AssetBuilder<T>>
    {
    public:
        AssetBuilder(TypeRegistration& type, std::vector<std::string> extensions) : FacetBuilder<T, AssetBuilder<T>>(type)
        {
            AssetFacet& facet = type.Asset.emplace();
            facet.Extensions = std::move(extensions);
            facet.MakeStore = [] { return std::make_unique<AssetStore<T>>(); };

            // The fields are the registration's by the time it runs
            const TypeRegistration* self = &type;

            facet.Load = [self](const nlohmann::ordered_json& file, const DocumentContext& context, ImportSource& source, ImportOutputs& outputs)
            {
                T asset{};
                if (!documents::ReadFields(self->Fields, file, &asset, context, source.Info().Path))
                    return false;

                if (self->Asset->Check && !self->Asset->Check(&asset, source))
                    return false;

                outputs.Main(std::move(asset));
                return true;
            };
        }

        // Looks at an asset that was read, and refuses it with false, which is logged by the check. It can also change it.
        AssetBuilder& Check(std::function<bool(T&, ImportSource&)> check)
        {
            this->m_type.Asset->Check = [check = std::move(check)](void* asset, ImportSource& source) { return check(*static_cast<T*>(asset), source); };
            return *this;
        }

        // Makes new files of the type: what one starts as, or nothing if it can't be made, which logs why
        AssetBuilder& Creatable(std::function<std::optional<T>(const AssetManager&)> make)
        {
            const TypeRegistration* self = &this->m_type;

            this->m_type.Asset->NewFile = [self, make = std::move(make)](const AssetManager& assets) -> std::optional<std::string>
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
        ImporterBuilder(TypeRegistration& type, std::vector<std::string> extensions) : FacetBuilder<T, ImporterBuilder<T>>(type)
        {
            static_assert(NativeImporter<T>, "An importer needs a 'bool Import(ImportSource&, ImportOutputs&) const'");

            ImporterFacet& facet = type.Importer.emplace();
            facet.Extensions = std::move(extensions);
            facet.MakeStore = [] { return std::make_unique<AssetStore<T>>(); };

            facet.Import = [](const void* settings, ImportSource& source, ImportOutputs& outputs)
            {
                return static_cast<const T*>(settings)->Import(source, outputs);
            };
        }

        // The main asset of an import
        template <typename A>
        ImporterBuilder& Produces()
        {
            this->m_type.Importer->Main = AssetType::Of<A>();
            return *this;
        }

        // A type of asset that an import can make besides the main one, and the settings member that names the asset the model
        // hands out by default for an output of it, which is a field of the settings like any other: what extracting one fills
        // in, and what the Inspector draws as one row per output
        template <typename A>
        ImporterBuilder& SubAssets(std::string id, std::string name, SubAssetRemap<A> T::* member)
        {
            this->m_type.Importer->SubAssets.push_back(SubAssetKind{
                .Type = AssetType::Of<A>(),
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
                .Remap = [member](void* settings, const std::string& output, AssetID asset, const AssetDatabase& assets)
                {
                    (static_cast<T*>(settings)->*member).Assets[output] = assets.As<A>(asset);
                } });

            return this->Field(std::move(id), std::move(name), member);
        }

        // Says that what it makes of the same file and settings changed, which imports every source of it again
        ImporterBuilder& Version(uint32_t version)
        {
            this->m_type.Importer->Version = version;
            return *this;
        }

        // Says which version of the outside tools it keeps the output of, for a change of them to import again
        ImporterBuilder& Tools(std::string_view (*version)())
        {
            this->m_type.Importer->Tools = version;
            return *this;
        }

        // Makes new source files, which start as the text
        ImporterBuilder& Creatable(std::string_view source)
        {
            this->m_type.Importer->NewFile = [text = std::string(source)]() -> std::optional<std::string> { return text; };
            return *this;
        }
    };

    // What Register gives, to say what the type is
    template <typename T>
    class TypeBuilder
    {
    public:
        explicit TypeBuilder(TypeRegistration& type) : m_type(type) {}

        // An entity can have one
        ComponentBuilder<T> Component() { return ComponentBuilder<T>(m_type); }

        // An asset. One that is saved as a file of its own lists the extensions of its files.
        AssetBuilder<T> Asset(std::vector<std::string> extensions = {}) { return AssetBuilder<T>(m_type, std::move(extensions)); }

        // The importer of the files with the extensions. T is its settings.
        ImporterBuilder<T> Importer(std::vector<std::string> extensions) { return ImporterBuilder<T>(m_type, std::move(extensions)); }
    private:
        TypeRegistration& m_type;
    };

    // Describes a component that only exists as data, a call for each field, with the value it starts as. The value's type
    // is what the field is, as for a C++ component, but only the types a RuntimeValue holds.
    //
    //   types.RegisterRuntimeComponent("health", "Health").Field("max", "Max", 100.0f, { .Range = std::pair(1.0f, 1000.0f) });
    class RuntimeComponentBuilder
    {
    public:
        using Options = FieldOptions<RuntimeComponent>;

        template <typename V>
        RuntimeComponentBuilder& Field(std::string key, std::string label, V initial, HintsFor<RuntimeComponent, V> hints = {}, Options options = {})
        {
            if (!m_type)
                return *this;

            const size_t index = m_defaults->size();
            m_defaults->push_back(std::move(initial));

            m_fields->template FieldAt<V>(
                std::move(key), std::move(label),
                [index](auto& component) -> auto& { return std::get<V>(component.Values[index]); },
                [defaults = m_defaults] { return RuntimeComponent{ *defaults }; },
                std::move(hints), std::move(options));

            m_type->Fields.back().Equal = [index](const void* a, const void* b)
            {
                return static_cast<const RuntimeComponent*>(a)->Values[index] == static_cast<const RuntimeComponent*>(b)->Values[index];
            };

            return *this;
        }

        // The registered type, or null if the id was taken
        [[nodiscard]] const TypeRegistration* Type() const { return m_type; }
        explicit operator bool() const { return m_type != nullptr; }
    private:
        friend class TypeRegistry;

        // Nothing if the id was taken, and then no field is added
        explicit RuntimeComponentBuilder(TypeRegistration* type) : m_type(type)
        {
            if (type)
                m_fields.emplace(type->Fields);
        }

        TypeRegistration* m_type;
        std::optional<FieldBuilder<RuntimeComponent>> m_fields;

        // What each field starts as, which a component added gets, and a reset goes back to
        std::shared_ptr<std::vector<RuntimeValue>> m_defaults = std::make_shared<std::vector<RuntimeValue>>();
    };

    template <typename T>
    TypeBuilder<T> TypeRegistry::Register(std::string id, std::string name)
    {
        TypeRegistration* type = Add(AssetType::Of<T>(), std::move(id), std::move(name));
        if (!type)
            return TypeBuilder<T>(Refused());

        // Whatever can be made, copied and compared as a whole can be edited and undone as one
        if constexpr (std::default_initializable<T> && std::copyable<T> && std::equality_comparable<T>)
        {
            type->Value = ValueHooks{
                .Construct = [] { return entt::any(std::in_place_type<T>); },
                .Copy = [](const void* object) { return entt::any(std::in_place_type<T>, *static_cast<const T*>(object)); },
                .Equal = [](const void* a, const void* b) { return *static_cast<const T*>(a) == *static_cast<const T*>(b); },
                .Assign = [](void* to, const void* from) { *static_cast<T*>(to) = *static_cast<const T*>(from); } };
        }

        return TypeBuilder<T>(*type);
    }
}
