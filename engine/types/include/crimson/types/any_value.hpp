#pragma once
#include <memory>
#include <type_traits>
#include <utility>

#include "crimson/types/any_ptr.hpp"

namespace crimson
{
    // A value of a type that it owns, to keep and pass on where the type isn't known: the settings of an import, an asset as
    // it was before an edit. Empty until it is made from a typed value, or by what its type says makes and copies one. It holds
    // a pointer with what frees it, so the object can be one that a script engine made.
    class AnyValue
    {
    public:
        AnyValue() = default;

        // A copy of a type that can't be copied is empty, which is logged
        AnyValue(const AnyValue& other) : AnyValue(CopyOf(other.View())) {}
        AnyValue(AnyValue&&) noexcept = default;

        AnyValue& operator=(const AnyValue& other)
        {
            if (this != &other)
                *this = CopyOf(other.View());

            return *this;
        }

        AnyValue& operator=(AnyValue&&) noexcept = default;

        // From a value whose type is known, which can be one that only moves
        template <typename T> requires Described<std::remove_cvref_t<T>>
        [[nodiscard]] static AnyValue Of(T&& value)
        {
            using Value = std::remove_cvref_t<T>;
            return AnyValue(TypeOf<Value>(), new Value(std::forward<T>(value)), [](void* object) { delete static_cast<Value*>(object); });
        }

        // One with its type's defaults. Empty, and logged, for a type that can't be made.
        [[nodiscard]] static AnyValue New(const TypeInfo& type);

        // Empty for an empty pointer, and logged for a type that can't be copied
        [[nodiscard]] static AnyValue CopyOf(ConstAnyPtr object);

        explicit operator bool() const { return m_object != nullptr; }
        [[nodiscard]] const TypeInfo* Type() const { return m_object ? m_type : nullptr; }

        [[nodiscard]] ConstAnyPtr View() const { return m_object ? ConstAnyPtr(m_type, m_object.get()) : ConstAnyPtr(); }

        // Changes the value through a pointer that only lasts for the call
        template <typename Change>
        void Patch(Change&& change)
        {
            if (m_object)
                std::forward<Change>(change)(MutAnyPtr(m_type, m_object.get()));
        }

        // The value if it is a T, and null if it is of another type or empty
        template <typename T>
        [[nodiscard]] T* TryAs() { return m_object ? MutAnyPtr(m_type, m_object.get()).TryAs<T>() : nullptr; }

        template <typename T>
        [[nodiscard]] const T* TryAs() const { return View().TryAs<T>(); }
    private:
        friend struct ErasedAccess;

        using Deleter = void (*)(void* object);

        AnyValue(const TypeInfo& type, void* object, Deleter deleter) : m_type(&type), m_object(object, deleter) {}

        const TypeInfo* m_type = nullptr;
        std::unique_ptr<void, Deleter> m_object{ nullptr, nullptr };
    };
}

#include "crimson/types/type_info.hpp"
