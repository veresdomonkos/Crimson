#pragma once
#include <cstdint>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_id.hpp>

// Two components of a game that name each other: what can be hurt, and what shows how much of it is left

namespace crimson::tests
{
    struct HealthBarComponent;

    struct HealthComponent
    {
        int32_t Max = 3;
        ComponentID<HealthBarComponent> ShownBy;
    };

    struct HealthBarComponent
    {
        ComponentID<HealthComponent> Shows;
    };

    void Describe(ComponentBuilder<HealthComponent>& health);
    void Describe(ComponentBuilder<HealthBarComponent>& bar);

    inline void Describe(ComponentBuilder<HealthComponent>& health)
    {
        health.Named("health", "Health").Field("max", &HealthComponent::Max).Field("shownBy", &HealthComponent::ShownBy);
    }

    inline void Describe(ComponentBuilder<HealthBarComponent>& bar)
    {
        bar.Named("healthBar", "Health Bar").Field("shows", &HealthBarComponent::Shows);
    }
}
