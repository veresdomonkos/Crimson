#pragma once

namespace crimson
{
    // Something of the engine that has to run before or after everything else in a frame, which an order among the callbacks can't
    // promise. The game calls the parts it is given (Game::Drive) in the order they were added, each at the places it overrides.
    class FramePart
    {
    public:
        // Before anything else in the frame
        virtual void BeginFrame(float /*seconds*/) {}

        // Once what was added or changed since the last frame is connected, and before the first step
        virtual void SendEvents() {}

        // Before each step's BeforePhysics
        virtual void BeginStep() {}

        // Between BeforePhysics and AfterPhysics
        virtual void Step(float /*seconds*/) {}

        // After the last step, also in a frame that has none
        virtual void EndSteps() {}

        // Before Update and again after LateUpdate: how far the frame is into the next step, where 1 is all of it
        virtual void Show(float /*fraction*/) {}
    protected:
        ~FramePart() = default;
    };
}
