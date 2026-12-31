#pragma once
#include "crimson/reflection/any_ptr.hpp"
#include "crimson/reflection/any_value.hpp"

namespace crimson
{
    // The only way to a raw object, for the types library itself and for what makes types at runtime, like a script engine,
    // whose objects have no C++ type to name. Everything else works through ConstAnyPtr, MutAnyPtr and AnyValue.
    struct ErasedAccess
    {
        static ConstAnyPtr Make(const TypeInfo& type, const void* object) { return object ? ConstAnyPtr(&type, object) : ConstAnyPtr(); }
        static MutAnyPtr Make(const TypeInfo& type, void* object) { return object ? MutAnyPtr(&type, object) : MutAnyPtr(); }

        // The object, if it is of the expected type, and null and logged if it isn't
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

        // A value that owns an object of the type that was made elsewhere, and frees it with the deleter. The deleter only gets
        // the object, so one that needs its type has to find it in there.
        static AnyValue Own(const TypeInfo& type, void* object, void (*deleter)(void* object)) { return AnyValue(type, object, deleter); }
    };
}
