#pragma once
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

#include "crimson/asset_manager/asset_database.hpp"
#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/asset_references.hpp"
#include "crimson/asset_manager/field_info.hpp"
#include "crimson/core/color.hpp"
#include "crimson/core/enum_names.hpp"
#include "crimson/core/log.hpp"
#include "crimson/scene/entity_id.hpp"

namespace crimson
{
    // The hints a field's value type takes, which are the value's own, so hints for another type don't compile. A field
    // of a type with nothing to hint takes NoHints, which an empty { } is.
    struct NoHints {};

    // For a number: what it can be, and how fast it changes when dragged
    struct NumberHints
    {
        std::optional<std::pair<float, float>> Range;
        float Speed = 0.01f;
    };

    // For a vector, the same, and whether the Inspector offers to change it along all axes together, like a scale
    struct Vec3Hints
    {
        std::optional<std::pair<float, float>> Range;
        float Speed = 0.01f;
        bool Uniform = false;
    };

    // For an asset: dropping such an asset in the Scene view makes an entity with this component (SpawnsFrom), or sets it
    // on the entity under the mouse (DropTarget, the first entry of a list)
    struct AssetHints
    {
        bool SpawnsFrom = false;
        bool DropTarget = false;

        // Whether the field offers to empty itself. Off for one that is no good empty, like a material's shader.
        bool Resettable = true;
    };

    // One entry of a list in the Inspector
    template <typename V>
    struct ListEntry
    {
        std::string Label;
        V Empty{}; // what the entry uses while it is empty, shown in its place
    };

    class AssetManager;

    // For a list of values of one type, whichever it is: the hints of its entries, and what its entries are. Entries is for
    // a list whose entries follow another of its owner's values, like a mesh's slots: one entry per item, and an edit sizes
    // the list to them. When it isn't set, a list has one entry per element, named "<Label> <index>".
    template <typename T, typename H, typename V>
    struct ListHints
    {
        H Element;
        std::function<std::vector<ListEntry<V>>(const T& owner, const AssetManager& assets)> Entries;
    };

    // What a value type of a field is described by: how it reads and writes JSON, the references it holds and how it is
    // drawn. Written out as a specialization for each type, with the same members:
    //
    //   using Hints               the hints a field of this type takes
    //   Read                      into the value, which is made with its default. Throws on a wrong JSON type, which fails
    //                             the file, and returns false for one to leave out (an unknown enum key).
    //   Write                     nothing for a value that is left out of a file
    //   WalkReferences, FillIds   on the value's JSON, as FieldInfo has them
    //   ForEachReference          the assets the value refers to
    //   RetargetReferences        points them at other assets, for a value held in memory, and says whether any changed
    //   RetargetEntities          points the entity ids it holds at other entities, an unset id for none, and says whether
    //                             any changed
    //   Draw                      as the widgets it needs, and whether it changed. The owner is for what a list's entries
    //                             follow, and the reset value is what the value goes back to.
    //
    // There is no definition for other types, so a field of a type that isn't described doesn't compile.
    template <typename V>
    struct FieldTraits;

    // The hints of a field of type V in a struct of type T: V's own, but a list's are of its elements and need the owner
    template <typename T, typename V>
    struct HintsForImpl
    {
        using Type = typename FieldTraits<V>::Hints;
    };

    template <typename T, typename E>
    struct HintsForImpl<T, std::vector<E>>
    {
        using Type = ListHints<T, typename HintsForImpl<T, E>::Type, E>;
    };

    template <typename T, typename V>
    using HintsFor = typename HintsForImpl<T, V>::Type;

    // The widgets a field is drawn with, one for each family of values. The editor fills them in, as everything that draws is
    // in it, and a value's FieldTraits::Draw says which one it is. A widget changes the value it is given and returns
    // whether it did.
    struct FieldWidgets
    {
        std::function<bool(std::string_view label, bool& value, bool reset)> Checkbox;
        std::function<bool(std::string_view label, int32_t& value, const NumberHints& hints, int32_t reset)> Int;
        std::function<bool(std::string_view label, float& value, const NumberHints& hints, float reset)> Float;
        std::function<bool(std::string_view label, glm::vec3& value, const Vec3Hints& hints, const glm::vec3& reset)> Vec3;
        std::function<bool(std::string_view label, crimson::Color& value, const crimson::Color& reset)> Color;
        std::function<bool(std::string_view label, std::string& value, const std::string& reset)> Text;

        // An enum's value is its index among the names
        std::function<bool(std::string_view label, size_t& index, std::span<const EnumName> names, size_t reset)> Choice;

        // An empty one shows what it is given for it, and a reset goes to its own reset value
        std::function<bool(std::string_view label, AssetID& id, AssetType type, AssetID empty, AssetID reset, bool resettable)> Asset;
        std::function<bool(std::string_view label, EntityID& id)> Entity;

        // A list that folds, with its name and count in its header. It draws the entries it is given when it is open, and returns
        // whether they changed.
        std::function<bool(std::string_view label, size_t count, const std::function<bool()>& entries)> List;

        // Draws one entry of a list, which has an id of its own, so that the entries' widgets don't share one
        std::function<bool(size_t index, const std::function<bool()>& draw)> Entry;

        // What entries of a list are made from
        const AssetManager* Assets = nullptr;

        // The asset whose import settings these are, for fields about what its import made. Empty everywhere else.
        AssetID Owner;
    };

    // The asset database of an AssetManager, for what only has the manager declared
    [[nodiscard]] const AssetDatabase& DatabaseOf(const AssetManager& assets);

    // What reading and writing the manager's documents needs, for the same
    [[nodiscard]] DocumentContext ContextOf(const AssetManager& assets);

    // Where the text of a number comes from, as the shortest one that reads back the same, for every field that is written
    // as a number to have the same text
    [[nodiscard]] double ShortNumber(float value);

    template <>
    struct FieldTraits<bool>
    {
        using Hints = NoHints;

        static bool Read(const nlohmann::ordered_json& j, bool& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const bool& value, const DocumentContext&);
        static bool WalkReferences(nlohmann::ordered_json&, const DocumentContext&, const RefVisitor&, std::string_view) { return false; }
        static bool FillIds(nlohmann::ordered_json&) { return false; }
        static void ForEachReference(const bool&, const DocumentContext&, const std::function<void(AssetID)>&) {}
        static bool RetargetReferences(bool&, const DocumentContext&, const RefRetarget&) { return false; }
        static bool RetargetEntities(bool&, const TypeRegistry&, const EntityRetarget&) { return false; }

        template <typename T>
        static bool Draw(std::string_view label, bool& value, const HintsFor<T, bool>&, const T&, const bool& reset, const FieldWidgets& widgets)
        {
            return widgets.Checkbox(label, value, reset);
        }
    };

    template <>
    struct FieldTraits<int32_t>
    {
        using Hints = NumberHints;

        static bool Read(const nlohmann::ordered_json& j, int32_t& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const int32_t& value, const DocumentContext&);
        static bool WalkReferences(nlohmann::ordered_json&, const DocumentContext&, const RefVisitor&, std::string_view) { return false; }
        static bool FillIds(nlohmann::ordered_json&) { return false; }
        static void ForEachReference(const int32_t&, const DocumentContext&, const std::function<void(AssetID)>&) {}
        static bool RetargetReferences(int32_t&, const DocumentContext&, const RefRetarget&) { return false; }
        static bool RetargetEntities(int32_t&, const TypeRegistry&, const EntityRetarget&) { return false; }

        template <typename T>
        static bool Draw(std::string_view label, int32_t& value, const HintsFor<T, int32_t>& hints, const T&, const int32_t& reset, const FieldWidgets& widgets)
        {
            return widgets.Int(label, value, hints, reset);
        }
    };

    // Written as the shortest number that reads back the same
    template <>
    struct FieldTraits<float>
    {
        using Hints = NumberHints;

        static bool Read(const nlohmann::ordered_json& j, float& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const float& value, const DocumentContext&);
        static bool WalkReferences(nlohmann::ordered_json&, const DocumentContext&, const RefVisitor&, std::string_view) { return false; }
        static bool FillIds(nlohmann::ordered_json&) { return false; }
        static void ForEachReference(const float&, const DocumentContext&, const std::function<void(AssetID)>&) {}
        static bool RetargetReferences(float&, const DocumentContext&, const RefRetarget&) { return false; }
        static bool RetargetEntities(float&, const TypeRegistry&, const EntityRetarget&) { return false; }

        template <typename T>
        static bool Draw(std::string_view label, float& value, const HintsFor<T, float>& hints, const T&, const float& reset, const FieldWidgets& widgets)
        {
            return widgets.Float(label, value, hints, reset);
        }
    };

    template <>
    struct FieldTraits<glm::vec3>
    {
        using Hints = Vec3Hints;

        static bool Read(const nlohmann::ordered_json& j, glm::vec3& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const glm::vec3& value, const DocumentContext&);
        static bool WalkReferences(nlohmann::ordered_json&, const DocumentContext&, const RefVisitor&, std::string_view) { return false; }
        static bool FillIds(nlohmann::ordered_json&) { return false; }
        static void ForEachReference(const glm::vec3&, const DocumentContext&, const std::function<void(AssetID)>&) {}
        static bool RetargetReferences(glm::vec3&, const DocumentContext&, const RefRetarget&) { return false; }
        static bool RetargetEntities(glm::vec3&, const TypeRegistry&, const EntityRetarget&) { return false; }

        template <typename T>
        static bool Draw(std::string_view label, glm::vec3& value, const HintsFor<T, glm::vec3>& hints, const T&, const glm::vec3& reset, const FieldWidgets& widgets)
        {
            return widgets.Vec3(label, value, hints, reset);
        }
    };

    template <>
    struct FieldTraits<std::string>
    {
        using Hints = NoHints;

        static bool Read(const nlohmann::ordered_json& j, std::string& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const std::string& value, const DocumentContext&);
        static bool WalkReferences(nlohmann::ordered_json&, const DocumentContext&, const RefVisitor&, std::string_view) { return false; }
        static bool FillIds(nlohmann::ordered_json&) { return false; }
        static void ForEachReference(const std::string&, const DocumentContext&, const std::function<void(AssetID)>&) {}
        static bool RetargetReferences(std::string&, const DocumentContext&, const RefRetarget&) { return false; }
        static bool RetargetEntities(std::string&, const TypeRegistry&, const EntityRetarget&) { return false; }

        template <typename T>
        static bool Draw(std::string_view label, std::string& value, const HintsFor<T, std::string>&, const T&, const std::string& reset, const FieldWidgets& widgets)
        {
            return widgets.Text(label, value, reset);
        }
    };

    // Written as its three components, like a vector
    template <>
    struct FieldTraits<Color>
    {
        using Hints = NoHints;

        static bool Read(const nlohmann::ordered_json& j, Color& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const Color& value, const DocumentContext&);
        static bool WalkReferences(nlohmann::ordered_json&, const DocumentContext&, const RefVisitor&, std::string_view) { return false; }
        static bool FillIds(nlohmann::ordered_json&) { return false; }
        static void ForEachReference(const Color&, const DocumentContext&, const std::function<void(AssetID)>&) {}
        static bool RetargetReferences(Color&, const DocumentContext&, const RefRetarget&) { return false; }
        static bool RetargetEntities(Color&, const TypeRegistry&, const EntityRetarget&) { return false; }

        template <typename T>
        static bool Draw(std::string_view label, Color& value, const HintsFor<T, Color>&, const T&, const Color& reset, const FieldWidgets& widgets)
        {
            return widgets.Color(label, value, reset);
        }
    };

    // Written as its text, and left out while it is unset
    template <>
    struct FieldTraits<EntityID>
    {
        using Hints = NoHints;

        static bool Read(const nlohmann::ordered_json& j, EntityID& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const EntityID& value, const DocumentContext&);
        static bool WalkReferences(nlohmann::ordered_json&, const DocumentContext&, const RefVisitor&, std::string_view) { return false; }
        static bool FillIds(nlohmann::ordered_json&) { return false; }
        static void ForEachReference(const EntityID&, const DocumentContext&, const std::function<void(AssetID)>&) {}
        static bool RetargetReferences(EntityID&, const DocumentContext&, const RefRetarget&) { return false; }

        // A set id is given the entity it is retargeted to, which may be none
        static bool RetargetEntities(EntityID& value, const TypeRegistry&, const EntityRetarget& retarget)
        {
            if (!value)
                return false;

            const EntityID retargeted = retarget(value);
            if (retargeted == value)
                return false;

            value = retargeted;
            return true;
        }

        template <typename T>
        static bool Draw(std::string_view label, EntityID& value, const HintsFor<T, EntityID>&, const T&, const EntityID&, const FieldWidgets& widgets)
        {
            return widgets.Entity(label, value);
        }
    };

    // Written as its key, in the order of the enum's values, which count up from 0
    template <typename E> requires std::is_enum_v<E>
    struct FieldTraits<E>
    {
        using Hints = NoHints;

        static bool Read(const nlohmann::ordered_json& j, E& value, const FieldReadContext& context)
        {
            const std::string key = j.get<std::string>();

            for (size_t index = 0; index < EnumNames<E>::Values.size(); ++index)
            {
                if (EnumNames<E>::Values[index].Key == key)
                {
                    value = static_cast<E>(index);
                    return true;
                }
            }

            LOG_WARN("[Assets] '{}': unknown {} '{}', using the default", context.File, context.Place, key);
            return false;
        }

        static std::optional<nlohmann::ordered_json> Write(const E& value, const DocumentContext&)
        {
            const auto index = static_cast<size_t>(value);
            return std::string(EnumNames<E>::Values[index < EnumNames<E>::Values.size() ? index : 0].Key);
        }

        static bool WalkReferences(nlohmann::ordered_json&, const DocumentContext&, const RefVisitor&, std::string_view) { return false; }
        static bool FillIds(nlohmann::ordered_json&) { return false; }
        static void ForEachReference(const E&, const DocumentContext&, const std::function<void(AssetID)>&) {}
        static bool RetargetReferences(E&, const DocumentContext&, const RefRetarget&) { return false; }
        static bool RetargetEntities(E&, const TypeRegistry&, const EntityRetarget&) { return false; }

        template <typename T>
        static bool Draw(std::string_view label, E& value, const HintsFor<T, E>&, const T&, const E& reset, const FieldWidgets& widgets)
        {
            size_t index = static_cast<size_t>(value);

            if (!widgets.Choice(label, index, EnumNames<E>::Values, static_cast<size_t>(reset)))
                return false;

            value = static_cast<E>(index);
            return true;
        }
    };

    // Written as a reference to the asset, which is read as the kind it is of. A missing asset keeps its id, for the file
    // to keep the reference until it is back.
    template <typename A>
    struct FieldTraits<TypedAssetID<A>>
    {
        using Hints = AssetHints;

        // False for a reference that names nothing, which a map leaves out. A warning is for one the file did name.
        static bool Read(const nlohmann::ordered_json& j, TypedAssetID<A>& value, const FieldReadContext& context)
        {
            const std::string where = context.Place.empty() ? std::string(context.File) : std::format("{} {}", context.File, context.Place);

            value = asset_references::Read<A>(context.Document.Assets, j, where);
            if (!value && !j.is_null())
                LOG_WARN("[Assets] '{}': no asset for {}", where, j.dump());

            return static_cast<bool>(value);
        }

        static std::optional<nlohmann::ordered_json> Write(const TypedAssetID<A>& value, const DocumentContext& context)
        {
            return asset_references::Write(context.Assets, value);
        }

        static bool WalkReferences(nlohmann::ordered_json& j, const DocumentContext&, const RefVisitor& visit, std::string_view place)
        {
            return visit(j, AssetType::Of<A>(), place);
        }

        static bool FillIds(nlohmann::ordered_json&) { return false; }

        static void ForEachReference(const TypedAssetID<A>& value, const DocumentContext&, const std::function<void(AssetID)>& visit)
        {
            if (value)
                visit(value);
        }

        // Only to an asset of the type, as one of another type would leave the reference empty
        static bool RetargetReferences(TypedAssetID<A>& value, const DocumentContext& context, const RefRetarget& retarget)
        {
            if (!value)
                return false;

            const AssetID retargeted = retarget(value);
            const TypedAssetID<A> typed = context.Assets.As<A>(retargeted);

            if (retargeted == AssetID(value) || !typed)
                return false;

            value = typed;
            return true;
        }

        static bool RetargetEntities(TypedAssetID<A>&, const TypeRegistry&, const EntityRetarget&) { return false; }

        // An empty field shows its reset value in its place, as a list's entries show what they use, and a reset empties it
        template <typename T>
        static bool Draw(std::string_view label, TypedAssetID<A>& value, const HintsFor<T, TypedAssetID<A>>& hints, const T&, const TypedAssetID<A>& reset, const FieldWidgets& widgets)
        {
            AssetID id = value;
            if (!widgets.Asset(label, id, AssetType::Of<A>(), reset, AssetID{}, hints.Resettable))
                return false;

            value = DatabaseOf(*widgets.Assets).As<A>(id);
            return true;
        }
    };

    // Written as a list of its values, always, even without any. Elements that read false are as they were made.
    template <typename V>
    struct FieldTraits<std::vector<V>>
    {
        static bool Read(const nlohmann::ordered_json& j, std::vector<V>& values, const FieldReadContext& context)
        {
            if (!j.is_array())
                throw std::runtime_error(std::format("'{}' isn't a list", context.Place));

            values.clear();

            for (const nlohmann::ordered_json& element : j)
            {
                V value{};
                FieldTraits<V>::Read(element, value, context);
                values.push_back(std::move(value));
            }

            return true;
        }

        static std::optional<nlohmann::ordered_json> Write(const std::vector<V>& values, const DocumentContext& context)
        {
            nlohmann::ordered_json list = nlohmann::ordered_json::array();

            for (const V& value : values)
            {
                std::optional<nlohmann::ordered_json> written = FieldTraits<V>::Write(value, context);
                list.push_back(written ? std::move(*written) : nlohmann::ordered_json());
            }

            return list;
        }

        static bool WalkReferences(nlohmann::ordered_json& j, const DocumentContext& context, const RefVisitor& visit, std::string_view place)
        {
            if (!j.is_array())
                return false;

            bool visited = false;

            for (nlohmann::ordered_json& element : j)
                visited = FieldTraits<V>::WalkReferences(element, context, visit, place) || visited;

            return visited;
        }

        static bool FillIds(nlohmann::ordered_json&) { return false; }

        static void ForEachReference(const std::vector<V>& values, const DocumentContext& context, const std::function<void(AssetID)>& visit)
        {
            for (const V& value : values)
                FieldTraits<V>::ForEachReference(value, context, visit);
        }

        static bool RetargetReferences(std::vector<V>& values, const DocumentContext& context, const RefRetarget& retarget)
        {
            bool changed = false;

            for (V& value : values)
                changed = FieldTraits<V>::RetargetReferences(value, context, retarget) || changed;

            return changed;
        }

        static bool RetargetEntities(std::vector<V>& values, const TypeRegistry& types, const EntityRetarget& retarget)
        {
            bool changed = false;

            for (V& value : values)
                changed = FieldTraits<V>::RetargetEntities(value, types, retarget) || changed;

            return changed;
        }

        // One row per entry, as a list is usually short and each entry has a meaning of its own, like a slot. The list is
        // sized to its entries only in the copy, so looking at it changes nothing, and an edit takes the whole copy.
        template <typename T>
        static bool Draw(std::string_view label, std::vector<V>& values, const HintsFor<T, std::vector<V>>& hints, const T& owner, const std::vector<V>&, const FieldWidgets& widgets)
        {
            std::vector<ListEntry<V>> entries;

            if (hints.Entries)
            {
                entries = hints.Entries(owner, *widgets.Assets);
            }
            else
            {
                for (size_t index = 0; index < values.size(); ++index)
                    entries.push_back({ std::format("{} {}", label, index), V{} });
            }

            std::vector<V> shown = values;
            shown.resize(entries.size());

            const bool changed = widgets.List(label, entries.size(), [&]
            {
                bool entriesChanged = false;

                for (size_t index = 0; index < entries.size(); ++index)
                {
                    entriesChanged = widgets.Entry(index, [&]
                    {
                        return FieldTraits<V>::template Draw<T>(entries[index].Label, shown[index], hints.Element, owner, entries[index].Empty, widgets);
                    }) || entriesChanged;
                }

                return entriesChanged;
            });

            if (changed)
                values = std::move(shown);

            return changed;
        }
    };

    // Written as an object of its values by name, which is left out when there are none. An element that reads false is
    // dropped, so a missing reference doesn't stay as an empty one.
    template <typename V>
    struct FieldTraits<std::map<std::string, V>>
    {
        using Hints = NoHints;

        static bool Read(const nlohmann::ordered_json& j, std::map<std::string, V>& values, const FieldReadContext& context)
        {
            values.clear();

            if (!j.is_object())
                return true;

            for (const auto& [name, element] : j.items())
            {
                V value{};
                if (FieldTraits<V>::Read(element, value, FieldReadContext{ context.Document, context.File, name }))
                    values.emplace(name, std::move(value));
            }

            return true;
        }

        static std::optional<nlohmann::ordered_json> Write(const std::map<std::string, V>& values, const DocumentContext& context)
        {
            if (values.empty())
                return std::nullopt;

            nlohmann::ordered_json object = nlohmann::ordered_json::object();

            for (const auto& [name, value] : values)
            {
                if (std::optional<nlohmann::ordered_json> written = FieldTraits<V>::Write(value, context))
                    object[name] = std::move(*written);
            }

            return object;
        }

        static bool WalkReferences(nlohmann::ordered_json& j, const DocumentContext& context, const RefVisitor& visit, std::string_view)
        {
            if (!j.is_object())
                return false;

            bool visited = false;

            for (auto& [name, element] : j.items())
                visited = FieldTraits<V>::WalkReferences(element, context, visit, name) || visited;

            return visited;
        }

        static bool FillIds(nlohmann::ordered_json&) { return false; }

        static void ForEachReference(const std::map<std::string, V>& values, const DocumentContext& context, const std::function<void(AssetID)>& visit)
        {
            for (const auto& [name, value] : values)
                FieldTraits<V>::ForEachReference(value, context, visit);
        }

        static bool RetargetReferences(std::map<std::string, V>& values, const DocumentContext& context, const RefRetarget& retarget)
        {
            bool changed = false;

            for (auto& [name, value] : values)
                changed = FieldTraits<V>::RetargetReferences(value, context, retarget) || changed;

            return changed;
        }

        static bool RetargetEntities(std::map<std::string, V>& values, const TypeRegistry& types, const EntityRetarget& retarget)
        {
            bool changed = false;

            for (auto& [name, value] : values)
                changed = FieldTraits<V>::RetargetEntities(value, types, retarget) || changed;

            return changed;
        }

        // The Inspector doesn't draw a map, as what a document's own fields mean is for what knows them
        template <typename T>
        static bool Draw(std::string_view, std::map<std::string, V>&, const HintsFor<T, std::map<std::string, V>>&, const T&, const std::map<std::string, V>&, const FieldWidgets&)
        {
            return false;
        }
    };

    // What an importer's settings use in place of some of the outputs of type A its import makes, by the output's name: a
    // file a sub-asset was extracted to, or any asset picked for it. An output without an entry is its own sub-asset.
    template <typename A>
    struct SubAssetRemap
    {
        std::map<std::string, TypedAssetID<A>> Assets;

        bool operator==(const SubAssetRemap&) const = default;
    };

    // Written as the map it holds. Drawn as one row per output of type A that the owner's last import made, which shows the
    // embedded sub-asset while the row is empty.
    template <typename A>
    struct FieldTraits<SubAssetRemap<A>>
    {
        using Map = FieldTraits<std::map<std::string, TypedAssetID<A>>>;
        using Hints = NoHints;

        static bool Read(const nlohmann::ordered_json& j, SubAssetRemap<A>& value, const FieldReadContext& context) { return Map::Read(j, value.Assets, context); }
        static std::optional<nlohmann::ordered_json> Write(const SubAssetRemap<A>& value, const DocumentContext& context) { return Map::Write(value.Assets, context); }
        static bool WalkReferences(nlohmann::ordered_json& j, const DocumentContext& context, const RefVisitor& visit, std::string_view place) { return Map::WalkReferences(j, context, visit, place); }
        static bool FillIds(nlohmann::ordered_json&) { return false; }

        static void ForEachReference(const SubAssetRemap<A>& value, const DocumentContext& context, const std::function<void(AssetID)>& visit)
        {
            Map::ForEachReference(value.Assets, context, visit);
        }

        static bool RetargetReferences(SubAssetRemap<A>& value, const DocumentContext& context, const RefRetarget& retarget)
        {
            return Map::RetargetReferences(value.Assets, context, retarget);
        }

        static bool RetargetEntities(SubAssetRemap<A>&, const TypeRegistry&, const EntityRetarget&) { return false; }

        template <typename T>
        static bool Draw(std::string_view label, SubAssetRemap<A>& value, const HintsFor<T, SubAssetRemap<A>>&, const T&, const SubAssetRemap<A>&, const FieldWidgets& widgets)
        {
            if (!widgets.Owner || !widgets.Assets)
                return false;

            const AssetDatabase& database = DatabaseOf(*widgets.Assets);

            std::vector<std::string> names;
            for (const ImportedOutput& output : database.OutputsOf(widgets.Owner))
            {
                if (output.Type == AssetType::Of<A>())
                    names.push_back(output.Name);
            }

            if (names.empty())
                return false;

            return widgets.List(label, names.size(), [&]
            {
                bool changed = false;

                for (size_t index = 0; index < names.size(); ++index)
                {
                    changed = widgets.Entry(index, [&]
                    {
                        const std::string& name = names[index];
                        const AssetID own = AssetID::FromName(widgets.Owner, name);
                        const AssetID embedded = database.GetInfo(own) ? own : AssetID{};

                        const auto found = value.Assets.find(name);
                        AssetID picked = found != value.Assets.end() ? AssetID(found->second) : AssetID{};

                        if (!widgets.Asset(name, picked, AssetType::Of<A>(), embedded, AssetID{}, true))
                            return false;

                        // Picking the embedded one, or emptying the row, gives the output back to the import
                        if (picked && picked != own)
                            value.Assets[name] = database.As<A>(picked);
                        else
                            value.Assets.erase(name);

                        return true;
                    }) || changed;
                }

                return changed;
            });
        }
    };
}
