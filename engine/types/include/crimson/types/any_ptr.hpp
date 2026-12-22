#pragma once
#include <concepts>
#include <string_view>
#include <type_traits>

// The headers of the type system are a chain: any_ptr, any_value, type_info, value_types, type_builder. Each includes the
// one before it at the top and the one after it at the bottom, so that including any of them gives all, which is what
// TypeOf needs: it is defined with the type's TypeInfo, and a pointer made from a typed one calls it.

namespace crimson
{
    struct TypeInfo;
    class AnyValue;

    // Describes a type for the type system, written next to the type as a specialization:
    //
    //   template <> struct TypeDescription<Note>
    //   {
    //       static constexpr std::string_view kId = "note";   // in files, never to change once something was saved with it
    //       static constexpr std::string_view kName = "Note"; // in the editor
    //
    //       // Optional: its icon, color and fields, and what else it is (through the builder's Facet)
    //       static void Describe(TypeBuilder<Note>& type);
    //   };
    //
    // A type that can be a field's value reads and writes JSON of its own besides, and has an operator== if it can be
    // copied. The value types of value_types.hpp are described this way:
    //
    //       // Into the value, which is made with its default. Throws on a wrong JSON type, which fails the file, and returns
    //       // false for one to leave out, like an unknown enum key.
    //       static bool Read(const nlohmann::ordered_json& json, Note& value, const FieldReadContext& context);
    //
    //       // Nothing for a value that is left out of a file. The document is what the kind of file needs, as in FieldReadContext.
    //       static std::optional<nlohmann::ordered_json> Write(const Note& value, ConstAnyPtr document);
    //
    // A type with no specialization isn't described, and has no TypeInfo.
    template <typename T>
    struct TypeDescription;

    template <typename T>
    class TypeBuilder;

    template <typename T>
    concept Described = requires
    {
        { TypeDescription<T>::kId } -> std::convertible_to<std::string_view>;
        { TypeDescription<T>::kName } -> std::convertible_to<std::string_view>;
    };

    // The one TypeInfo of a described type: the same for the whole program, from before anything registers it, and never
    // freed. Defined in type_info.hpp.
    template <Described T>
    [[nodiscard]] const TypeInfo& TypeOf();

    namespace detail
    {
        // Logs that the pointer's type isn't the expected one. Both can be null, for an empty pointer.
        void LogTypeMismatch(const TypeInfo* have, const TypeInfo& expected);

        // The same, and then ends the program, for a pointer used as a type it isn't, which is a bug in whoever has it
        [[noreturn]] void AbortTypeMismatch(const TypeInfo* have, const TypeInfo& expected);
    }

    struct ErasedAccess;
    class MutAnyPtr;

    // A pointer to an object that says its type, to read it where the type isn't known. It is access only: use it within the
    // call it came in, and keep ids (EntityID, AssetID) rather than it. It is empty, with no type and no object, or both are set.
    class ConstAnyPtr
    {
    public:
        ConstAnyPtr() = default;

        // From a pointer to a described type, which forgets the type at compile time. A null one makes an empty pointer.
        template <typename T> requires Described<std::remove_cv_t<T>>
        ConstAnyPtr(const T* object) : m_type(object ? &TypeOf<std::remove_cv_t<T>>() : nullptr), m_object(object) {}

        [[nodiscard]] const TypeInfo* Type() const { return m_type; }
        explicit operator bool() const { return m_object != nullptr; }

        // The object if it is a T, and null if it is another type or the pointer is empty
        template <typename T>
        [[nodiscard]] const T* TryAs() const
        {
            return m_object && m_type == &TypeOf<T>() ? static_cast<const T*>(m_object) : nullptr;
        }

        // The object as a T, for where it can't be anything else. Logs and ends the program if it is.
        template <typename T>
        [[nodiscard]] const T& As() const
        {
            const T* object = TryAs<T>();
            if (!object)
                detail::AbortTypeMismatch(m_type, TypeOf<T>());

            return *object;
        }

        bool operator==(const ConstAnyPtr&) const = default;
    private:
        friend class MutAnyPtr;
        friend struct ErasedAccess;

        ConstAnyPtr(const TypeInfo* type, const void* object) : m_type(type), m_object(object) {}

        const TypeInfo* m_type = nullptr;
        const void* m_object = nullptr;
    };

    // The same to change the object. A mutable one turns into a const one, and not the other way, and one can't be made
    // from a pointer to const.
    class MutAnyPtr
    {
    public:
        MutAnyPtr() = default;

        template <typename T> requires Described<T>
        MutAnyPtr(T* object) : m_type(object ? &TypeOf<T>() : nullptr), m_object(object) {}

        operator ConstAnyPtr() const { return ConstAnyPtr(m_type, m_object); }

        [[nodiscard]] const TypeInfo* Type() const { return m_type; }
        explicit operator bool() const { return m_object != nullptr; }

        template <typename T>
        [[nodiscard]] T* TryAs() const
        {
            return m_object && m_type == &TypeOf<T>() ? static_cast<T*>(m_object) : nullptr;
        }

        template <typename T>
        [[nodiscard]] T& As() const
        {
            T* object = TryAs<T>();
            if (!object)
                detail::AbortTypeMismatch(m_type, TypeOf<T>());

            return *object;
        }

        bool operator==(const MutAnyPtr&) const = default;
    private:
        friend struct ErasedAccess;

        MutAnyPtr(const TypeInfo* type, void* object) : m_type(type), m_object(object) {}

        const TypeInfo* m_type = nullptr;
        void* m_object = nullptr;
    };

    // The only way to the raw object, for what registration generates (where a field is, a facet and a hook) and runtime
    // types, whose identity is a TypeInfo of their own rather than their C++ type's. Data checks the type first, and gives
    // null and logs for another one.
    struct ErasedAccess
    {
        static ConstAnyPtr Make(const TypeInfo& type, const void* object) { return object ? ConstAnyPtr(&type, object) : ConstAnyPtr(); }
        static MutAnyPtr Make(const TypeInfo& type, void* object) { return object ? MutAnyPtr(&type, object) : MutAnyPtr(); }

        static const void* Data(ConstAnyPtr pointer, const TypeInfo& expected)
        {
            if (pointer.m_object && pointer.m_type == &expected)
                return pointer.m_object;

            detail::LogTypeMismatch(pointer.m_type, expected);
            return nullptr;
        }

        static void* Data(MutAnyPtr pointer, const TypeInfo& expected)
        {
            if (pointer.m_object && pointer.m_type == &expected)
                return pointer.m_object;

            detail::LogTypeMismatch(pointer.m_type, expected);
            return nullptr;
        }

        // The same object to change. Only for a part of an object that the caller has a mutable pointer to, which what
        // finds the part gives as const.
        static MutAnyPtr Writable(ConstAnyPtr part) { return Make(*part.m_type, const_cast<void*>(part.m_object)); }

        // A value of a runtime type, whose identity is its own TypeInfo and not the one of its C++ type, which AnyValue::Of
        // would stamp. Defined in any_value.hpp.
        template <typename T>
        static AnyValue MakeValue(const TypeInfo& type, T&& value);
    };
}

#include "crimson/types/any_value.hpp"
