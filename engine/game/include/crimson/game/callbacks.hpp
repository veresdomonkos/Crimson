#pragma once
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "crimson/reflection/type_info.hpp"

namespace crimson
{
    // A subscription, which the event and the listener both have
    struct Link
    {
        bool Active = true;
    };

    // Sets the flag, and puts back what it was
    class During
    {
    public:
        explicit During(bool& flag) : m_flag(flag), m_before(std::exchange(flag, true)) {}
        ~During() { m_flag = m_before; }

        During(const During&) = delete;
        During& operator=(const During&) = delete;
    private:
        bool& m_flag;
        bool m_before;
    };

    // What a running scene calls on its objects, at set points of a frame. An object overrides what it wants of it.
    //
    // Connected is what an object is while it runs: it isn't between being made and OnConnected, while its entity is switched off,
    // and after OnDisconnected. Only then it is called every frame, and only then it can subscribe to events.
    //
    // What is thrown in one is logged, with the object's name, and the game goes on.
    class Callbacks
    {
    public:
        Callbacks() = default;
        virtual ~Callbacks();

        Callbacks(const Callbacks&) = delete;
        Callbacks& operator=(const Callbacks&) = delete;

        // Once, with everything it is given in its fields. What it is given was created before it, unless that is switched off.
        virtual void OnCreated() {}

        // After OnCreated, after a switch on, and after a move that gave it something else. The place to subscribe.
        virtual void OnConnected() {}

        // On a switch off, with the fields still the old ones on a move, and before it is destroyed. Its subscriptions end after it.
        virtual void OnDisconnected() {}

        // Once, unless OnCreated never ran, which it doesn't for what was off all along. The place to clean up, as a destructor can't
        // use what it was given any more.
        virtual void OnDestroyed() {}

        // Around each step of physics, which there can be none or several of in a frame. Kinematic bodies are moved, and forces
        // added, before it.
        virtual void BeforePhysics() {}
        virtual void AfterPhysics() {}

        // Once in each frame
        virtual void Update() {}
        virtual void LateUpdate() {}

        // Whether it runs now
        [[nodiscard]] bool IsConnected() const { return m_isConnected && !m_isDestroyed; }

        // Whether it is about to go, or gone through OnDestroyed. Nothing calls it any more but that.
        [[nodiscard]] bool IsDestroyed() const { return m_isDestroyed; }

        // For logs, like "Turret on 'Tower'"
        [[nodiscard]] std::string Label() const;
    private:
        friend class Game;

        template <typename... Ts>
        friend class Event;

        template <typename F>
        friend void Guarded(const Callbacks& who, std::string_view when, F&& call);

        // False, with an error, while it can't subscribe
        bool Listen(std::shared_ptr<Link> link);
        void EndSubscriptions();
    private:
        const TypeInfo* m_type = nullptr; // its own class, from when a game has it
        bool* m_isGameBusy = nullptr;   // of the game that has it: whether code of the scene is being called
        bool m_isConnected = false;
        bool m_isDestroyed = false;
        std::vector<std::shared_ptr<Link>> m_links;
    };

    // An object of a scope that the engine calls: a rule over many things, or what connects a model with what shows it. It is added
    // in Scope::Configure, and is on no entity.
    class EntryPoint : public Callbacks {};

    void LogFailure(const Callbacks& who, std::string_view when, std::string_view what);

    // Calls it for the object, and logs what it throws. Whoever calls, what is destroyed and removed in there waits until the game
    // applies changes, so everything is still there when this returns.
    template <typename F>
    void Guarded(const Callbacks& who, std::string_view when, F&& call)
    {
        std::optional<During> busy;
        if (who.m_isGameBusy)
            busy.emplace(*who.m_isGameBusy);

        try
        {
            std::forward<F>(call)();
        }
        catch (const std::exception& error)
        {
            LogFailure(who, when, error.what());
        }
        catch (...)
        {
            LogFailure(who, when, "something that says nothing about itself");
        }
    }
}
