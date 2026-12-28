#pragma once

namespace crimson::next
{
    // The physics of a running scene, as the game drives it: around the callbacks, which each part has to be before or after. The
    // physics library implements it, which is built on this one.
    class Stepped
    {
    public:
        // Before each step's BeforePhysics: puts what is drawn between two steps back exactly where the last one left it
        virtual void Restore() = 0;

        // Between BeforePhysics and AfterPhysics
        virtual void Step(float seconds) = 0;

        // Before Update and after LateUpdate: draws what moves between the last two steps, where 1 is exactly the last one
        virtual void Show(float fraction) = 0;
    protected:
        ~Stepped() = default;
    };
}
