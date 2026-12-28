#pragma once
#include <concepts>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <entt/core/type_info.hpp>

#include "crimson/runtime/change_tracker.hpp"
#include "crimson/runtime/changes.hpp"
#include "crimson/runtime/events.hpp"
#include "crimson/runtime/scene_part.hpp"
#include "crimson/runtime/system_run.hpp"
#include "crimson/scene/component_builder.hpp"
#include "crimson/types/type_info.hpp"

namespace crimson
{
    // When a system runs in a frame, in this order. The fixed ones run once for each step that is due, which can be none.
    enum class Stage { PreUpdate, PreFixed, Fixed, PostFixed, Update, PostUpdate };

    // A system asks for what it works on by reference. This is its part of the scene.
    template <typename P>
    concept PartParameter = std::same_as<P, ScenePart&> || std::same_as<P, const ScenePart&>;

    // What is new of a component in that part
    template <typename P>
    concept ChangesParameter = std::same_as<P, const Changes<typename std::remove_cvref_t<P>::Component>&>;

    // What was sent of an event
    template <typename P>
    concept EventsParameter = std::same_as<P, const Events<typename std::remove_cvref_t<P>::Type>&>;

    // A service is any other type with a Describe, as the scope finds it when the system is called. A component isn't one, as it
    // is an entity's.
    template <typename P>
    concept ServiceParameter =
        std::is_lvalue_reference_v<P> && Described<std::remove_cvref_t<P>> && !AuthoredComponent<std::remove_cvref_t<P>>;

    template <typename P>
    concept SystemParameter = PartParameter<P> || ChangesParameter<P> || EventsParameter<P> || ServiceParameter<P>;

    // A function that runs in a scope, which fills in its parameters. It is a constant, below the function's declaration:
    //
    //   void MoveBullets(ScenePart& scene, const Time& time);
    //   inline const System kMoveBullets{ "MoveBullets", Stage::Fixed, MoveBullets };
    //
    // Which system it is, is its address, so it can't be copied.
    class System
    {
    public:
        // The name is for logs, and for finding it in a SystemRegistry
        template <SystemParameter... Ps>
        System(std::string name, Stage when, void (*function)(Ps...))
            : m_name(std::move(name)), m_when(when), m_call([function](SystemRun& run) { function(Argument<Ps>(run)...); })
        {
            (Need<Ps>(), ...);
        }

        System(const System&) = delete;
        System& operator=(const System&) = delete;

        [[nodiscard]] const std::string& Name() const { return m_name; }
        [[nodiscard]] Stage When() const { return m_when; }
    private:
        friend class Game;

        // Functions, as systems are made before main, when types aren't described yet
        using ServiceType = const TypeInfo& (*)();
        using MakeTracker = std::unique_ptr<ChangeTracker> (*)(SceneEntities& entities, ScopeTree& scopes, const System& system);

        // What each kind of parameter needs before the system can run
        template <PartParameter P>
        void Need() {}

        template <ChangesParameter P>
        void Need()
        {
            using T = typename std::remove_cvref_t<P>::Component;
            m_makeTrackers.emplace(entt::type_hash<T>::value(), &ComponentTracker<T>::Make);
        }

        template <EventsParameter P>
        void Need()
        {
            using T = typename std::remove_cvref_t<P>::Type;
            m_services.push_back(&TypeOf<EventSource<T>>);
            m_subscribers.push_back([](SystemRun& run) { run.In.FindService<EventSource<T>>()->Subscribe(run); });
        }

        template <ServiceParameter P>
        void Need() { m_services.push_back(&TypeOf<std::remove_cvref_t<P>>); }

        // What each kind of parameter gets in a run
        template <PartParameter P>
        static P Argument(SystemRun& run) { return run.Part; }

        template <ChangesParameter P>
        static auto Argument(SystemRun& run)
        {
            using T = typename std::remove_cvref_t<P>::Component;
            return Changes<T>(run.Entities, run.Readers[entt::type_hash<T>::value()].New);
        }

        template <EventsParameter P>
        static auto Argument(SystemRun& run)
        {
            using T = typename std::remove_cvref_t<P>::Type;
            return Events<T>(static_cast<const EventQueue<T>&>(*run.Inboxes.at(entt::type_hash<T>::value())).Read);
        }

        template <ServiceParameter P>
        static P Argument(SystemRun& run) { return *run.In.FindService<std::remove_cvref_t<P>>(); }
    private:
        std::string m_name;
        Stage m_when;
        std::vector<ServiceType> m_services; // which all have to be there when it is called
        std::vector<void (*)(SystemRun& run)> m_subscribers; // one for each kind of event it asks for
        std::unordered_map<entt::id_type, MakeTracker> m_makeTrackers; // by the component, as it can ask for the same Changes twice
        std::function<void(SystemRun& run)> m_call;
    };
}
