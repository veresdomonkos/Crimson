#pragma once
#include <type_traits>

namespace crimson
{
    struct TypeInfo;
    class AnyValue;

    // A type that says what it is with a Describe function next to it, which takes the builder of what it is. That is all
    // that marks one, so a type has just one of these:
    //
    //   void Describe(TypeBuilder<WeaponStats>& stats);         // a value that a field can be (types/type_builder.hpp)
    //   void Describe(ComponentBuilder<LightComponent>& light); // a component (scene/component_builder.hpp)
    //   void Describe(AssetBuilder<Material>& material);        // an asset (assets/asset_builder.hpp)
    //   void Describe(ImporterBuilder<ObjImporter>& importer);  // an importer (assets/asset_builder.hpp)
    //
    // Declare it right after the type, in a header that includes the builder, for every file to see it. The Fill next to
    // each builder is what runs it.
    template <typename T>
    concept Described = std::is_object_v<T> && requires(TypeInfo& info) { Fill(info, std::type_identity<T>{}); };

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
        friend class AnyValue;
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
        friend class AnyValue;
        friend struct ErasedAccess;

        MutAnyPtr(const TypeInfo* type, void* object) : m_type(type), m_object(object) {}

        const TypeInfo* m_type = nullptr;
        void* m_object = nullptr;
    };
}
