#pragma once

#include <span>

namespace moodfield
{
/** Returns the wanted value if the driver offers it, else the closest offer.
    Returns 0 when the driver offers nothing. */
double chooseSampleRate (std::span<const double> offered, double wanted = 48000.0) noexcept;
int chooseBufferSize (std::span<const int> offered, int wanted = 512) noexcept;
}
