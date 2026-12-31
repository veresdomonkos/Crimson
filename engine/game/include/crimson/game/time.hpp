#pragma once
#include "crimson/reflection/type_builder.hpp"

namespace crimson
{
    // The game's time in seconds, which everything can inject. Around physics it is of the step, and in Update and LateUpdate of the
    // frame, so what is called in both reads it the same way.
    struct Time
    {
        float Delta = 0.0f;        // how long the step or the frame is
        double Elapsed = 0.0;      // what was before it, of steps or of frames
        float StepFraction = 0.0f; // how far the frame is into the next step, 0 to 1, to draw between two of them
    };

    inline void Describe(TypeBuilder<Time>& time) { time.Named("Time"); }
}
