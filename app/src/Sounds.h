#pragma once

#include <array>

/** The first pads. tools/pad-scout measured 588 presets of Surge XT 1.4.0. These hold a chord,
    move slowly, stay in tune and are not harsh. The gain brings each one to about the same level.
    The owner makes the final choice by ear. */
struct Sound
{
    const char* name;
    const char* file; // Inside the SurgeXTData folder.
    float gainDb;
};

inline constexpr std::array sounds {
    Sound { "Fade To Black",     "patches_3rdparty/Jacky Ligon/Ambiance/Fade To Black.fxp", 0.0f },
    Sound { "Open Spaces",       "patches_3rdparty/Jacky Ligon/Pads/Open Spaces.fxp", 2.0f },
    Sound { "Faded Polaroids",   "patches_3rdparty/Jacky Ligon/Ambiance/Faded Polaroids.fxp", -3.0f },
    Sound { "Granularity",       "patches_3rdparty/Jacky Ligon/Pads/Granularity.fxp", 2.0f },
    Sound { "Reflective States", "patches_3rdparty/Jacky Ligon/Atmospheres/Reflective States.fxp", -1.0f },
    Sound { "Closer Still",      "patches_3rdparty/Jacky Ligon/Pads/Closer Still.fxp", 2.0f },
    Sound { "On A Cloud",        "patches_3rdparty/Kinsey Dulcet/Pads/Now I'm On A Cloud.fxp", 0.0f },
    Sound { "Drone Music",       "patches_3rdparty/Kinsey Dulcet/Pads/Let's Make Drone Music!.fxp", -7.0f },
    Sound { "Under The Sea",     "patches_3rdparty/Vincent Zauhar/Pads/Under The Sea.fxp", -6.0f },
    Sound { "Classic Strings",   "patches_3rdparty/Argitoth/Pads/Classic Strings.fxp", -10.0f },
    Sound { "Basic Pad",         "patches_3rdparty/Databroth/Pads/Basic Pad.fxp", -6.0f },
    Sound { "Crystals",          "patches_3rdparty/Xenofish/Pads/Crystals.fxp", -5.0f },
};
