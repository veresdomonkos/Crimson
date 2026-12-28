#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <entt/entity/entity.hpp>

#include "crimson/runtime/next/callbacks.hpp"
#include "crimson/runtime/next/container.hpp"
#include "crimson/scene/scene_entities.hpp"
#include "crimson/types/any_ptr.hpp"
#include "crimson/types/type_info.hpp"

namespace crimson::next
{
    // An object that a running scene has: a behaviour on an entity, or one that a scope made. It is kept in one place from when it is
    // added until it is removed.
    struct LiveObject
    {
        // Something it was given
        struct Use
        {
            const NeedInfo* Need;
            const void* Value;
            LiveObject* Provider; // null for what isn't a live object, like a service of the program that runs the scene
        };

        MutAnyPtr Self;
        MutAnyPtr Found; // what others get of it
        Container* In = nullptr;
        entt::entity On = entt::null; // the entity it is on, or that its scope is of
        bool IsOfScope = false;       // a scope made it
        Callbacks* Calls = nullptr;   // null for a plain class

        uint64_t Rank = 0;       // its place in the starting order
        bool Misses = false;     // something that it needs isn't there
        bool IsInCircle = false; // it needs something that needs it
        bool IsReady = false;    // it has all it needs, which is ready too
        bool IsCreated = false;  // OnCreated ran

        std::vector<Use> Uses;
        std::unordered_set<LiveObject*> Users; // that were given it

        // For logs
        [[nodiscard]] std::string Label() const { return Calls ? Calls->Label() : Self.Type()->Name; }
    };

    // The live objects, who was given what, and the order that follows from that
    class LiveObjects
    {
    public:
        explicit LiveObjects(SceneEntities& entities) : m_entities(entities) {}

        LiveObject& Add(LiveObject object);

        // Only they themselves may still use one of them
        void Remove(const std::vector<LiveObject*>& objects);

        // The one that others get as this, or null
        [[nodiscard]] LiveObject* Find(const MutAnyPtr& found) const;

        // The ones on the entity, which are its behaviours and what its scope made, in the order they were added
        [[nodiscard]] const std::vector<LiveObject*>& On(entt::entity entity) const;

        // The same for all that is under it too
        [[nodiscard]] std::vector<LiveObject*> Under(entt::entity entity) const;

        // All of them, in starting order
        [[nodiscard]] std::vector<LiveObject*> InOrder() const;

        // Gives the object what it needs, and nothing for what isn't there, which is logged
        void Give(LiveObject& object);

        // Takes away what it was given of the others
        static void TakeBack(LiveObject& user, const std::unordered_set<LiveObject*>& providers);

        // Whether its scopes would give it something else now than what it has
        [[nodiscard]] bool WouldGiveOther(const LiveObject& object) const;

        // Puts what is needed before who needs it, and otherwise leaves them in the order they are in, and gives them the next ranks.
        // The ones that need each other are logged.
        void Sort(std::vector<LiveObject*>& objects);

        // The same for all there are
        void SortAll();

        // Whether it has all it needs, and that is ready
        [[nodiscard]] static bool IsMet(const LiveObject& object);
    private:
        // What the need gets now, and which live object that is, if it is one. Both null if there is none.
        [[nodiscard]] std::pair<void*, LiveObject*> Look(const LiveObject& object, const NeedInfo& need) const;

        static void StopUsing(LiveObject& object);
    private:
        SceneEntities& m_entities;
        uint64_t m_lastRank = 0;
        std::unordered_map<const void*, std::unique_ptr<LiveObject>> m_objects; // by the address that others get
        std::unordered_map<entt::entity, std::vector<LiveObject*>> m_on;
    };
}
