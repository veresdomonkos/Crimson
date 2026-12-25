#pragma once

namespace crimson
{
    // Sets up what all of Jolt's worlds share, the first time, before anything else of Jolt is used. It stays until the program
    // ends, as making it again for each game would gain nothing.
    void StartJolt();
}
