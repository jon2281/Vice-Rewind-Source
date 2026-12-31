// The game's smoke, fire and sparks, recorded and played back backwards. Xbox Series 1.0.2.1 only.
// The game computes them on worker threads: everything here may be called from any thread.
#pragma once
#include <windows.h>

#include <cstdint>

namespace particles {

struct Stats {
    int emitters, points;          // on the processor, last frame
    int gpuEmitters;               // on the graphics card, last frame: not rewound
    int kept;                      // emitters with a recorded past
    size_t bytes;                  // of recording
    int restored, clipped;         // points put back last frame, and those the game had no room for
    double worstMs;                // the longest single recording so far
    int effects, held, evicted;    // recorded, finished kept alive for 15 s, evicted to make room for richer effects
};

bool install(HMODULE module);      // false: not this game build, or something else hooked it
void clock(double now);            // the time the next frames are recorded at
void rewindTo(double t);           // show the world at T until resume()
void resume();                     // go on from the moment shown; what came after is forgotten
void clear();
Stats stats();

}  // namespace particles
