#pragma once
#include <concepts>
#include <memory>
#include <type_traits>
#include <utility>

#include "crimson/core/log.hpp"
#include "crimson/game/behaviour.hpp"
#include "crimson/game/running_scope.hpp"
#include "crimson/game/message.hpp"
#include "crimson/scene/behaviour_builder.hpp"
#include "crimson/scene/component_id.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/scene/code_component.hpp"
#include "crimson/reflection/any_ptr.hpp"

namespace crimson
{
    template <typename T>
    inline constexpr bool kIsComponentID = false;

    template <typename T>
    inline constexpr bool kIsComponentID<ComponentID<T>> = true;

    // Adds to a scope what is in it, which its objects and the behaviours under it then inject. What they get follows from the type
    // alone, so a scope has one of each. The order doesn't matter: what is injected starts first.
    class ScopeContents
    {
    public:
        explicit ScopeContents(RunningScope& scope) : m_scope(scope) {}

        // A new T, which goes away with the scope. An EntryPoint is called.
        template <Described T, typename... Args> requires (!std::derived_from<T, CodeComponent>)
        T& Add(Args&&... args) { return AddAs<T, T>(std::forward<Args>(args)...); }

        // The same, which is injected as the interface that it implements, and not as itself
        template <Described Interface, Described T, typename... Args> requires std::derived_from<T, Interface>
        T& AddAs(Args&&... args)
        {
            auto made = std::make_unique<T>(std::forward<Args>(args)...);
            T& object = *made;

            Callbacks* calls = nullptr;
            if constexpr (std::derived_from<T, Callbacks>)
                calls = &object;
            if constexpr (std::derived_from<T, Scoped>)
                static_cast<Scoped&>(object).Attach(m_scope);

            m_scope.Put({ MutAnyPtr(static_cast<Interface*>(&object)), MutAnyPtr(&object),
                          { made.release(), [](void* owned) { delete static_cast<T*>(owned); } }, calls });
            return object;
        }

        // A behaviour that is on an entity, usually one picked in an exported field of the scope
        template <std::derived_from<Behaviour> T>
        void Add(ComponentID<T> behaviour)
        {
            const Entity entity = m_scope.Top().GetEntities()->FindEntity(behaviour);
            if (entity && !entity.Has<LeavingComponent>() && !entity.GetEntities()->IsRemoving(entity.GetRaw(), TypeOf<T>()))
                Add(entity.Get<T>());
            else
                LOG_ERROR("[Game] A scope can't add the {} it names, as there is none", TypeOf<T>().Name);
        }

        // Someone else's object, which has to outlive the scope unless it is a behaviour
        template <Described T> requires (!kIsComponentID<T>)
        void Add(T& object) { m_scope.Put({ MutAnyPtr(&object), MutAnyPtr(&object) }); }

        // A message for everything under the scope, with the Publisher and the Subscriber of it
        template <typename T>
        void AddMessage()
        {
            const auto event = std::make_shared<Event<T>>();
            Add<Publisher<T>>(event);
            Add<Subscriber<T>>(event);
        }
    private:
        RunningScope& m_scope;
    };

    // Says what there is at and under its entity while the scene runs: it is put on the entity like a component, and is described
    // with a ScopeBuilder. What a scope doesn't have is looked for in the next one above, so the nearest wins, and scopes next to
    // each other don't see each other's.
    //
    //   void ArenaScope::Configure(ScopeContents& contents)
    //   {
    //       contents.Add<PlayerHealth>();
    //       contents.Add<WaveSpawner>();
    //       contents.Add(m_healthBar);
    //   }
    class Scope : public CodeComponent
    {
    public:
        // Once, when its entity comes into a running scene, before anything in it is created
        virtual void Configure(ScopeContents& contents) = 0;
    };

    // Describes a Scope, with the fields that are saved and shown in the Inspector
    template <typename T>
    class ScopeBuilder : public CodeComponentBuilder<T, ScopeBuilder<T>>
    {
    public:
        explicit ScopeBuilder(TypeInfo& type) requires std::derived_from<T, Scope> : CodeComponentBuilder<T, ScopeBuilder<T>>(type) {}
    };

    template <typename T> requires requires(ScopeBuilder<T>& type) { Describe(type); }
    void Fill(TypeInfo& info, std::type_identity<T>)
    {
        ScopeBuilder<T> builder(info);
        Describe(builder);
    }
}
