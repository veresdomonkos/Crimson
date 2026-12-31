#include "crimson/physics/physics_types.hpp"

#include "crimson/physics/physics_components.hpp"
#include "crimson/physics/physics_material.hpp"
#include "crimson/reflection/type_registry.hpp"

namespace crimson
{
    void RegisterPhysicsTypes(TypeRegistry& types)
    {
        types.Register<PhysicsMaterial>();
        types.Register<ColliderComponent>();
        types.Register<TriggerComponent>();
        types.Register<RigidBodyComponent>();
    }
}
