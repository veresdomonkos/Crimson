#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <entt/entity/entity.hpp>

#include "crimson/game/callbacks.hpp"
#include "crimson/game/running_scope.hpp"
#include "crimson/scene/scene_entities.hpp"
#include "crimson/reflection/any_ptr.hpp"
#include "crimson/reflection/type_info.hpp"

namespace crimson
{
    // An object that a running scene has: a behaviour on an entity, or one that a scope made. It is kept in one place from when it is
    // added until it is removed.
    struct RunningObject
    {
        // Something it was given
        struct Injection
        {
            const NeedInfo* Need;
            const void* Value;
            RunningObject* From; // null for what isn't a running object, like the Asset Manager
        };

        MutAnyPtr Object; // as its own class
        RunningScope* In = nullptr;
        entt::entity On = entt::null; // the entity it is on, or that its scope is of
        bool IsOfScope = false;       // a scope made it
        Callbacks* Calls = nullptr;   // null for a plain class

        uint64_t Rank = 0;       // its place in the starting order
        bool Misses = false;     // something that it needs isn't there
        bool IsInCircle = false; // it needs something that needs it
        bool IsReady = false;    // it has all it needs, which is ready too
        bool IsCreated = false;  // OnCreated ran

        std::vector<Injection> Injections;
        std::unordered_set<RunningObject*> Users; // that were given it

        // For logs
        [[nodiscard]] std::string Label() const { return Calls ? Calls->Label() : Object.Type()->Name; }
    };

    // The running objects, who was given what, and the order that follows from that
    class RunningObjects
    {
    public:
        explicit RunningObjects(SceneEntities& entities) : m_entities(entities) {}

        RunningObject& Add(RunningObject object);

        // Only they themselves may still use one of them. What they were given is taken from them, as they can stay on their entities.
        void Remove(const std::vector<RunningObject*>& objects);

        // The one that is this object, or null
        [[nodiscard]] RunningObject* Find(const MutAnyPtr& object) const;

        // The ones on the entity, which are its behaviours and what its scope made, in the order they were added
        [[nodiscard]] const std::vector<RunningObject*>& On(entt::entity entity) const;

        // The same for all that is under it too
        [[nodiscard]] std::vector<RunningObject*> Under(entt::entity entity) const;

        // All of them, in starting order
        [[nodiscard]] std::vector<RunningObject*> InOrder() const;

        // Gives the object what it needs, and nothing for what isn't there, which is logged
        void Give(RunningObject& object);

        // Takes away what it was given of the others
        static void TakeBack(RunningObject& user, const std::unordered_set<RunningObject*>& providers);

        // Whether all that it needs is there now
        [[nodiscard]] bool CanGive(const RunningObject& object) const;

        // Whether its scopes would give it something else now than what it has
        [[nodiscard]] bool WouldGiveOther(const RunningObject& object) const;

        // Puts what is needed before who needs it, and otherwise leaves them in the order they are in, and gives them the next ranks.
        // The ones that need each other are logged.
        void Sort(std::vector<RunningObject*>& objects);

        // The same for all there are
        void SortAll();

        // Whether it has all it needs, and that is ready
        [[nodiscard]] static bool IsMet(const RunningObject& object);
    private:
        // What the need gets now, and which running object that is, if it is one. Both null if there is none.
        [[nodiscard]] std::pair<void*, RunningObject*> Look(const RunningObject& object, const NeedInfo& need) const;

        static void StopUsing(RunningObject& object);
    private:
        SceneEntities& m_entities;
        uint64_t m_lastRank = 0;
        std::unordered_map<const void*, std::unique_ptr<RunningObject>> m_objects; // by the address of the Object
        std::unordered_map<entt::entity, std::vector<RunningObject*>> m_on;
    };
}
