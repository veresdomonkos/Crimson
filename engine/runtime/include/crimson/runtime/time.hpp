#pragma once
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    // The game's time in seconds, a service of the engine's scope. The same system can run in a fixed stage and in another, as
    // both give it what this run covers.
    struct Time
    {
        float Delta = 0.0f;        // what this run covers: the step in a fixed stage, and the frame in another
        double Elapsed = 0.0;      // what was before it, of steps or of frames
        float StepFraction = 0.0f; // how far the frame is into the next step, 0 to 1, to draw between two of them
    };

    inline void Describe(TypeBuilder<Time>& time) { time.Named("Time"); }
}
