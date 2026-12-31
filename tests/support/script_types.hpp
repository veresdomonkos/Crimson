#pragma once
#include <concepts>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <entt/core/hashed_string.hpp>
#include <entt/entity/registry.hpp>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/reflection/erased_access.hpp>
#include <crimson/reflection/type_builder.hpp>
#include <crimson/reflection/type_registry.hpp>

// Types as a script engine would make them: no C++ type stands for one, its objects are the engine's own, and each value of an
// object is behind a pointer. What the type system does with one goes through the same functions as for a C++ type.

namespace crimson::tests
{
    // An object of any script class. Each value is allocated on its own, so where one is can't be told from the object's address.
    struct ScriptObject
    {
        std::vector<AnyValue> Slots;
    };

    // The script engine's own list, which is no std::vector of what it holds
    struct ScriptList
    {
        std::vector<std::unique_ptr<AnyValue>> Items;
    };

    // The script engine's own handle to a component, which finds it by its entity's id
    struct ScriptReference
    {
        EntityID Entity;
    };

    // A field of a script class, with the value it starts as, which also says its type
    struct ScriptField
    {
        template <Serializable V>
        ScriptField(std::string key, std::string label, V initial, FieldHints hints = {})
            : ScriptField(std::move(key), std::move(label), AnyValue::Of(std::move(initial)), std::move(hints))
        {
        }

        ScriptField(std::string key, std::string label, AnyValue initial, FieldHints hints = {})
            : Key(std::move(key)), Initial(std::move(initial)), Hints(std::move(hints))
        {
            Hints.Label = std::move(label);
        }

        std::string Key;
        AnyValue Initial;
        FieldHints Hints;
    };

    namespace script
    {
        template <typename Object>
        void Free(void* object)
        {
            delete static_cast<Object*>(object);
        }

        // Only what is an object of a script class or a script list gets here, as only their types have these functions
        template <typename Object, typename Pointer>
        auto& Get(Pointer pointer)
        {
            return *static_cast<std::conditional_t<std::same_as<Pointer, ConstAnyPtr>, const Object*, Object*>>(ErasedAccess::Data(pointer, *pointer.Type()));
        }

        // The type as a script class with the fields, in an object that has a slot for each
        inline void DescribeStruct(TypeInfo& type, std::vector<ScriptField> fields)
        {
            ScriptObject defaults;
            RuntimeStructBuilder builder(type);

            for (ScriptField& field : fields)
            {
                const size_t slot = defaults.Slots.size();

                builder.Export(std::move(field.Key), *field.Initial.Type(), [slot](void* owner)
                {
                    void* value = nullptr;
                    static_cast<ScriptObject*>(owner)->Slots[slot].Patch([&](MutAnyPtr found) { value = ErasedAccess::Data(found, *found.Type()); });
                    return value;
                });

                type.Fields.back().Hints = std::move(field.Hints);
                defaults.Slots.push_back(std::move(field.Initial));
            }

            type.Object = ObjectOps{
                .New = [&type, defaults = std::move(defaults)] { return ErasedAccess::Own(type, new ScriptObject(defaults), Free<ScriptObject>); },
                .Clone = [&type](ConstAnyPtr object) { return ErasedAccess::Own(type, new ScriptObject(Get<ScriptObject>(object)), Free<ScriptObject>); },
                .Assign = [](MutAnyPtr to, ConstAnyPtr from) { Get<ScriptObject>(to) = Get<ScriptObject>(from); } };
        }

        // The type as a script list of the element
        inline void DescribeList(TypeInfo& type, const TypeInfo& element)
        {
            type.Kind = ValueKind::List;

            type.List = ListAccess{
                .Element = &element,
                .Size = [](ConstAnyPtr list) { return Get<ScriptList>(list).Items.size(); },
                .At = [](ConstAnyPtr list, size_t index) { return Get<ScriptList>(list).Items[index]->View(); },
                .MutableAt = [](MutAnyPtr list, size_t index)
                {
                    MutAnyPtr item;
                    Get<ScriptList>(list).Items[index]->Patch([&](MutAnyPtr found) { item = found; });
                    return item;
                },
                .Resize = [](MutAnyPtr list, size_t size)
                {
                    auto& items = Get<ScriptList>(list).Items;
                    const size_t before = items.size();
                    items.resize(size);

                    for (size_t index = before; index < size; ++index)
                        items[index] = std::make_unique<AnyValue>(AnyValue::New(*list.Type()->List.Element));
                } };

            const auto assign = [](ScriptList& to, const ScriptList& from)
            {
                to.Items.clear();
                for (const auto& item : from.Items)
                    to.Items.push_back(std::make_unique<AnyValue>(*item));
            };

            type.Object = ObjectOps{
                .New = [&type] { return ErasedAccess::Own(type, new ScriptList, Free<ScriptList>); },
                .Clone = [&type, assign](ConstAnyPtr object)
                {
                    auto copy = std::make_unique<ScriptList>();
                    assign(*copy, Get<ScriptList>(object));
                    return ErasedAccess::Own(type, copy.release(), Free<ScriptList>);
                },
                .Assign = [assign](MutAnyPtr to, ConstAnyPtr from) { assign(Get<ScriptList>(to), Get<ScriptList>(from)); } };
        }

        // The type as a script handle to the component, which can be one of a script too
        inline void DescribeReference(TypeInfo& type, const TypeInfo& component)
        {
            type.Kind = ValueKind::Entity;

            type.EntityId = EntityIdAccess{
                .Refers = &component,
                .Get = [](ConstAnyPtr value) { return Get<ScriptReference>(value).Entity; },
                .Set = [](MutAnyPtr value, EntityID entity) { Get<ScriptReference>(value).Entity = entity; } };

            type.Object = ObjectOps{
                .New = [&type] { return ErasedAccess::Own(type, new ScriptReference, Free<ScriptReference>); },
                .Clone = [&type](ConstAnyPtr object) { return ErasedAccess::Own(type, new ScriptReference(Get<ScriptReference>(object)), Free<ScriptReference>); },
                .Assign = [](MutAnyPtr to, ConstAnyPtr from) { Get<ScriptReference>(to) = Get<ScriptReference>(from); } };
        }

        // Makes the type a component, which an entity has a value of in a pool that is named after the type's id
        inline void MakeComponent(TypeInfo& type)
        {
            const entt::id_type pool = entt::hashed_string::value(type.Id.c_str());

            ComponentInfo& component = type.MakeRole<ComponentInfo>();

            struct Going {};
            const entt::id_type going = entt::hashed_string::value((type.Id + ".removing").c_str());
            component.MarkRemoving = [going](entt::registry& registry, entt::entity entity, bool removing)
            {
                if (removing)
                    registry.storage<Going>(going).emplace(entity);
                else
                    registry.storage<Going>(going).remove(entity);
            };
            component.IsRemoving = [going](const entt::registry& registry, entt::entity entity)
            {
                const auto* marks = registry.storage<Going>(going);
                return marks && marks->contains(entity);
            };

            component.Add = [pool, &type](entt::registry& registry, entt::entity entity) { registry.storage<AnyValue>(pool).emplace(entity, AnyValue::New(type)); };
            component.Remove = [pool](entt::registry& registry, entt::entity entity) { registry.storage<AnyValue>(pool).remove(entity); };

            component.Find = [pool](const entt::registry& registry, entt::entity entity)
            {
                const auto* values = registry.storage<AnyValue>(pool);
                return values && values->contains(entity) ? values->get(entity).View() : ConstAnyPtr();
            };

            component.Patch = [pool](entt::registry& registry, entt::entity entity, const std::function<void(MutAnyPtr)>& change)
            {
                registry.storage<AnyValue>(pool).patch(entity, [&](AnyValue& value) { value.Patch(change); });
            };

            component.Copy = [pool](const entt::registry& from, entt::entity source, entt::registry& to, entt::entity target)
            {
                const auto* values = from.storage<AnyValue>(pool);
                if (!values || !values->contains(source))
                    return;

                AnyValue copy = values->get(source);
                auto& targets = to.storage<AnyValue>(pool);

                if (targets.contains(target))
                    targets.get(target) = std::move(copy);
                else
                    targets.emplace(target, std::move(copy));
            };
        }
    }

    // A script class, which a field of another one can be. Null if the id is refused.
    inline const TypeInfo* RegisterScriptStruct(TypeRegistry& types, std::string id, std::string name, std::vector<ScriptField> fields)
    {
        TypeInfo* type = types.RegisterRuntimeType(std::move(id), std::move(name));
        if (type)
            script::DescribeStruct(*type, std::move(fields));

        return type;
    }

    inline const TypeInfo* RegisterScriptList(TypeRegistry& types, std::string id, std::string name, const TypeInfo& element)
    {
        TypeInfo* type = types.RegisterRuntimeType(std::move(id), std::move(name));
        if (type)
            script::DescribeList(*type, element);

        return type;
    }

    inline const TypeInfo* RegisterScriptReference(TypeRegistry& types, std::string id, std::string name, const TypeInfo& component)
    {
        TypeInfo* type = types.RegisterRuntimeType(std::move(id), std::move(name));
        if (type)
            script::DescribeReference(*type, component);

        return type;
    }

    inline const TypeInfo* RegisterScriptComponent(TypeRegistry& types, std::string id, std::string name, std::vector<ScriptField> fields)
    {
        TypeInfo* type = types.RegisterRuntimeType(std::move(id), std::move(name));
        if (type)
        {
            script::DescribeStruct(*type, std::move(fields));
            script::MakeComponent(*type);
        }

        return type;
    }

    // The value of a field of a script component an entity has
    template <typename V>
    const V& ScriptValue(ConstEntity entity, const TypeInfo& type, std::string_view key)
    {
        const FieldInfo* field = type.FindField(key);
        REQUIRE(field);

        const V* value = field->In(entity.Find(type)).TryAs<V>();
        REQUIRE(value);
        return *value;
    }

    // Sets it through the entity's Patch
    template <typename V>
    void SetScriptValue(Entity entity, const TypeInfo& type, std::string_view key, V value)
    {
        const FieldInfo* field = type.FindField(key);
        REQUIRE(field);

        entity.Patch(type, [&](MutAnyPtr component) { field->In(component).As<V>() = std::move(value); });
    }
}
