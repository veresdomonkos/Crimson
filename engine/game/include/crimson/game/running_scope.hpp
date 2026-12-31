#pragma once
#include <memory>
#include <vector>

#include <entt/entity/registry.hpp>

#include "crimson/game/callbacks.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/reflection/any_ptr.hpp"
#include "crimson/reflection/type_info.hpp"

namespace crimson
{
    class Scope;

    // Marks the entities of a scope in its set
    struct InScope {};

    // What a scope has of one object
    struct Injectable
    {
        MutAnyPtr InjectedAs; // what a need of its type gets: the interface, for one that was added under it
        MutAnyPtr Object;     // the object as its own class
        std::unique_ptr<void, void (*)(void*)> Owner{ nullptr, nullptr }; // deletes it as its class, null for someone else's
        Callbacks* Calls = nullptr;  // null for a plain class
    };

    // The inside of one scope of a running scene: its objects, and the one above it, where what it doesn't have is looked for.
    // Configure adds to it through a ScopeContents.
    class RunningScope
    {
    public:
        // Null above for the one of the whole scene, which no Scope configures
        RunningScope(RunningScope* above, Entity top, const Scope* from = nullptr) : m_above(above), m_top(top), m_from(from) {}

        // The last added first
        ~RunningScope();

        RunningScope(const RunningScope&) = delete;
        RunningScope& operator=(const RunningScope&) = delete;

        // A second one of the type is an error. It is made, but not found.
        void Put(Injectable object);

        // Lets go of what is someone else's and goes away
        void Forget(const MutAnyPtr& object);

        // Whether it has one itself
        [[nodiscard]] bool Has(const TypeInfo& type) const;

        // Here, or else the nearest one above. Null if there is none.
        [[nodiscard]] const Injectable* Find(const TypeInfo& type) const;

        [[nodiscard]] Entity Top() const { return m_top; }
        [[nodiscard]] const Scope* From() const { return m_from; }
        [[nodiscard]] RunningScope* Above() const { return m_above; }
        void SetAbove(RunningScope& above) { m_above = &above; }

        [[nodiscard]] const std::vector<Injectable>& Objects() const { return m_objects; }

        // The entities at and under the top, which is kept from the first time it is asked for. Null for the whole scene, which
        // needs none.
        [[nodiscard]] const entt::storage<InScope>* Members();

        // An entity came here or left, which the ones above have to know too
        void Enter(entt::entity entity);
        void Leave(entt::entity entity);
    private:
        void AddMembers(entt::entity entity);
    private:
        RunningScope* m_above;
        Entity m_top;
        const Scope* m_from;
        std::vector<Injectable> m_objects;
        std::unique_ptr<entt::storage<InScope>> m_members;
    };

    // An engine's object that works on the part of the scene that its scope covers, and is told which when it is added
    class Scoped
    {
    public:
        virtual void Attach(RunningScope& scope) = 0;
    protected:
        ~Scoped() = default;
    };
}
