#pragma once
#include <concepts>
#include <memory>
#include <type_traits>
#include <utility>

#include <entt/core/type_info.hpp>

#include "crimson/scene/component_id.hpp"
#include "crimson/scene/code_component.hpp"
#include "crimson/reflection/class_builder.hpp"
#include "crimson/reflection/erased_access.hpp"

namespace crimson
{
    // What the builders of the classes on entities share: the exported fields, which are saved and shown in the Inspector.
    //
    // What T has to be is asked of the constructors, as a class can name its builder in a friend before it is complete.
    template <typename T, typename Self>
    class CodeComponentBuilder : public FieldsBuilder<T, Self>
    {
    protected:
        explicit CodeComponentBuilder(TypeInfo& type) requires std::derived_from<T, CodeComponent> && std::default_initializable<T>
            : FieldsBuilder<T, Self>(type)
        {
            type.MakeRole<CodeComponentInfo>().Setup(entt::type_hash<T>::value(), []
            {
                auto made = std::make_unique<T>();
                T* object = made.get();
                return StoredCodeComponent{ std::move(made), object };
            });

            // The editor's edits, undo and clipboard have one of its own, with the exported fields
            const auto make = [&type]
            {
                return ErasedAccess::Own(type, new T(), [](void* object) { delete static_cast<T*>(object); });
            };

            type.Object = ObjectOps{
                .New = make,
                .Clone = [make](ConstAnyPtr object)
                {
                    AnyValue copy = make();
                    copy.Patch([&](MutAnyPtr to) { AssignExported(to, object); });
                    return copy;
                },
                .Assign = AssignExported };
        }
    };

    // Describes a behaviour, which is on an entity:
    //
    //   void Describe(BehaviourBuilder<Turret>& turret)
    //   {
    //       turret.Named("turret", "Turret")
    //           .Export("range", &Turret::Range).Range(1.0f, 50.0f)
    //           .Inject(&Turret::m_physics)
    //           .Require(&Turret::m_transform);
    //   }
    template <typename T>
    class BehaviourBuilder : public CodeComponentBuilder<T, BehaviourBuilder<T>>
    {
    public:
        explicit BehaviourBuilder(TypeInfo& type) requires std::derived_from<T, CodeComponent> : CodeComponentBuilder<T, BehaviourBuilder<T>>(type) {}

        // The member gets the object of its type from the nearest scope that has one, before OnCreated
        template <typename S, typename Owner>
        BehaviourBuilder& Inject(S* Owner::* member)
        {
            this->m_type.Needs.push_back(NeedOf<T>(member, NeedFrom::Scope));
            return *this;
        }

        // The member gets the other object on its own entity, which has to have it, and can't lose it while it has this
        template <std::derived_from<CodeComponent> S, typename Owner>
        BehaviourBuilder& Require(S* Owner::* member)
        {
            this->m_type.Needs.push_back(NeedOf<T>(member, NeedFrom::Entity));
            return *this;
        }

        // The same for a component that is plain data, which moves in memory, so the member is its id
        template <AuthoredComponent S, typename Owner> requires std::derived_from<T, Owner>
        BehaviourBuilder& Require(ComponentID<S> Owner::* member)
        {
            this->m_type.Needs.push_back({ &TypeOf<S>(), NeedFrom::Entity, [member](void* object, void* id)
            {
                static_cast<T*>(object)->*member = ComponentID<S>(id ? *static_cast<const EntityID*>(id) : EntityID{});
            } });
            return *this;
        }
    };

    template <typename T> requires requires(BehaviourBuilder<T>& type) { Describe(type); }
    void Fill(TypeInfo& info, std::type_identity<T>)
    {
        BehaviourBuilder<T> builder(info);
        Describe(builder);
    }
}
