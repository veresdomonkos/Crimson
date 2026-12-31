#pragma once
#include <functional>
#include <string>
#include <vector>

#include <crimson/physics/physics.hpp>
#include <crimson/game/behaviour.hpp>
#include <crimson/scene/behaviour_builder.hpp>

namespace crimson::tests
{
    // Hears what an entity touches: its own, or another one that is set before it starts
    class TouchListener : public Behaviour
    {
    public:
        ConstEntity Of;
        std::function<void(const Collision&)> OnHit;

        // In order: C and c for the enter and the exit of a collision, T and t for those of a trigger
        std::string Heard;
        std::vector<Collision> Collisions;
        std::vector<Trigger> Triggers;

        void Clear()
        {
            Heard.clear();
            Collisions.clear();
            Triggers.clear();
        }

        void OnConnected() override
        {
            if (Of)
            {
                m_physics->OnCollisionEnter(Of).Subscribe(this, &TouchListener::Hit);
                m_physics->OnCollisionExit(Of).Subscribe(this, &TouchListener::Leave);
                return;
            }

            m_physics->OnCollisionEnter(this, &TouchListener::Hit);
            m_physics->OnCollisionExit(this, &TouchListener::Leave);
            m_physics->OnTriggerEnter(this, &TouchListener::GoIn);
            m_physics->OnTriggerExit(this, &TouchListener::GoOut);
        }
    private:
        void Hit(const Collision& collision)
        {
            Heard += 'C';
            Collisions.push_back(collision);
            if (const auto call = OnHit) // a copy, as it can replace itself
                call(collision);
        }

        void Leave(const Collision& collision)
        {
            Heard += 'c';
            Collisions.push_back(collision);
        }

        void GoIn(const Trigger& trigger)
        {
            Heard += 'T';
            Triggers.push_back(trigger);
        }

        void GoOut(const Trigger& trigger)
        {
            Heard += 't';
            Triggers.push_back(trigger);
        }
    private:
        Physics* m_physics = nullptr;

        friend void Describe(BehaviourBuilder<TouchListener>& listener)
        {
            listener.Named("touchListener", "Touch Listener").Inject(&TouchListener::m_physics);
        }
    };
}
