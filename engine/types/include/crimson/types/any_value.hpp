#pragma once
#include <type_traits>
#include <utility>

#include <entt/core/any.hpp>

#include "crimson/types/any_ptr.hpp"

namespace crimson
{
    namespace detail
    {
        // Logs that a value of the type couldn't be copied, as it can't be
        void LogUncopyable(const TypeInfo& type);
    }

    // A value of a described type that it owns, to keep and pass on where the type isn't known: the settings of an import,
    // an asset as it was before an edit. It is made from a known type only, or by the type's value hooks, so what it holds is
    // what its type says. Empty until it is.
    class AnyValue
    {
    public:
        AnyValue() = default;

        AnyValue(const AnyValue& other) : m_type(other.m_type), m_value(other.m_value) { CheckCopy(other); }
        AnyValue(AnyValue&&) noexcept = default;

        AnyValue& operator=(const AnyValue& other)
        {
            if (this != &other)
            {
                m_type = other.m_type;
                m_value = other.m_value;
                CheckCopy(other);
            }

            return *this;
        }

        AnyValue& operator=(AnyValue&&) noexcept = default;

        template <typename T> requires Described<std::remove_cvref_t<T>>
        [[nodiscard]] static AnyValue Of(T&& value)
        {
            using Value = std::remove_cvref_t<T>;

            AnyValue result;
            result.m_type = &TypeOf<Value>();
            result.m_value.template emplace<Value>(std::forward<T>(value));
            return result;
        }

        explicit operator bool() const { return m_value.has_value(); }
        [[nodiscard]] const TypeInfo* Type() const { return m_value.has_value() ? m_type : nullptr; }

        [[nodiscard]] ConstAnyPtr View() const
        {
            return m_value.has_value() ? detail::ErasedAccess::Make(*m_type, m_value.data()) : ConstAnyPtr();
        }

        // Changes the value through a pointer that only lasts for the call
        template <typename Change>
        void Patch(Change&& change)
        {
            if (m_value.has_value())
                std::forward<Change>(change)(detail::ErasedAccess::Make(*m_type, m_value.data()));
        }

        // The value if it is a T, and null if it is of another type or empty
        template <typename T>
        [[nodiscard]] T* TryAs()
        {
            return m_value.has_value() && m_type == &TypeOf<T>() ? static_cast<T*>(m_value.data()) : nullptr;
        }

        template <typename T>
        [[nodiscard]] const T* TryAs() const
        {
            return m_value.has_value() && m_type == &TypeOf<T>() ? static_cast<const T*>(m_value.data()) : nullptr;
        }
    private:
        friend struct detail::ErasedAccess;

        // A copy of a type that can't be copied is empty, which is also no type
        void CheckCopy(const AnyValue& other)
        {
            if (other.m_value.has_value() && !m_value.has_value())
            {
                detail::LogUncopyable(*other.m_type);
                m_type = nullptr;
            }
        }

        const TypeInfo* m_type = nullptr;
        entt::any m_value;
    };

    template <typename T>
    AnyValue detail::ErasedAccess::MakeValue(const TypeInfo& type, T&& value)
    {
        AnyValue result;
        result.m_type = &type;
        result.m_value.template emplace<std::remove_cvref_t<T>>(std::forward<T>(value));
        return result;
    }
}

#include "crimson/types/facet_table.hpp"
