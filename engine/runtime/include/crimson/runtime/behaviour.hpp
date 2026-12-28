#pragma once
#include <utility>

#include "crimson/runtime/callbacks.hpp"
#include "crimson/scene/behaviour_builder.hpp"
#include "crimson/scene/component_id.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/entity_object.hpp"

namespace crimson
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

        // The same two for one that may be gone, like an exported reference to another entity: null, or nothing written
        template <AuthoredComponent T>
        [[nodiscard]] const T* TryGet(ComponentID<T> id) const
        {
            const Entity found = GetEntity().GetEntities()->FindEntity(id);
            return found && found.template Has<T>() ? &found.template Get<T>() : nullptr;
        }

        // Whether it was there to be written
        template <AuthoredComponent T, typename F>
        bool TryPatch(ComponentID<T> id, F&& change) const
        {
            const Entity found = GetEntity().GetEntities()->FindEntity(id);
            if (!found || !found.template Has<T>())
                return false;

            found.template Patch<T>(std::forward<F>(change));
            return true;
        }
    };
}
