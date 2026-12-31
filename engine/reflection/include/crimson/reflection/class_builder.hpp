#pragma once
#include <concepts>
#include <string_view>
#include <type_traits>

#include "crimson/reflection/type_info.hpp"

namespace crimson
{
    // The need that a member stands for: a pointer that is filled with an object of its type, or emptied
    template <typename T, typename S, typename Owner> requires std::derived_from<T, Owner> && Described<std::remove_const_t<S>>
    [[nodiscard]] NeedInfo NeedOf(S* Owner::* member, NeedFrom from)
    {
        return { &TypeOf<std::remove_const_t<S>>(), from, [member](void* object, void* value)
        {
            static_cast<T*>(object)->*member = static_cast<std::remove_const_t<S>*>(value);
        } };
    }

    // Describes a class whose objects a running scope has (ScopeContents::Add), and what each of them is given:
    //
    //   void Describe(ClassBuilder<WaveSpawner>& waves)
    //   {
    //       waves.Named("Wave Spawner").Inject(&WaveSpawner::m_spawner).Inject(&WaveSpawner::m_health);
    //   }
    //
    // One that isn't given anything can be described with a TypeBuilder just as well.
    template <typename T>
    class ClassBuilder
    {
    public:
        explicit ClassBuilder(TypeInfo& type) : m_type(type) {}

        // What logs call it. No file has one, so it needs no id.
        ClassBuilder& Named(std::string_view name)
        {
            m_type.Name = name;
            return *this;
        }

        // The member gets the object of its type from the nearest scope that has one, before OnCreated
        template <typename S, typename Owner>
        ClassBuilder& Inject(S* Owner::* member)
        {
            m_type.Needs.push_back(NeedOf<T>(member, NeedFrom::Scope));
            return *this;
        }
    private:
        TypeInfo& m_type;
    };

    template <typename T> requires requires(ClassBuilder<T>& type) { Describe(type); }
    void Fill(TypeInfo& info, std::type_identity<T>)
    {
        ClassBuilder<T> builder(info);
        Describe(builder);
    }
}
