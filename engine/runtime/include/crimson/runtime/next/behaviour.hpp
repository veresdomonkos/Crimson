#pragma once
#include <utility>

#include "crimson/runtime/next/callbacks.hpp"
#include "crimson/scene/behaviour_builder.hpp"
#include "crimson/scene/component_id.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/entity_object.hpp"

namespace crimson::next
{
    // The code of one entity, which is added to it, saved with it and found like a component. It is described with a
    // BehaviourBuilder, and its fields are filled in before OnCreated.
    //
    // It is for the individual things of a scene, of which there are hundreds. What does the same to thousands is an EntryPoint with
    // a Query over components.
    class Behaviour : public Callbacks, public EntityObject
    {
    public:
        // Destroys its entity, with what is under it. Nothing calls it from here on, but for OnDisconnected and OnDestroyed at the end
        // of the round.
        void Destroy() const { GetEntity().Destroy(); }
    protected:
        // Of a required component, or any other whose entity is there and has it
        template <AuthoredComponent T>
        [[nodiscard]] const T& Get(ComponentID<T> id) const { return GetEntity().GetEntities()->FindEntity(id).template Get<T>(); }

        template <AuthoredComponent T, typename F>
        void Patch(ComponentID<T> id, F&& change) const
        {
            GetEntity().GetEntities()->FindEntity(id).template Patch<T>(std::forward<F>(change));
        }
    };
}
