#include <moodfield/AudioChoice.h>
#include <moodfield/DronePreview.h>
#include <moodfield/EnvConfig.h>
#include <moodfield/Fade.h>
#include <moodfield/MasterStage.h>
#include <moodfield/NoteWeaver.h>
#include <moodfield/SafetyStage.h>
#include <moodfield/SpaceReverb.h>
#include <moodfield/TestTone.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <utility>
#include <vector>

using namespace moodfield;

static int failures = 0;
static int checks = 0;

static void check (bool ok, const char* what, int line)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::cerr << "FAILED line " << line << ": " << what << '\n';
    }
}
#define CHECK(x) check ((x), #x, __LINE__)

static void safetyRemovesBadSamples()
{
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    const auto inf = std::numeric_limits<float>::infinity();
    std::vector<float> left { 0.1f, nan, inf, -inf, 0.1f }, right { 0.2f, 0.2f, 0.2f, 0.2f, nan };
    std::array<float*, 2> channels { left.data(), right.data() };

    SafetyStage stage;
    stage.prepare (48000.0);
    stage.process (channels.data(), 2, 5);

    CHECK (left[1] == 0.0f && left[2] == 0.0f && left[3] == 0.0f && right[4] == 0.0f);
    CHECK (left[0] == 0.1f && right[1] == 0.2f);
    CHECK (stage.badSamples() == 4);
}

static void safetyHoldsCeiling()
{
    for (float level : { 0.95f, 1.5f, 100.0f, std::numeric_limits<float>::max() })
    {
        std::vector<float> data (4800);
        for (std::size_t i = 0; i < data.size(); ++i)
            data[i] = level * static_cast<float> (std::sin (0.05 * static_cast<double> (i)));
        auto* channel = data.data();

        SafetyStage stage;
        stage.prepare (48000.0);
        stage.process (&channel, 1, static_cast<int> (data.size()));

        CHECK (std::all_of (data.begin(), data.end(), [] (float x) { return std::isfinite (x) && std::abs (x) <= SafetyStage::ceiling; }));
    }
}

static void safetyLeavesQuietSignalUnchangedAndRecovers()
{
    SafetyStage stage;
    stage.prepare (48000.0);
    float loud = 4.0f;
    auto* channel = &loud;
    stage.process (&channel, 1, 1);
    CHECK (stage.currentGain() < 0.3f);

    std::vector<float> quiet (96000, 0.25f);
    channel = quiet.data();
    stage.process (&channel, 1, static_cast<int> (quiet.size()));
    CHECK (std::abs (quiet.back() - 0.25f) < 1.0e-4f);
    stage.process (&channel, 1, 0);
}

static void fadeTakesFiftyMilliseconds()
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        Fade fade;
        fade.prepare (rate);
        CHECK (fade.isSilent());

        const auto length = static_cast<int> (rate * 0.05);
        const auto maxStep = 1.01f / static_cast<float> (length);
        fade.setOpen (true);
        float last = 0.0f;
        bool smooth = true;
        int samples = 0;
        while (last < 1.0f && samples < length * 2)
        {
            const auto g = fade.next();
            smooth = smooth && g - last <= maxStep;
            last = g;
            ++samples;
        }
        CHECK (smooth);
        CHECK (std::abs (samples - length) <= 2);

        fade.setOpen (false);
        samples = 0;
        while (! fade.isSilent() && samples < length * 2)
        {
            const auto g = fade.next();
            smooth = smooth && last - g <= maxStep;
            last = g;
            ++samples;
        }
        CHECK (smooth && last == 0.0f);
        CHECK (std::abs (samples - length) <= 2);
    }
}

static void fadeReversesWithoutJump()
{
    Fade fade;
    fade.prepare (48000.0);
    fade.setOpen (true);
    float last = 0.0f;
    for (int i = 0; i < 1000; ++i)
        last = fade.next();
    fade.setOpen (false);
    CHECK (std::abs (fade.next() - last) < 0.001f);
}

static void toneIsQuietAndTuned()
{
    TestTone tone;
    tone.prepare (48000.0);
    float peak = 0.0f, previous = 0.0f;
    int crossings = 0;
    for (int i = 0; i < 48000; ++i)
    {
        const auto x = tone.next();
        peak = std::max (peak, std::abs (x));
        crossings += previous < 0.0f && x >= 0.0f;
        previous = x;
    }
    CHECK (std::abs (20.0f * std::log10 (peak) + 36.0f) < 0.1f);
    CHECK (std::abs (crossings - 220) <= 1);
}

static void audioChoiceUsesDriverOffers()
{
    const std::array rates { 44100.0, 48000.0, 96000.0 };
    const std::array highRates { 88200.0, 96000.0 };
    const std::array sizes { 64, 128, 512, 1024 };
    const std::array oneSize { 480 };
    CHECK (chooseSampleRate (rates) == 48000.0);
    CHECK (chooseSampleRate (highRates) == 88200.0);
    CHECK (chooseSampleRate ({}) == 0.0);
    CHECK (chooseBufferSize (sizes) == 512);
    CHECK (chooseBufferSize (sizes, 256) == 128);
    CHECK (chooseBufferSize (oneSize) == 480);
    CHECK (chooseBufferSize ({}) == 0);
}

static void masterVolumeIsSmoothAndNeverBoosts()
{
    MasterStage master;
    master.setVolumeDb (MasterStage::startDb);
    master.prepare (48000.0);
    const auto run = [&] (int samples)
    {
        std::vector<float> data (static_cast<std::size_t> (samples), 1.0f);
        auto* channel = data.data();
        master.process (&channel, 1, samples);
        return data;
    };

    CHECK (std::abs (run (4800).back() - 0.1f) < 1.0e-4f);
    master.setVolumeDb (0.0f);
    const auto up = run (9600);
    float biggest = 0.0f;
    for (std::size_t i = 1; i < up.size(); ++i)
        biggest = std::max (biggest, std::abs (up[i] - up[i - 1]));
    CHECK (biggest < 0.0005f);
    CHECK (std::abs (up.back() - 1.0f) < 1.0e-4f);

    master.setVolumeDb (40.0f);
    CHECK (run (9600).back() <= 1.0f);
    master.setVolumeDb (MasterStage::minDb);
    CHECK (run (9600).back() == 0.0f);
    master.setVolumeDb (std::numeric_limits<float>::quiet_NaN());
    CHECK (run (9600).back() == 0.0f);
}

static void muteIsFastAndHolds()
{
    MasterStage master;
    master.setVolumeDb (0.0f);
    master.prepare (48000.0);
    std::vector<float> data (48000, 0.8f);
    auto* channel = data.data();
    master.process (&channel, 1, 4800);
    CHECK (! master.isClosed());

    master.setMuted (true);
    std::fill (data.begin(), data.end(), 0.8f);
    master.process (&channel, 1, 48000);
    const auto silentFrom = std::find (data.begin(), data.end(), 0.0f) - data.begin();
    CHECK (silentFrom > 100 && silentFrom <= 242); // About 5 ms.
    CHECK (std::all_of (data.begin() + silentFrom, data.end(), [] (float x) { return x == 0.0f; }));
    CHECK (master.isClosed() && master.lastPeak() > 0.0f);

    master.setVolumeDb (0.0f); // The volume control does not end the mute.
    std::fill (data.begin(), data.end(), 0.8f);
    master.process (&channel, 1, 4800);
    CHECK (master.lastPeak() == 0.0f);

    master.setMuted (false);
    std::fill (data.begin(), data.end(), 0.8f);
    master.process (&channel, 1, 4800);
    CHECK (data[0] < 0.001f && std::abs (data[4799] - 0.8f) < 1.0e-4f);
}

static void lowVolumeHoldsARunawaySource()
{
    SafetyStage safety;
    MasterStage master;
    safety.prepare (48000.0);
    master.setVolumeDb (-40.0f);
    master.prepare (48000.0);
    std::vector<float> data (4800, 1.0e20f);
    data[100] = std::numeric_limits<float>::infinity();
    auto* channel = data.data();
    safety.process (&channel, 1, 4800);
    master.process (&channel, 1, 4800);
    CHECK (master.lastPeak() <= 0.00892f);
}

static void droneResetIsSilent()
{
    DronePreview drone;
    drone.prepare (48000.0);
    std::vector<float> left (48000), right (48000);
    for (int i = 0; i < 6; ++i)
        drone.process (left.data(), right.data(), 48000);
    CHECK (std::abs (*std::max_element (left.begin(), left.end())) > 0.01f);
    drone.reset();
    drone.process (left.data(), right.data(), 480);
    CHECK (std::all_of (left.begin(), left.begin() + 480, [] (float x) { return std::abs (x) < 0.001f; }));
}

static void notesOverlapAndNeverStick()
{
    NoteWeaver weaver;
    std::array<int, 2> notes { 50, 57 };
    CHECK (weaver.update (notes, 1000, 100).size() == 2);
    CHECK (weaver.update (notes, 1000, 100).empty());

    notes[0] = 52;
    auto events = weaver.update (notes, 1000, 100);
    CHECK (events.size() == 1 && events[0].note == 52 && events[0].on); // The old note still sounds.
    int blocks = 0;
    while (weaver.update (notes, 1000, 100).empty() && blocks < 100)
        ++blocks;
    CHECK (blocks == 9);

    // Random movement: each note starts once and ends once.
    std::array<bool, 128> sounding {};
    NoteWeaver other;
    bool correct = true;
    const auto apply = [&] (std::span<const NoteWeaver::Event> list)
    {
        for (const auto& event : list)
        {
            correct = correct && sounding[static_cast<std::size_t> (event.note)] != event.on;
            sounding[static_cast<std::size_t> (event.note)] = event.on;
        }
    };
    unsigned seed = 7;
    std::array<int, 4> four { 40, 41, 42, 43 };
    for (int i = 0; i < 20000; ++i)
    {
        seed = seed * 1664525u + 1013904223u;
        four[(seed >> 16) % 4] = 40 + static_cast<int> ((seed >> 20) % 6);
        apply (other.update (four, 500, 100));
        for (auto note : four)
            correct = correct && sounding[static_cast<std::size_t> (note)];
    }
    apply (other.releaseAll());
    CHECK (correct);
    CHECK (std::none_of (sounding.begin(), sounding.end(), [] (bool on) { return on; }));
    CHECK (other.releaseAll().empty());
}

static void droneIsSafeAndSmooth()
{
    for (auto [rate, speed] : { std::pair { 44100.0, 1.0f }, { 48000.0, 1.0f }, { 96000.0, 0.25f }, { 48000.0, 8.0f } })
    {
        DronePreview drone;
        drone.setSpeed (speed);
        drone.prepare (rate);
        const auto second = static_cast<int> (rate);
        std::vector<float> left (static_cast<std::size_t> (second)), right (left.size());
        float peak = 0.0f, last = 0.0f, biggestStep = 0.0f;
        bool finite = true;

        for (int s = 0; s < 75; ++s)
        {
            drone.setMood (s / 15);
            drone.process (left.data(), right.data(), second);
            for (std::size_t i = 0; i < left.size(); ++i)
            {
                finite = finite && std::isfinite (left[i]) && std::isfinite (right[i]);
                peak = std::max ({ peak, std::abs (left[i]), std::abs (right[i]) });
                biggestStep = std::max (biggestStep, std::abs (left[i] - last));
                last = left[i];
            }
        }
        std::cout << "drone at " << rate << " Hz, speed " << speed << ": peak " << 20.0f * std::log10 (peak) << " dBFS, biggest step " << biggestStep << '\n';
        CHECK (finite);
        CHECK (peak > 0.05f && peak < 0.5f);
        CHECK (biggestStep < 0.05f);
    }
}

static int pitchChanges (float speed, std::vector<int>& history)
{
    DronePreview drone;
    drone.setSpeed (speed);
    drone.prepare (48000.0);
    std::vector<float> left (480), right (480);
    std::array<int, DronePreview::numVoices> last {};
    for (int v = 0; v < DronePreview::numVoices; ++v)
        last[static_cast<std::size_t> (v)] = drone.voicePitch (v);
    int changes = 0;
    for (int block = 0; block < 100 * 60; ++block)
    {
        drone.process (left.data(), right.data(), 480);
        for (int v = 0; v < DronePreview::numVoices; ++v)
        {
            const auto pitch = drone.voicePitch (v);
            if (pitch != last[static_cast<std::size_t> (v)])
            {
                ++changes;
                history.push_back (v * 100 + pitch);
                last[static_cast<std::size_t> (v)] = pitch;
            }
        }
    }
    return changes;
}

static void droneSpeedChangesTheEvolution()
{
    std::vector<int> slow, normal, fast, again;
    const auto a = pitchChanges (0.25f, slow), b = pitchChanges (1.0f, normal), c = pitchChanges (8.0f, fast);
    pitchChanges (1.0f, again);
    std::cout << "note changes in one minute: " << a << " slow, " << b << " normal, " << c << " fast\n";
    CHECK (a < b && b < c && b >= 4);
    CHECK (normal == again); // The same seed repeats the same movement.
}

static void reverbIsLongAndStable()
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        SpaceReverb reverb;
        reverb.setAmount (1.0f);
        reverb.prepare (rate);
        const auto second = static_cast<int> (rate);
        std::vector<float> left (static_cast<std::size_t> (second)), right (left.size());
        const auto run = [&] (float level)
        {
            for (std::size_t i = 0; i < left.size(); ++i)
                left[i] = right[i] = level * std::sin (0.04f * static_cast<float> (i));
            reverb.process (left.data(), right.data(), second);
            double sum = 0.0;
            for (auto x : left)
                sum += static_cast<double> (x) * x;
            return std::sqrt (sum / second);
        };
        double loudest = 0.0;
        for (int i = 0; i < 20; ++i)
            loudest = std::max (loudest, run (0.25f));
        CHECK (loudest > 0.05 && loudest < 0.6);
        const auto tail = run (0.0f);
        for (int i = 0; i < 2; ++i)
            run (0.0f);
        const auto later = run (0.0f);
        CHECK (later < tail && later > tail * 0.01); // Still audible after 4 seconds.
        for (int i = 0; i < 26; ++i)
            run (0.0f);
        CHECK (run (0.0f) < 1.0e-4);

        left[5] = std::numeric_limits<float>::quiet_NaN();
        right[7] = std::numeric_limits<float>::infinity();
        reverb.process (left.data(), right.data(), second);
        CHECK (std::isfinite (static_cast<float> (run (0.1f))));
        reverb.reset();
        CHECK (run (0.0f) == 0.0);
    }

    SpaceReverb dry;
    dry.setAmount (0.0f);
    dry.prepare (48000.0);
    std::vector<float> left (480, 0.3f), right (480, -0.2f);
    dry.process (left.data(), right.data(), 480);
    CHECK (left[479] == 0.3f && right[479] == -0.2f);
}

static void keysShareNotesWithTheChord()
{
    NoteWeaver weaver;
    std::array<int, 1> chord { 50 };
    std::array<bool, 128> keys {};
    CHECK (weaver.update (chord, 100, 100).size() == 1);
    keys[50] = keys[55] = true;
    CHECK (weaver.setKeys (keys).size() == 1); // Note 50 sounds already.
    CHECK (weaver.isSounding (55));
    keys[50] = keys[55] = false;
    const auto events = weaver.setKeys (keys);
    CHECK (events.size() == 1 && events[0].note == 55 && ! events[0].on);
    CHECK (weaver.isSounding (50));
    CHECK (weaver.releaseAll().size() == 1);
}

static void pluginChordsNeverClash()
{
    for (int mood = 0; mood < DronePreview::numMoods; ++mood)
    {
        DronePreview drone;
        drone.setMood (mood);
        drone.setFirstVoicesOnly (true);
        drone.setSpeed (8.0f);
        drone.prepare (48000.0);
        std::vector<float> left (480), right (480);
        int clashes = 0;
        for (int block = 0; block < 100 * 60; ++block)
        {
            drone.process (left.data(), right.data(), 480);
            for (int a = 0; a < DronePreview::numVoices; a += 2)
                for (int b = a + 2; b < DronePreview::numVoices; b += 2)
                {
                    const auto distance = std::abs (drone.voicePitch (a) - drone.voicePitch (b)) % 12;
                    clashes += distance == 1 || distance == 11;
                }
        }
        CHECK (drone.voicePitch (0) == 12 && drone.voicePitch (2) == 31);
        std::cout << "mood " << mood << ": " << clashes << " semitone clashes\n";
        CHECK (mood == 4 || clashes == 0); // Veiled has a flat second on purpose.
    }
}

static void pluginChordStartsAtOnce()
{
    DronePreview drone;
    drone.setMood (3);
    drone.setSpeed (8.0f);
    drone.prepare (48000.0);
    std::vector<float> left (48000), right (48000);
    for (int i = 0; i < 20; ++i)
        drone.process (left.data(), right.data(), 48000);
    drone.setFirstVoicesOnly (true);
    CHECK (drone.voicePitch (0) == 12 && drone.voicePitch (2) == 31 && drone.voicePitch (4) == 39 && drone.voicePitch (6) == 46);
}

static void pluginNotesMoveOften()
{
    DronePreview drone;
    drone.setFirstVoicesOnly (true);
    drone.prepare (48000.0);
    std::vector<float> left (480), right (480);
    std::array<int, DronePreview::numVoices> last {};
    for (int v = 0; v < DronePreview::numVoices; ++v)
        last[static_cast<std::size_t> (v)] = drone.voicePitch (v);
    int heard = 0, unheard = 0;
    for (int block = 0; block < 100 * 60; ++block)
    {
        drone.process (left.data(), right.data(), 480);
        for (int v = 0; v < DronePreview::numVoices; ++v)
            if (const auto pitch = drone.voicePitch (v); std::exchange (last[static_cast<std::size_t> (v)], pitch) != pitch)
                ++(v % DronePreview::voicesPerLayer == 0 ? heard : unheard);
    }
    std::cout << "plugin note changes in one minute: " << heard << "\n";
    CHECK (heard >= 8 && unheard == 0);
}

static void droneMovesOnlyVoicesThatDiffer()
{
    DronePreview drone;
    drone.prepare (48000.0);
    std::vector<float> left (480), right (480);
    std::array<int, DronePreview::numVoices> before {}, now {};
    const auto pitches = [&] (auto& into) { for (int v = 0; v < DronePreview::numVoices; ++v) into[static_cast<std::size_t> (v)] = drone.voicePitch (v); };
    pitches (before);
    const auto start = before;

    drone.setMood (3);
    int mostAtOnce = 0;
    for (int block = 0; block < 100 * 60; ++block)
    {
        drone.process (left.data(), right.data(), 480);
        pitches (now);
        int moved = 0;
        for (std::size_t v = 0; v < now.size(); ++v)
            moved += now[v] != before[v];
        mostAtOnce = std::max (mostAtOnce, moved);
        before = now;
    }
    CHECK (mostAtOnce == 1);
    CHECK (now != start);

    // The voices wander, but only between notes of the mood. The root stays.
    CHECK (now[0] == 12);
    for (auto pitch : now)
        CHECK (pitch % 12 == 0 || pitch % 12 == 2 || pitch % 12 == 3 || pitch % 12 == 7 || pitch % 12 == 10);
}

static void envOrderIsCorrect()
{
    EnvConfig config ([] (const std::string& name) { return name == "REAL" ? std::string ("from-real") : std::string(); });
    config.addText ("\xEF\xBB\xBF# comment\r\nA=first\r\nREAL=from-file\r\nEMPTY=\r\nQUOTED=\"two words\"\r\nRATE = 48000 \r\nBAD=12x\nURL=a=b");
    config.addText ("A=second\nEMPTY=later\nB=only-second\n");

    CHECK (config.get ("A") == "first");
    CHECK (config.get ("B") == "only-second");
    CHECK (config.get ("REAL") == "from-real");
    CHECK (config.get ("EMPTY") == "later");
    CHECK (config.get ("QUOTED") == "two words");
    CHECK (config.get ("URL") == "a=b");
    CHECK (config.get ("MISSING", "fallback") == "fallback");
    CHECK (config.getInt ("RATE", 1) == 48000);
    CHECK (config.getInt ("BAD", 7) == 7);
    CHECK (! config.addFile ("this-file-does-not-exist.env"));
}

int main()
{
    safetyRemovesBadSamples();
    safetyHoldsCeiling();
    safetyLeavesQuietSignalUnchangedAndRecovers();
    fadeTakesFiftyMilliseconds();
    fadeReversesWithoutJump();
    toneIsQuietAndTuned();
    audioChoiceUsesDriverOffers();
    masterVolumeIsSmoothAndNeverBoosts();
    muteIsFastAndHolds();
    lowVolumeHoldsARunawaySource();
    notesOverlapAndNeverStick();
    droneResetIsSilent();
    droneIsSafeAndSmooth();
    droneMovesOnlyVoicesThatDiffer();
    droneSpeedChangesTheEvolution();
    reverbIsLongAndStable();
    keysShareNotesWithTheChord();
    pluginChordsNeverClash();
    pluginChordStartsAtOnce();
    pluginNotesMoveOften();
    envOrderIsCorrect();
    std::cout << checks - failures << " of " << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
