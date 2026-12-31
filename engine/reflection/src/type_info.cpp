#include "crimson/reflection/type_info.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <mutex>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "crimson/core/color.hpp"
#include "crimson/core/log.hpp"
#include "crimson/reflection/erased_access.hpp"
#include "crimson/reflection/value_types.hpp"

namespace crimson
{
#ifdef CRIMSON_EDITOR
    // "innerCone" is shown as "Inner Cone"
    static std::string LabelOf(std::string_view key)
    {
        std::string label;

        for (const char letter : key)
        {
            const bool upper = std::isupper(static_cast<unsigned char>(letter));
            if (upper && !label.empty())
                label += ' ';

            label += label.empty() ? static_cast<char>(std::toupper(static_cast<unsigned char>(letter))) : letter;
        }

        return label;
    }
#endif

    FieldInfo::FieldInfo(std::string key, const TypeInfo& owner, const TypeInfo& type, FindValue find)
        : Key(std::move(key)), Owner(&owner), Type(&type), m_find(std::move(find))
    {
#ifdef CRIMSON_EDITOR
        Hints.Label = LabelOf(Key);
#endif
    }

    MutAnyPtr FieldInfo::In(MutAnyPtr target) const
    {
        void* object = ErasedAccess::Data(target, *Owner);
        return object ? ErasedAccess::Make(*Type, m_find(object)) : MutAnyPtr();
    }

    ConstAnyPtr FieldInfo::In(ConstAnyPtr target) const
    {
        const void* object = ErasedAccess::Data(target, *Owner);
        return object ? ConstAnyPtr(ErasedAccess::Make(*Type, m_find(const_cast<void*>(object)))) : ConstAnyPtr();
    }

    const FieldInfo* TypeInfo::FindField(std::string_view key) const
    {
        const auto found = std::ranges::find(Fields, key, &FieldInfo::Key);
        return found != Fields.end() ? &*found : nullptr;
    }

    const TypeInfo& ElementOf(const TypeInfo& type)
    {
        const TypeInfo* element = type.Kind == ValueKind::List ? type.List.Element : type.Map.Element;
        return element ? ElementOf(*element) : type;
    }

    bool Equal(ConstAnyPtr a, ConstAnyPtr b)
    {
        if (!a || !b)
            return false;

        const TypeInfo& type = *a.Type();
        if (b.Type() != &type)
        {
            detail::LogTypeMismatch(b.Type(), type);
            return false;
        }

        switch (type.Kind)
        {
            case ValueKind::Bool:     return a.As<bool>() == b.As<bool>();
            case ValueKind::Int:      return a.As<int32_t>() == b.As<int32_t>();
            case ValueKind::Float:    return a.As<float>() == b.As<float>();
            case ValueKind::Vec3:     return a.As<glm::vec3>() == b.As<glm::vec3>();
            case ValueKind::Vec4:     return a.As<glm::vec4>() == b.As<glm::vec4>();
            case ValueKind::Rotation: return a.As<glm::quat>() == b.As<glm::quat>();
            case ValueKind::Color:    return a.As<Color>() == b.As<Color>();
            case ValueKind::String:   return a.As<std::string>() == b.As<std::string>();
            case ValueKind::Enum:     return type.Enum.Get(a) == type.Enum.Get(b);
            case ValueKind::Asset:    return type.AssetId.Get(a) == type.AssetId.Get(b);
            case ValueKind::Entity:   return type.EntityId.Get(a) == type.EntityId.Get(b);
            case ValueKind::Action:   return type.ActionId.Get(a) == type.ActionId.Get(b);
            case ValueKind::Layer:    return a.As<CollisionLayerID>() == b.As<CollisionLayerID>();
            case ValueKind::Struct:
                return std::ranges::all_of(type.Fields, [&](const FieldInfo& field) { return Equal(field.In(a), field.In(b)); });
            case ValueKind::List:
            {
                const size_t size = type.List.Size(a);
                if (type.List.Size(b) != size)
                    return false;

                for (size_t index = 0; index < size; ++index)
                {
                    if (!Equal(type.List.At(a, index), type.List.At(b, index)))
                        return false;
                }

                return true;
            }
            case ValueKind::Map:
            {
                const std::vector<std::string> keys = type.Map.Keys(a);
                return keys == type.Map.Keys(b)
                    && std::ranges::all_of(keys, [&](const std::string& key) { return Equal(type.Map.Find(a, key), type.Map.Find(b, key)); });
            }
        }

        return false;
    }

    void ForEachSingle(ConstAnyPtr value, const std::function<void(ConstAnyPtr)>& visit)
    {
        if (!value)
            return;

        const TypeInfo& type = *value.Type();

        switch (type.Kind)
        {
            case ValueKind::Bool:
            case ValueKind::Int:
            case ValueKind::Float:
            case ValueKind::Vec3:
            case ValueKind::Vec4:
            case ValueKind::Rotation:
            case ValueKind::Color:
            case ValueKind::String:
            case ValueKind::Enum:
            case ValueKind::Asset:
            case ValueKind::Entity:
            case ValueKind::Action:
            case ValueKind::Layer:
                visit(value);
                break;
            case ValueKind::Struct:
                for (const FieldInfo& field : type.Fields)
                    ForEachSingle(field.In(value), visit);
                break;
            case ValueKind::List:
                for (size_t index = 0; index < type.List.Size(value); ++index)
                    ForEachSingle(type.List.At(value, index), visit);
                break;
            case ValueKind::Map:
                for (const std::string& key : type.Map.Keys(value))
                    ForEachSingle(type.Map.Find(value, key), visit);
                break;
        }
    }

    void ForEachSingle(MutAnyPtr value, const std::function<void(MutAnyPtr)>& visit)
    {
        if (!value)
            return;

        const TypeInfo& type = *value.Type();

        switch (type.Kind)
        {
            case ValueKind::Bool:
            case ValueKind::Int:
            case ValueKind::Float:
            case ValueKind::Vec3:
            case ValueKind::Vec4:
            case ValueKind::Rotation:
            case ValueKind::Color:
            case ValueKind::String:
            case ValueKind::Enum:
            case ValueKind::Asset:
            case ValueKind::Entity:
            case ValueKind::Action:
            case ValueKind::Layer:
                visit(value);
                break;
            case ValueKind::Struct:
                for (const FieldInfo& field : type.Fields)
                    ForEachSingle(field.In(value), visit);
                break;
            case ValueKind::List:
                for (size_t index = 0; index < type.List.Size(value); ++index)
                    ForEachSingle(type.List.MutableAt(value, index), visit);
                break;
            case ValueKind::Map:
                for (const std::string& key : type.Map.Keys(value))
                    ForEachSingle(type.Map.Insert(value, key), visit);
                break;
        }
    }

    namespace detail
    {
        static std::string_view NameOf(const TypeInfo* type)
        {
            if (!type)
                return "no type";

            return type->Name.empty() ? std::string_view("struct without a name") : std::string_view(type->Name);
        }

        void LogTypeMismatch(const TypeInfo* have, const TypeInfo& expected)
        {
            LOG_ERROR("[Types] A {} was given where a {} is needed", NameOf(have), NameOf(&expected));
        }

        void AbortTypeMismatch(const TypeInfo* have, const TypeInfo& expected)
        {
            LogTypeMismatch(have, expected);
            std::abort();
        }

        const TypeInfo& Resolve(TypeSlot& slot, void (*fill)(TypeInfo& info))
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
                fill(*slot.Info);
                slot.Described.store(true, std::memory_order_release);
            }

            return *slot.Info;
        }
    }
}
