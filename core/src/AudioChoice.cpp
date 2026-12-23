#include <moodfield/AudioChoice.h>

#include <algorithm>
#include <cmath>

namespace moodfield
{
template <typename T>
static T closest (std::span<const T> offered, T wanted) noexcept
{
    if (offered.empty())
        return T {};

    return *std::min_element (offered.begin(), offered.end(), [wanted] (T a, T b)
    {
        return std::abs (a - wanted) < std::abs (b - wanted);
    });
}

double chooseSampleRate (std::span<const double> offered, double wanted) noexcept { return closest (offered, wanted); }
int chooseBufferSize (std::span<const int> offered, int wanted) noexcept { return closest (offered, wanted); }
}
