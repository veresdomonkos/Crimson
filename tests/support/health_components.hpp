#pragma once
#include <cstdint>

#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_id.hpp>

// Components of a game that name entities: what can be hurt, what shows how much of it is left, and who is followed and guarded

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

    // Among an entity's own keys in a file, so a placed scene has its own
    struct OrdersComponent
    {
        EntityID Follows;
        ComponentID<HealthComponent> Guards;
    };

    void Describe(ComponentBuilder<HealthComponent>& health);
    void Describe(ComponentBuilder<HealthBarComponent>& bar);

    inline void Describe(ComponentBuilder<HealthComponent>& health)
    {
        health.Named("health", "Health").Export("max", &HealthComponent::Max).Export("shownBy", &HealthComponent::ShownBy);
    }

    inline void Describe(ComponentBuilder<HealthBarComponent>& bar)
    {
        bar.Named("healthBar", "Health Bar").Export("shows", &HealthBarComponent::Shows);
    }

    inline void Describe(ComponentBuilder<OrdersComponent>& orders)
    {
        orders.Named("orders", "Orders").InlineInFile().NotAddable().Export("follows", &OrdersComponent::Follows).Export("guards", &OrdersComponent::Guards);
    }
}
