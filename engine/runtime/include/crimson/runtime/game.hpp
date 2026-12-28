#pragma once
#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include <entt/entity/entity.hpp>
#include <glm/glm.hpp>

#include "crimson/runtime/callbacks.hpp"
#include "crimson/runtime/container.hpp"
#include "crimson/runtime/scope.hpp"
#include "crimson/runtime/stepped.hpp"
#include "crimson/runtime/time.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    class DeviceInput;
    class LiveObjects;
    class ScopeTree;
    class WindowInput;
    struct LiveObject;

    // In seconds
    struct GameTiming
    {
        double Step = 1.0 / 60.0;

        // A frame that took longer counts as this long, so the steps of a slow one don't make the next one slow too
        double LongestFrame = 0.25;
    };

    // Runs a scene, from Play to Stop: it makes what the scopes on its entities say there is, gives everything what it needs, and
    // calls it when a frame passes. It has no window and no clock, so a game and the editor's play mode use it alike.
    //
    //   Game game(scene);
    //   game.Top().Add(assets);
    //   game.Start();
    //   while (running)
    //       game.RunFrame(secondsSinceLastFrame);
    //
    // What there is never changes while something is called: what is destroyed, removed, switched or moved to another scope in a round
    // of callbacks is so at the end of it.
    //
    // The scene has to outlive it, and can't be cleared, opened again or moved from while there is one.
    class Game final : private SceneRunner
    {
    public:
        explicit Game(Scene& scene, GameTiming timing = {});

        // Stops everything, in reverse of the starting order
        ~Game();

        Game(const Game&) = delete;
        Game& operator=(const Game&) = delete;

        // Adds to what the whole scene can inject, which already has the Time. Only before Start.
        [[nodiscard]] Builder Top();

        // For what implements it, which has to outlive this or be in the top scope. Only before Start.
        void StepWith(Stepped& physics) { m_physics = &physics; }

        // The same for the Input, which is told what the devices do at the start of each frame
        void ReadWith(DeviceInput& input, const WindowInput& devices)
        {
            m_input = &input;
            m_devices = &devices;
        }

        // Creates everything in the scene. It is connected when the first frame begins.
        void Start();

        // Of the top scope, or null
        template <Described T>
        [[nodiscard]] T* Find() const
        {
            const ScopeObject* object = FindInTop(TypeOf<T>());
            return object ? &object->Found.As<T>() : nullptr;
        }

        // For each step that is due, BeforePhysics, the step itself and AfterPhysics, and then Update and LateUpdate
        void RunFrame(double seconds);

        // Puts a scene under the parent, at the position in the world, and loads it if it wasn't. Everything in it is created when
        // this returns, and connected at the end of the round. Its top entity, or an invalid one, with an error, if there is no such
        // scene or the parent is about to go. Code in the scene calls it through its Spawner.
        Entity Spawn(SceneID scene, const glm::vec3& position, Entity parent);
    private:
        // An EntityObject that came to an entity and isn't live yet
        struct Added
        {
            entt::entity On;
            const TypeInfo* Type;
        };

        struct Removal
        {
            entt::entity On;
            std::vector<const TypeInfo*> Components;
        };

        // As the SceneRunner
        bool OnDestroy(Entity entity) override;
        bool OnRemove(Entity entity, std::span<const TypeInfo* const> components) override;
        bool OnKeep(Entity entity, const TypeInfo& component) override;
        void OnAdd(Entity entity, const TypeInfo& object) override;

        // Told when the scene works out that an entity is switched on or off
        struct SwitchFollower
        {
            Game& Running;

            void OnAdded(entt::entity entity) { Running.m_checked.push_back(entity); }
            void OnChanged(entt::entity) {}
            void OnRemoved(entt::entity entity) { Running.m_checked.push_back(entity); }
        };

        [[nodiscard]] const ScopeObject* FindInTop(const TypeInfo& type) const;

        // Makes them live, with what the scopes among them make, and creates what can run
        void Bring(std::vector<Added> added);

        // Until there is nothing left to change
        void ApplyChanges();

        void DestroyNow(entt::entity entity);
        void RemoveNow(const Removal& removal);

        // Gives what is under the entities, which came to be in other scopes, what those have
        void GiveAgain(const std::vector<entt::entity>& moved);

        // Starts and stops what is on the entities, by whether it should run now
        void Check(const std::vector<entt::entity>& entities);

        // For when what something needs is there now, or isn't any more
        void UpdateReady();

        // Ends the objects, which nothing can use afterwards. Others that were given one lose it and stop, with an error.
        void End(std::vector<LiveObject*> objects);

        [[nodiscard]] bool ShouldRun(const LiveObject& object) const;
        void Create(LiveObject& object);
        void Connect(LiveObject& object);
        void Disconnect(LiveObject& object);

        void Call(void (Callbacks::* callback)(), std::string_view name);
    private:
        SceneEntities& m_entities;
        GameTiming m_timing;
        Stepped* m_physics = nullptr;
        DeviceInput* m_input = nullptr;
        const WindowInput* m_devices = nullptr; // of the input

        Time m_time; // of the callbacks that run
        double m_elapsed = 0.0;   // seconds in all frames so far
        double m_unstepped = 0.0; // seconds that weren't a whole step yet
        uint64_t m_steps = 0;

        std::unique_ptr<LiveObjects> m_objects;
        std::unique_ptr<ScopeTree> m_scopes;
        SwitchFollower m_switches{ *this };

        std::vector<LiveObject*> m_connected; // in starting order

        // What is to change at the end of the round. All by the entity, which can be gone by then.
        std::deque<entt::entity> m_destroyed;
        std::deque<Removal> m_removed;
        std::vector<Added> m_added;
        std::vector<entt::entity> m_moved;   // to another scope
        std::vector<entt::entity> m_checked; // where something may have to start or stop

        bool m_isStarted = false;
        bool m_isBusy = false;     // code of the scene is being called
        bool m_isChanging = false; // the scene is being told to change now
        bool m_isStopping = false;
    };
}
