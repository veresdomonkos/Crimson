#pragma once
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "crimson/asset_manager/asset_references.hpp"
#include "crimson/asset_manager/asset_traits.hpp"
#include "crimson/asset_manager/field_info.hpp"
#include "crimson/asset_manager/field_traits.hpp"

namespace crimson
{
    // What every field can have besides its value's own hints, all of it optional
    template <typename T>
    struct FieldOptions
    {
        // Whether it means anything with the owner's other values, like a light's range with a directional one
        std::function<bool(const T&)> VisibleIf;

        // Shown after its row in the Inspector
        std::string Tooltip;
    };

    // Describes the fields of a struct, a call for each one. The member's type picks everything about the field, through
    // FieldTraits, and its hints are the ones that type takes. A member of a type with no FieldTraits doesn't compile.
    // Components declare their fields with it through ComponentBuilder, and the documents of assets through AssetTraits.
    //
    //   builder.Field("intensity", "Intensity", &LightComponent::Intensity, { .Range = std::pair(0.0f, 1000.0f) });
    template <typename T>
    class FieldBuilder
    {
    public:
        // The fields go to the end of the list
        explicit FieldBuilder(std::vector<FieldInfo>& fields) : m_fields(fields) {}

        template <typename V>
        FieldBuilder& Field(std::string key, std::string label, V T::* member, HintsFor<T, V> hints = {}, FieldOptions<T> options = {})
        {
            FieldInfo info = Describe<V>(
                std::move(key), std::move(label),
                [member](auto& owner) -> auto& { return owner.*member; },
                [] { return T{}; },
                hints, std::move(options));

            DescribeDrop(info, member, hints);

            m_fields.push_back(std::move(info));
            return *this;
        }

        // A field whose value isn't a member but is reached by a function, which takes the struct, const or not, and gives
        // the value. The defaults are the struct a reset goes back to, made when it is drawn.
        template <typename V, typename Access, typename Defaults>
        FieldBuilder& FieldAt(std::string key, std::string label, Access access, Defaults defaults, HintsFor<T, V> hints = {}, FieldOptions<T> options = {})
        {
            m_fields.push_back(Describe<V>(std::move(key), std::move(label), std::move(access), std::move(defaults), hints, std::move(options)));
            return *this;
        }

        // The fields of a member struct, declared with a builder of its own, as fields of this one. Their keys are still
        // the ones they are given, and a dot in one is how files nest it, like "environment.ambient".
        template <typename S, typename Declare>
        FieldBuilder& In(S T::* member, Declare&& declare)
        {
            std::vector<FieldInfo> inner;
            FieldBuilder<S> builder(inner);
            declare(builder);

            const auto within = [member](const void* owner) -> const void* { return &(static_cast<const T*>(owner)->*member); };
            const auto withinMutable = [member](void* owner) -> void* { return &(static_cast<T*>(owner)->*member); };

            for (FieldInfo& info : inner)
            {
                if (info.Visible)
                    info.Visible = [visible = std::move(info.Visible), within](const void* owner) { return visible(within(owner)); };

                info.Read = [read = std::move(info.Read), withinMutable](const nlohmann::ordered_json& j, void* owner, const FieldReadContext& context) { return read(j, withinMutable(owner), context); };
                info.Write = [write = std::move(info.Write), within](const void* owner, const DocumentContext& context) { return write(within(owner), context); };
                info.ForEachReference = [each = std::move(info.ForEachReference), within](const void* owner, const DocumentContext& context, const std::function<void(AssetID)>& visit) { each(within(owner), context, visit); };
                info.Draw = [draw = std::move(info.Draw), withinMutable](void* owner, const FieldWidgets& widgets) { return draw(withinMutable(owner), widgets); };

                if (info.Drop)
                    info.Drop->Assign = [assign = std::move(info.Drop->Assign), withinMutable](void* owner, AssetID asset, const AssetManager& assets) { return assign(withinMutable(owner), asset, assets); };

                m_fields.push_back(std::move(info));
            }

            return *this;
        }
    private:
        template <typename V, typename Access, typename Defaults>
        static FieldInfo Describe(std::string key, std::string label, Access access, Defaults defaults, HintsFor<T, V> hints, FieldOptions<T> options)
        {
            FieldInfo info;
            info.Key = std::move(key);
            info.Label = label;
            info.Tooltip = std::move(options.Tooltip);

            if (options.VisibleIf)
                info.Visible = [visible = std::move(options.VisibleIf)](const void* owner) { return visible(*static_cast<const T*>(owner)); };

            info.Read = [access](const nlohmann::ordered_json& j, void* owner, const FieldReadContext& context)
            {
                return FieldTraits<V>::Read(j, access(*static_cast<T*>(owner)), context);
            };

            info.Write = [access](const void* owner, const DocumentContext& context)
            {
                return FieldTraits<V>::Write(access(*static_cast<const T*>(owner)), context);
            };

            info.WalkReferences = [](nlohmann::ordered_json& value, const DocumentContext& context, const RefVisitor& visit)
            {
                return FieldTraits<V>::WalkReferences(value, context, visit, std::string_view());
            };

            info.FillIds = [](nlohmann::ordered_json& value) { return FieldTraits<V>::FillIds(value); };

            info.ForEachReference = [access](const void* owner, const DocumentContext& context, const std::function<void(AssetID)>& visit)
            {
                FieldTraits<V>::ForEachReference(access(*static_cast<const T*>(owner)), context, visit);
            };

            // The reset value is the member of a struct made with its defaults, which only a field that is drawn needs, so
            // a value doesn't have to be copyable
            info.Draw = [access, defaults = std::move(defaults), label = std::move(label), hints = std::move(hints)](void* owner, const FieldWidgets& widgets)
            {
                T& object = *static_cast<T*>(owner);
                const T reset = defaults();
                return FieldTraits<V>::template Draw<T>(label, access(object), hints, object, access(reset), widgets);
            };

            return info;
        }

        // What dropping an asset on the field does, for the fields that hold one or a list of them: an overload for each
        // of those member types, and none for any other
        template <typename A>
        static void DescribeDrop(FieldInfo& info, TypedAssetID<A> T::* member, const AssetHints& hints)
        {
            info.Drop = AssetDrop{
                .Type = AssetType::Of<A>(),
                .SpawnsFrom = hints.SpawnsFrom,
                .DropTarget = hints.DropTarget,
                .Assign = [member](void* owner, AssetID asset, const AssetManager& assets)
                {
                    static_cast<T*>(owner)->*member = DatabaseOf(assets).template As<A>(asset);
                    return true;
                } };
        }

        template <typename A>
        static void DescribeDrop(FieldInfo& info, std::vector<TypedAssetID<A>> T::* member, const ListHints<T, AssetHints, TypedAssetID<A>>& hints)
        {
            info.Drop = AssetDrop{
                .Type = AssetType::Of<A>(),
                .SpawnsFrom = hints.Element.SpawnsFrom,
                .DropTarget = hints.Element.DropTarget,
                .Assign = [member, entries = hints.Entries](void* owner, AssetID asset, const AssetManager& assets)
                {
                    T& object = *static_cast<T*>(owner);
                    std::vector<TypedAssetID<A>>& ids = object.*member;

                    // A list without entries has nowhere to put it, like a mesh renderer without its mesh's slots. The ones a
                    // list has entries for are made, as the first may be the only one chosen.
                    const size_t count = entries ? entries(object, assets).size() : ids.size();
                    if (count == 0)
                        return false;

                    if (ids.size() < count)
                        ids.resize(count);

                    ids.front() = DatabaseOf(assets).template As<A>(asset);
                    return true;
                } };
        }

        template <typename M, typename H>
        static void DescribeDrop(FieldInfo&, M T::*, const H&) {}

        std::vector<FieldInfo>& m_fields;
    };

    // Reading and writing the documents of the asset kinds as the kind's own struct, over the fields it says it has
    namespace documents
    {
        // What the kind says its document has
        template <typename T>
        [[nodiscard]] std::vector<FieldInfo> FieldsOf()
        {
            std::vector<FieldInfo> fields;
            FieldBuilder<typename AssetTraits<T>::Document> builder(fields);
            AssetTraits<T>::Fields(builder);
            return fields;
        }

        // Nothing if the document can't be read, which is logged under the name. A key that isn't there has the document's
        // default, and a reference to an asset that isn't there keeps its id.
        template <typename T>
        [[nodiscard]] std::optional<typename AssetTraits<T>::Document> Read(const nlohmann::ordered_json& file, const DocumentContext& context, std::string_view name)
        {
            using Document = typename AssetTraits<T>::Document;

            const std::vector<FieldInfo> fields = FieldsOf<T>();

            Document document{};
            if (!ReadFields(fields, file, &document, context, name))
                return std::nullopt;

            return std::optional<Document>(std::move(document));
        }

        template <typename T>
        [[nodiscard]] std::optional<typename AssetTraits<T>::Document> Read(std::string_view text, const DocumentContext& context, std::string_view name)
        {
            const std::optional<nlohmann::ordered_json> file = ReadJsonObject(text, name);
            return file ? Read<T>(*file, context, name) : std::nullopt;
        }

        template <typename T>
        [[nodiscard]] nlohmann::ordered_json ToJson(const typename AssetTraits<T>::Document& document, const DocumentContext& context)
        {
            return WriteFields(FieldsOf<T>(), &document, context);
        }

        // Each reference with both its id and its path, so they survive either changing
        template <typename T>
        [[nodiscard]] std::string Write(const typename AssetTraits<T>::Document& document, const DocumentContext& context)
        {
            return Dump(ToJson<T>(document, context));
        }
    }
}
