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

#include "crimson/core/color.hpp"
#include "crimson/core/enum_names.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_info.hpp"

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

    // One entry of a list in the Inspector
    template <typename V>
    struct ListEntry
    {
        std::string Label;
        V Empty{}; // what the entry uses while it is empty, shown in its place
    };

    // For a list of values of one type, whichever it is: the hints of its entries, and what its entries are. Entries is for
    // a list whose entries follow another of its target's values, like a mesh's slots: one entry per item, and an edit sizes
    // the list to them. The context is what the editor draws with (FieldWidgets::Context), like the asset manager. When
    // Entries isn't set, a list has one entry per element, named "<Label> <index>".
    template <typename T, typename H, typename V>
    struct ListHints
    {
        H Element;
        std::function<std::vector<ListEntry<V>>(const T& target, ConstAnyPtr context)> Entries;
    };

    // What a value type of a field is described by: how it reads and writes JSON, and how it is drawn. Written out as a
    // specialization for each type, with the same members:
    //
    //   using Hints               the hints a field of this type takes
    //   Read                      into the value, which is made with its default. Throws on a wrong JSON type, which fails
    //                             the file, and returns false for one to leave out (an unknown enum key).
    //   Write                     nothing for a value that is left out of a file. The document is what the kind of file
    //                             needs, as in FieldReadContext.
    //   Draw                      as the widgets it needs, and whether it changed. The target is for what a list's entries
    //                             follow, and the reset value is what the value goes back to.
    //   Attach                    optional: what the value's library does with the field besides. It adds facets to the
    //                             field's info, through the path to the value, which also reaches the values of a list or a
    //                             map of it.
    //
    //   template <typename T>
    //   static void Attach(FieldInfo& info, const FieldPath<T, V>& path, const HintsFor<T, V>& hints);
    //
    // There is no definition for other types, so a field of a type that isn't described doesn't compile.
    template <typename V>
    struct FieldTraits;

    // The hints of a field of type V in a struct of type T: V's own, but a list's are of its elements and need the target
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

    // The way from a struct of type T, which is what a field's closures are given, to the values of one field of it, where
    // the field's value type V is what a library's FieldTraits is about: the one it is, or each of a list's or a map's.
    // Every way in checks that the target is of the type that owns the field.
    template <typename T, typename V>
    class FieldPath
    {
    public:
        using Place = std::string_view;
        using Visit = std::function<void(V&, Place place)>;
        using VisitConst = std::function<void(const V&, Place place)>;
        using VisitJson = std::function<void(nlohmann::ordered_json&, Place place)>;

        // The field is the value that the functions give in the struct, which is of the owner's type
        FieldPath(const TypeInfo& owner, std::function<V&(T&)> access, std::function<const V&(const T&)> accessConst)
            : m_owner(&owner)
            , m_each([access](T& target, const Visit& visit) { visit(access(target), Place()); })
            , m_eachConst([accessConst](const T& target, const VisitConst& visit) { visit(accessConst(target), Place()); })
            , m_eachJson([](nlohmann::ordered_json& value, const VisitJson& visit) { visit(value, Place()); })
            , m_first([access](T& target, ConstAnyPtr) { return &access(target); })
        {
        }

        // Visits each value the field holds in the target. Returns false without visiting if the target isn't of the owner's type.
        bool ForEach(MutAnyPtr target, const Visit& visit) const
        {
            T* object = static_cast<T*>(detail::ErasedAccess::Data(target, *m_owner));
            if (!object)
                return false;

            m_each(*object, visit);
            return true;
        }

        bool ForEach(ConstAnyPtr target, const VisitConst& visit) const
        {
            const T* object = static_cast<const T*>(detail::ErasedAccess::Data(target, *m_owner));
            if (!object)
                return false;

            m_eachConst(*object, visit);
            return true;
        }

        // Visits each value in the field's JSON, which is a place of the same shape as the field holds. The place is a map's key.
        void ForEachJson(nlohmann::ordered_json& value, const VisitJson& visit) const { m_eachJson(value, visit); }

        // Whether there is a first value, which a map hasn't
        [[nodiscard]] bool HasFirst() const { return static_cast<bool>(m_first); }

        // The first value, for what sets one: the one it is, or a list's first entry, which a list sized to its entries gets
        // before. Null if there is none, like a list without entries, and if the target isn't of the owner's type.
        [[nodiscard]] V* First(MutAnyPtr target, ConstAnyPtr context) const
        {
            T* object = static_cast<T*>(detail::ErasedAccess::Data(target, *m_owner));
            return object && m_first ? m_first(*object, context) : nullptr;
        }

        // The values of a list. Its entries say how many it has when it has some, and a list is sized to them for its first entry.
        template <typename X = V> requires std::same_as<X, std::vector<typename X::value_type>>
        [[nodiscard]] auto Elements(std::function<std::vector<ListEntry<typename X::value_type>>(const T&, ConstAnyPtr)> entries) const
        {
            using E = typename X::value_type;

            FieldPath<T, E> path(m_owner);
            const auto each = m_each;
            const auto eachConst = m_eachConst;
            const auto eachJson = m_eachJson;
            const auto first = m_first;

            path.m_each = [each](T& target, const typename FieldPath<T, E>::Visit& visit)
            {
                each(target, [&](V& list, Place place) { for (E& element : list) visit(element, place); });
            };

            path.m_eachConst = [eachConst](const T& target, const typename FieldPath<T, E>::VisitConst& visit)
            {
                eachConst(target, [&](const V& list, Place place) { for (const E& element : list) visit(element, place); });
            };

            path.m_eachJson = [eachJson](nlohmann::ordered_json& value, const typename FieldPath<T, E>::VisitJson& visit)
            {
                eachJson(value, [&](nlohmann::ordered_json& list, Place place)
                {
                    if (!list.is_array())
                        return;

                    for (nlohmann::ordered_json& element : list)
                        visit(element, place);
                });
            };

            if (first)
            {
                path.m_first = [first, entries = std::move(entries)](T& target, ConstAnyPtr context) -> E*
                {
                    V* list = first(target, context);
                    if (!list)
                        return nullptr;

                    // A list without entries has nowhere to put it, like a mesh renderer without its mesh's slots. The ones a
                    // list has entries for are made, as the first may be the only one chosen.
                    const size_t count = entries ? entries(target, context).size() : list->size();
                    if (count == 0)
                        return nullptr;

                    if (list->size() < count)
                        list->resize(count);

                    return &list->front();
                };
            }

            return path;
        }

        // The values of a map, by their names
        template <typename X = V> requires std::same_as<X, std::map<std::string, typename X::mapped_type>>
        [[nodiscard]] auto Values() const
        {
            using E = typename X::mapped_type;

            FieldPath<T, E> path(m_owner);
            const auto each = m_each;
            const auto eachConst = m_eachConst;
            const auto eachJson = m_eachJson;

            path.m_each = [each](T& target, const typename FieldPath<T, E>::Visit& visit)
            {
                each(target, [&](V& map, Place) { for (auto& [name, element] : map) visit(element, name); });
            };

            path.m_eachConst = [eachConst](const T& target, const typename FieldPath<T, E>::VisitConst& visit)
            {
                eachConst(target, [&](const V& map, Place) { for (const auto& [name, element] : map) visit(element, name); });
            };

            path.m_eachJson = [eachJson](nlohmann::ordered_json& value, const typename FieldPath<T, E>::VisitJson& visit)
            {
                eachJson(value, [&](nlohmann::ordered_json& map, Place)
                {
                    if (!map.is_object())
                        return;

                    for (auto& [name, element] : map.items())
                        visit(element, name);
                });
            };

            return path;
        }

        // A member of the value, for a value type that is written as the member is, like a wrapper of a map. The field's JSON
        // is the member's.
        template <typename W>
        [[nodiscard]] FieldPath<T, W> Through(W V::* member) const
        {
            FieldPath<T, W> path(m_owner);
            const auto each = m_each;
            const auto eachConst = m_eachConst;
            const auto eachJson = m_eachJson;

            path.m_each = [each, member](T& target, const typename FieldPath<T, W>::Visit& visit)
            {
                each(target, [&](V& value, Place place) { visit(value.*member, place); });
            };

            path.m_eachConst = [eachConst, member](const T& target, const typename FieldPath<T, W>::VisitConst& visit)
            {
                eachConst(target, [&](const V& value, Place place) { visit(value.*member, place); });
            };

            path.m_eachJson = eachJson;
            return path;
        }
    private:
        template <typename, typename>
        friend class FieldPath;

        // A path with nothing in it, for what is derived from another to fill in
        explicit FieldPath(const TypeInfo* owner) : m_owner(owner) {}

        const TypeInfo* m_owner;
        std::function<void(T&, const Visit&)> m_each;
        std::function<void(const T&, const VisitConst&)> m_eachConst;
        std::function<void(nlohmann::ordered_json&, const VisitJson&)> m_eachJson;
        std::function<V*(T&, ConstAnyPtr)> m_first;
    };

    // Whether the value type's traits attach something to a field of it in a struct of type T
    template <typename V, typename T>
    concept AttachesToField = requires(FieldInfo& info, const FieldPath<T, V>& path, const HintsFor<T, V>& hints)
    {
        FieldTraits<V>::template Attach<T>(info, path, hints);
    };

    // The widgets a field is drawn with, one for each family of values. The editor fills them in, as everything that draws is
    // in it, and a value's FieldTraits::Draw says which one it is. A widget changes the value it is given and returns
    // whether it did.
    struct FieldWidgets
    {
        // Set where the fields aren't rows of a props table, like in a header row: the widgets are drawn bare, with no label, and
        // fill what is left of the row. Only the text widget has this.
        bool Unlabeled = false;

        std::function<bool(std::string_view label, bool& value, bool reset)> Checkbox;
        std::function<bool(std::string_view label, int32_t& value, const NumberHints& hints, int32_t reset)> Int;
        std::function<bool(std::string_view label, float& value, const NumberHints& hints, float reset)> Float;
        std::function<bool(std::string_view label, glm::vec3& value, const Vec3Hints& hints, const glm::vec3& reset)> Vec3;
        std::function<bool(std::string_view label, crimson::Color& value, const crimson::Color& reset)> Color;
        std::function<bool(std::string_view label, std::string& value, const std::string& reset)> Text;

        // An enum's value is its index among the names
        std::function<bool(std::string_view label, size_t& index, std::span<const EnumName> names, size_t reset)> Choice;

        // A list that folds, with its name and count in its header. It draws the entries it is given when it is open, and returns
        // whether they changed.
        std::function<bool(std::string_view label, size_t count, const std::function<bool()>& entries)> List;

        // Draws one entry of a list, which has an id of its own, so that the entries' widgets don't share one
        std::function<bool(size_t index, const std::function<bool()>& draw)> Entry;

        // What the entries of a list and the widgets of the extensions are made from, like the asset manager
        ConstAnyPtr Context;

        // The widgets of the values that a library describes, each a struct of that library's (like AssetFieldWidgets)
        FacetTable Extensions;
    };

    // Where the text of a number comes from, as the shortest one that reads back the same, for every field that is written
    // as a number to have the same text
    [[nodiscard]] double ShortNumber(float value);

    template <>
    struct FieldTraits<bool>
    {
        using Hints = NoHints;

        static bool Read(const nlohmann::ordered_json& j, bool& value, const FieldReadContext&);
        static std::optional<nlohmann::ordered_json> Write(const bool& value, ConstAnyPtr);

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
        static std::optional<nlohmann::ordered_json> Write(const int32_t& value, ConstAnyPtr);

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
        static std::optional<nlohmann::ordered_json> Write(const float& value, ConstAnyPtr);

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
        static std::optional<nlohmann::ordered_json> Write(const glm::vec3& value, ConstAnyPtr);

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
        static std::optional<nlohmann::ordered_json> Write(const std::string& value, ConstAnyPtr);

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
        static std::optional<nlohmann::ordered_json> Write(const Color& value, ConstAnyPtr);

        template <typename T>
        static bool Draw(std::string_view label, Color& value, const HintsFor<T, Color>&, const T&, const Color& reset, const FieldWidgets& widgets)
        {
            return widgets.Color(label, value, reset);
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

        static std::optional<nlohmann::ordered_json> Write(const E& value, ConstAnyPtr)
        {
            const auto index = static_cast<size_t>(value);
            return std::string(EnumNames<E>::Values[index < EnumNames<E>::Values.size() ? index : 0].Key);
        }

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

        static std::optional<nlohmann::ordered_json> Write(const std::vector<V>& values, ConstAnyPtr document)
        {
            nlohmann::ordered_json list = nlohmann::ordered_json::array();

            for (const V& value : values)
            {
                std::optional<nlohmann::ordered_json> written = FieldTraits<V>::Write(value, document);
                list.push_back(written ? std::move(*written) : nlohmann::ordered_json());
            }

            return list;
        }

        // What its values attach, to each of the list's
        template <typename T> requires AttachesToField<V, T>
        static void Attach(FieldInfo& info, const FieldPath<T, std::vector<V>>& path, const HintsFor<T, std::vector<V>>& hints)
        {
            FieldTraits<V>::template Attach<T>(info, path.Elements(hints.Entries), hints.Element);
        }

        // One row per entry, as a list is usually short and each entry has a meaning of its own, like a slot. The list is
        // sized to its entries only in the copy, so looking at it changes nothing, and an edit takes the whole copy.
        template <typename T>
        static bool Draw(std::string_view label, std::vector<V>& values, const HintsFor<T, std::vector<V>>& hints, const T& target, const std::vector<V>&, const FieldWidgets& widgets)
        {
            std::vector<ListEntry<V>> entries;

            if (hints.Entries)
            {
                entries = hints.Entries(target, widgets.Context);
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
                        return FieldTraits<V>::template Draw<T>(entries[index].Label, shown[index], hints.Element, target, entries[index].Empty, widgets);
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

        static std::optional<nlohmann::ordered_json> Write(const std::map<std::string, V>& values, ConstAnyPtr document)
        {
            if (values.empty())
                return std::nullopt;

            nlohmann::ordered_json object = nlohmann::ordered_json::object();

            for (const auto& [name, value] : values)
            {
                if (std::optional<nlohmann::ordered_json> written = FieldTraits<V>::Write(value, document))
                    object[name] = std::move(*written);
            }

            return object;
        }

        // What its values attach, to each of the map's
        template <typename T> requires AttachesToField<V, T>
        static void Attach(FieldInfo& info, const FieldPath<T, std::map<std::string, V>>& path, const HintsFor<T, std::map<std::string, V>>&)
        {
            // The values have no hints of their own, as a map has none
            FieldTraits<V>::template Attach<T>(info, path.Values(), HintsFor<T, V>{});
        }

        // The Inspector doesn't draw a map, as what a document's own fields mean is for what knows them
        template <typename T>
        static bool Draw(std::string_view, std::map<std::string, V>&, const HintsFor<T, std::map<std::string, V>>&, const T&, const std::map<std::string, V>&, const FieldWidgets&)
        {
            return false;
        }
    };
}

#include "crimson/types/field_builder.hpp"
