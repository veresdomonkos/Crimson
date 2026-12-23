#pragma once
#include <concepts>
#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "crimson/runtime/changes.hpp"
#include "crimson/scene/component_builder.hpp"
#include "crimson/types/type_info.hpp"

namespace crimson
{
    class ScenePart;

    // When a system runs in a frame, in this order. The fixed ones run once for each step that is due, which can be none.
    enum class Stage { PreUpdate, PreFixed, Fixed, PostFixed, Update, PostUpdate };

    inline constexpr size_t kStageCount = static_cast<size_t>(Stage::PostUpdate) + 1;

    // What a parameter of a system is filled in with
    struct PartInput {};

    struct ServiceInput
    {
        const TypeInfo& (*Type)(); // asked for when it is looked up, as systems are made before main and types aren't described then
    };

    using SystemInput = std::variant<PartInput, ServiceInput, TrackedType>;

    namespace detail
    {
        // What a parameter of the type is filled in with, and the object behind the address it is passed by. Only the types a
        // system can ask for have one.
        template <typename T>
        struct SystemArgument;

        template <>
        struct SystemArgument<ScenePart>
        {
            static constexpr SystemInput kInput = PartInput{};
            static ScenePart& From(void* address) { return *static_cast<ScenePart*>(address); }
        };

        template <TrackedComponent T>
        struct SystemArgument<Changes<T>>
        {
            static constexpr SystemInput kInput = kTrackedType<T>;
            static const Changes<T>& From(void* address) { return static_cast<const Changes<T>&>(*static_cast<ComponentChanges*>(address)); }
        };

        // Any other described type is a service, but for a component, which is an entity's
        template <Described T> requires (!AuthoredComponent<T>)
        struct SystemArgument<T>
        {
            static constexpr SystemInput kInput = ServiceInput{ &TypeOf<T> };
            static T& From(void* address) { return *static_cast<T*>(address); }
        };
    }

    // What a system can ask for, by reference: its ScenePart, a const Changes of a component, or a service, which is any other
    // type with a Describe
    template <typename P>
    concept SystemParameter = std::is_lvalue_reference_v<P> && requires(void* address)
    {
        { detail::SystemArgument<std::remove_cvref_t<P>>::From(address) } -> std::convertible_to<P>;
    };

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
            : m_name(std::move(name)), m_when(when), m_inputs{ detail::SystemArgument<std::remove_cvref_t<Ps>>::kInput... }
        {
            m_call = [function](std::span<void* const> arguments)
            {
                [&]<size_t... I>(std::index_sequence<I...>)
                {
                    function(detail::SystemArgument<std::remove_cvref_t<Ps>>::From(arguments[I])...);
                }(std::index_sequence_for<Ps...>{});
            };
        }

        System(const System&) = delete;
        System& operator=(const System&) = delete;

        [[nodiscard]] const std::string& Name() const { return m_name; }
        [[nodiscard]] Stage When() const { return m_when; }

        // One for each parameter, in order
        [[nodiscard]] std::span<const SystemInput> Inputs() const { return m_inputs; }

        // With the address of what each input stands for
        void Call(std::span<void* const> arguments) const { m_call(arguments); }
    private:
        std::string m_name;
        Stage m_when;
        std::vector<SystemInput> m_inputs;
        std::function<void(std::span<void* const> arguments)> m_call;
    };
}
