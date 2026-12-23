#pragma once
#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>

#include "crimson/runtime/system.hpp"
#include "crimson/types/type_info.hpp"

namespace crimson
{
    class Game;
    struct SystemRun;

    // What there is and what runs at one place of a running scene: services, which are objects found by their type, and
    // systems, which work on what is at and under its top entity. What it doesn't have is looked for in the scope above.
    //
    // A Game makes the scopes (Game::AddScope), and one goes away with its top entity.
    class Scope
    {
    public:
        // What is below goes first, then its systems stop, and then its services go, the last added first. A service can't use
        // the scene in its destructor, as the entities are gone or going.
        ~Scope();

        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

        // Makes a service, which goes away with the scope. If the scope has one of the type already, none is made, with an error,
        // and that one is given back.
        template <Described T, typename... Args>
        T& AddService(Args&&... args)
        {
            if (!Refuses(TypeOf<T>()))
                AddService(TypeOf<T>(), std::make_shared<T>(std::forward<Args>(args)...));

            return *FindService<T>();
        }

        // The same for someone else's, which has to outlive the scope
        template <Described T>
        void LendService(T& service) { AddService(TypeOf<T>(), std::shared_ptr<void>(std::shared_ptr<void>(), &service)); }

        // The same for a type that is only known at runtime, like a script's
        void AddService(const TypeInfo& type, std::shared_ptr<void> service);

        // The scope's own, or the nearest one above, or null
        template <Described T>
        [[nodiscard]] T* FindService() const { return static_cast<T*>(FindService(TypeOf<T>())); }

        [[nodiscard]] void* FindService(const TypeInfo& type) const;

        // Runs the system in this scope from the next stage on. If a scope above has the same one on, that covers this scope,
        // and it runs there only. False, with an error, if a service it needs is missing.
        //
        // What is covered is worked out when a stage begins. So what a system moves to another scope can be gone through twice in
        // that stage by one after it, or not at all.
        //
        // One that keeps a service in step with the scene belongs where the service is: in a scope below, it would stop before
        // it hears what went away with that.
        bool AddSystem(const System& system);
        bool AddSystem(System&& system) = delete; // only its address is kept

        [[nodiscard]] entt::entity Top() const { return m_top; }
    private:
        friend class Game;
        friend class ScopeTree;

        struct Service
        {
            const TypeInfo* Type;
            std::shared_ptr<void> Object;
        };

        Scope(Game& game, Scope* above, entt::entity top);

        // Whether it has a service of the type already, which is an error
        [[nodiscard]] bool Refuses(const TypeInfo& type) const;

        // The one of the system that is on in this scope itself, or null
        [[nodiscard]] SystemRun* FindRun(const System& system) const;

        // Whether the other one is this or under it, while the tree's order is current
        [[nodiscard]] bool Covers(const Scope& other) const { return m_first <= other.m_first && other.m_first < m_end; }
    private:
        Game& m_game;
        Scope* m_above; // null for the engine's
        entt::entity m_top;

        std::vector<Service> m_services;
        std::vector<std::unique_ptr<SystemRun>> m_systems;

        // The rest is the ScopeTree's
        std::vector<std::unique_ptr<Scope>> m_below;
        std::vector<entt::entity> m_entities; // the ones it is the nearest scope of, but for the engine's

        // The scopes at and under it are these in the tree's order
        size_t m_first = 0;
        size_t m_end = 0;
    };
}
