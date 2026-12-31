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
    // Marks the entities of a scope in its set
    struct InScope {};

    // What a scope has of one object
    struct ScopeObject
    {
        MutAnyPtr Found;             // what a need of its type gets: the interface, for one that was added under it
        MutAnyPtr Self;              // the object as its own class
        std::shared_ptr<void> Owner; // empty for one that is someone else's. Shared only for its destructor.
        Callbacks* Calls = nullptr;  // null for a plain class
    };

    // The inside of one scope of a running scene: its objects, and the one above it, where what it doesn't have is looked for.
    // Configure adds to it through a ScopeContents.
    class Container
    {
    public:
        // Null above for the one of the whole scene
        Container(Container* above, Entity top) : m_above(above), m_top(top) {}

        // The last added first
        ~Container();

        Container(const Container&) = delete;
        Container& operator=(const Container&) = delete;

        // A second one of the type is an error. It is made, but not found.
        void Put(ScopeObject object);

        // Lets go of what is someone else's and goes away
        void Forget(const MutAnyPtr& object);

        // Whether it has one itself
        [[nodiscard]] bool Has(const TypeInfo& type) const;

        // Here, or else the nearest one above. Null if there is none.
        [[nodiscard]] const ScopeObject* Find(const TypeInfo& type) const;

        [[nodiscard]] Entity Top() const { return m_top; }
        [[nodiscard]] Container* Above() const { return m_above; }
        void SetAbove(Container& above) { m_above = &above; }

        [[nodiscard]] const std::vector<ScopeObject>& Objects() const { return m_objects; }

        // The entities at and under the top, which is kept from the first time it is asked for. Null for the whole scene, which
        // needs none.
        [[nodiscard]] const entt::storage<InScope>* Members();

        // An entity came here or left, which the ones above have to know too
        void Enter(entt::entity entity);
        void Leave(entt::entity entity);
    private:
        void AddMembers(entt::entity entity);
    private:
        Container* m_above;
        Entity m_top;
        std::vector<ScopeObject> m_objects;
        std::unique_ptr<entt::storage<InScope>> m_members;
    };

    // An engine's object that works on the part of the scene that its scope covers, and is told which when it is added
    class Scoped
    {
    public:
        virtual void Attach(Container& scope) = 0;
    protected:
        ~Scoped() = default;
    };
}
