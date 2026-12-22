#include "crimson/types/type_info.hpp"

#include <algorithm>
#include <cstdlib>
#include <mutex>

#include "crimson/core/log.hpp"

namespace crimson
{
    MutAnyPtr FieldInfo::In(MutAnyPtr target) const
    {
        const void* object = ErasedAccess::Data(target, *Owner);
        return object ? ErasedAccess::Writable(ErasedAccess::Make(*Type, m_locate(object))) : MutAnyPtr();
    }

    ConstAnyPtr FieldInfo::In(ConstAnyPtr target) const
    {
        const void* object = ErasedAccess::Data(target, *Owner);
        return object ? ErasedAccess::Make(*Type, m_locate(object)) : ConstAnyPtr();
    }

    bool FieldInfo::Read(const nlohmann::ordered_json& json, MutAnyPtr target, const FieldReadContext& context) const
    {
        const MutAnyPtr value = In(target);
        return value && Type->Json->Read(json, value, context);
    }

    std::optional<nlohmann::ordered_json> FieldInfo::Write(ConstAnyPtr target, ConstAnyPtr document) const
    {
        const ConstAnyPtr value = In(target);
        if (!value)
            return std::nullopt;

        return Type->Json->Write(value, document);
    }

    bool FieldInfo::Equal(ConstAnyPtr a, ConstAnyPtr b) const
    {
        const ConstAnyPtr x = In(a);
        const ConstAnyPtr y = In(b);
        return x && y && Type->Value && Type->Value->Equal(x, y);
    }

    const FieldInfo* TypeInfo::FindField(std::string_view key) const
    {
        const auto found = std::ranges::find(Fields, key, &FieldInfo::Key);
        return found != Fields.end() ? &*found : nullptr;
    }

    bool TypeInfo::FieldsEqual(ConstAnyPtr a, ConstAnyPtr b) const
    {
        return std::ranges::all_of(Fields, [&](const FieldInfo& field) { return field.Equal(a, b); });
    }

    namespace detail
    {
        static std::string_view NameOf(const TypeInfo* type)
        {
            return type ? std::string_view(type->Name) : std::string_view("no type");
        }

        void LogTypeMismatch(const TypeInfo* have, const TypeInfo& expected)
        {
            LOG_ERROR("[Types] A {} was given where a {} is needed", NameOf(have), expected.Name);
        }

        void AbortTypeMismatch(const TypeInfo* have, const TypeInfo& expected)
        {
            LogTypeMismatch(have, expected);
            std::abort();
        }

        void LogUncopyable(const TypeInfo& type)
        {
            LOG_ERROR("[Types] A {} can't be copied", type.Name);
        }

        const TypeInfo& Resolve(TypeSlot& slot, void (*describe)(TypeInfo& info))
        {
            if (slot.Described.load(std::memory_order_acquire))
                return *slot.Info;

            // One lock for all types, which a description takes again for the types it refers to, and which keeps another
            // thread from seeing a type that is half described
            static std::recursive_mutex mutex;
            const std::lock_guard lock(mutex);

            if (!slot.Info)
            {
                // Never freed, so the address of a type's info is good for the whole program
                slot.Info = new TypeInfo;
                describe(*slot.Info);
                slot.Described.store(true, std::memory_order_release);
            }

            return *slot.Info;
        }
    }
}
