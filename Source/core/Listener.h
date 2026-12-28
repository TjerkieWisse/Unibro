#pragma once

#include "Sound.h"

namespace uni
{
// Listens to a sound before anything is done to it: what's playing, where the attacks are, which overtones
// it has, whether it's a loop, and which unison would suit it.
struct Listener
{
    static Heard listen (const Audio&);
};
} // namespace uni
