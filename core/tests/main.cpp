#include <moodfield/AudioChoice.h>
#include <moodfield/ChordWalk.h>
#include <moodfield/ControlMap.h>
#include <moodfield/CounterMelody.h>
#include <moodfield/DronePreview.h>
#include <moodfield/EnvConfig.h>
#include <moodfield/Fade.h>
#include <moodfield/LoopMelody.h>
#include <moodfield/MasterStage.h>
#include <moodfield/NoteWeaver.h>
#include <moodfield/Parts.h>
#include <moodfield/RunningLine.h>
#include <moodfield/SafetyStage.h>
#include <moodfield/StepClock.h>
#include <moodfield/TestTone.h>
#include <moodfield/ToneMotion.h>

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
    master.setVolumeDb (-39.0f);
    master.prepare (48000.0);
    std::vector<float> data (4800, 1.0e20f);
    data[100] = std::numeric_limits<float>::infinity();
    auto* channel = data.data();
    safety.process (&channel, 1, 4800);
    master.process (&channel, 1, 4800);
    CHECK (master.lastPeak() <= 0.0101f);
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

    notes[0] = 45;
    auto events = weaver.update (notes, 1000, 100);
    CHECK (events.size() == 1 && events[0].note == 45 && events[0].on); // The old note still sounds.
    int blocks = 0;
    while (weaver.update (notes, 1000, 100).empty() && blocks < 100)
        ++blocks;
    CHECK (blocks == 9);
    notes[0] = 47;
    CHECK (weaver.update (notes, 1000, 100).size() == 2); // A step ends the old note at once.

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

static void chordsMoveInEveryMoodAndNeverClash()
{
    for (int mood = 0; mood < ChordWalk::numMoods; ++mood)
    {
        ChordWalk walk;
        walk.setMood (mood);
        walk.prepare (48000.0);
        auto last = walk.notes();
        int changes = 0, bassChanges = 0, clashes = 0, close = 0, doubles = 0, mostAtOnce = 0, outside = 0;
        double still = 0.0, longestStill = 0.0;
        for (int block = 0; block < 100 * 600; ++block) // Ten minutes.
        {
            walk.process (480);
            const auto now = walk.notes();
            int moved = 0;
            for (std::size_t a = 0; a < now.size(); ++a)
            {
                moved += now[a] != last[a];
                outside += now[a] < 33 || now[a] > 76;
                for (std::size_t b = a + 1; b < now.size(); ++b)
                {
                    const auto distance = std::abs (now[a] - now[b]) % 12;
                    clashes += distance == 1 || distance == 11;
                    doubles += now[a] == now[b];
                    close += std::abs (now[a] - now[b]) < 3;
                }
            }
            changes += moved;
            bassChanges += now[0] != last[0];
            mostAtOnce = std::max (mostAtOnce, moved);
            still = moved > 0 ? 0.0 : still + 0.01;
            longestStill = std::max (longestStill, still);
            last = now;
        }
        std::cout << "chords of mood " << mood << " in ten minutes: " << changes << " note changes, " << bassChanges
                  << " bass changes, longest wait " << longestStill << " s, " << doubles << " doubled blocks, " << close << " close blocks\n";
        CHECK (clashes == 0);
        CHECK (outside == 0);
        CHECK (close < 600); // Less than 1 % of the time, while a chord changes.
        CHECK (changes > 60 && bassChanges >= 15);
        CHECK (longestStill < 16.0);
        CHECK (mostAtOnce == 1);
    }

    ChordWalk walk;
    walk.prepare (48000.0);
    const auto start = walk.notes();
    walk.nextChord();
    walk.process (96000);
    CHECK (walk.notes()[0] != start[0]);
}

static void allPartsTogetherStayOpen()
{
    // The last run changes the mood every 11 seconds.
    for (int mood = 0; mood <= ChordWalk::numMoods; ++mood)
    {
        ChordWalk walk;
        walk.setMood (mood);
        walk.prepare (48000.0);
        std::array<LoopMelody, 3> lines; // Two melodies and one line of single notes.
        for (int i = 0; i < 3; ++i)
            lines[static_cast<std::size_t> (i)].prepare (48000.0, i);
        lines[2].setSingle (true);

        std::array<std::array<int, 4>, 3> last {};
        std::array<int, 3> starts {};
        int chordOnly = 0;
        int minorSeconds = 0, closeStarts = 0, twoAtOnce = 0, outside = 0, same = 0;
        for (int block = 0; block < 100 * 600; ++block) // Ten minutes.
        {
            if (mood == ChordWalk::numMoods && block % 1100 == 0)
                walk.setMood ((block / 1100 * 3) % ChordWalk::numMoods);
            walk.process (480);
            const auto clash = [] (int a, int b) { return std::abs (a - b) % 12 == 1 || std::abs (a - b) % 12 == 11; };
            for (std::size_t a = 0; a < 4; ++a)
                for (std::size_t b = a + 1; b < 4; ++b)
                    chordOnly += clash (walk.notes()[a], walk.notes()[b]);
            for (std::size_t k = 0; k < lines.size(); ++k)
            {
                std::vector<int> others (walk.notes().begin(), walk.notes().end());
                for (std::size_t m = 0; m < lines.size(); ++m)
                    if (m != k)
                        others.insert (others.end(), lines[m].notes().begin(), lines[m].notes().end());
                lines[k].process (walk.notes(), others, 1.0f, 480);

                const auto now = lines[k].notes();
                for (std::size_t v = 0; v < now.size(); ++v)
                    if (now[v] >= 0 && now[v] != last[k][v])
                    {
                        ++starts[k];
                        outside += now[v] < 60 || now[v] > 87;
                        for (auto other : others)
                            closeStarts += other >= 0 && std::abs (other - now[v]) < 3;
                    }
                last[k] = now;
            }
            twoAtOnce += std::count_if (last[2].begin(), last[2].end(), [] (int n) { return n >= 0; }) > 1;
            same += last[0] == last[1] && last[0][0] >= 0;

            std::vector<int> all (walk.notes().begin(), walk.notes().end());
            for (const auto& line : last)
                for (auto note : line)
                    if (note >= 0)
                        all.push_back (note);
            for (std::size_t a = 0; a < all.size(); ++a)
                for (std::size_t b = a + 1; b < all.size(); ++b)
                    minorSeconds += std::abs (all[a] - all[b]) % 12 == 1 || std::abs (all[a] - all[b]) % 12 == 11;
        }
        std::cout << "mood " << mood << " in ten minutes: melodies " << starts[0] << " and " << starts[1] << " notes, single " << starts[2] << " notes, clashes " << minorSeconds << ", in the chord alone " << chordOnly << "\n";
        CHECK (minorSeconds == 0);
        CHECK (closeStarts == 0); // Every new note is at least a third away from the others.
        CHECK (outside == 0 && twoAtOnce == 0 && same < 600);
        CHECK (starts[0] > 100 && starts[1] > 100 && starts[2] > 40 && starts[2] < starts[0]);
    }
}

static void soundingNotesHaveNoMinorSecond()
{
    // What the synth really gets, with the overlap of old and new notes, while the mood changes.
    ChordWalk walk;
    walk.prepare (48000.0);
    NoteWeaver chordTrack, bassTrack;
    int wrong = 0, steps = 0, most = 0;
    for (int block = 0; block < 100 * 600; ++block)
    {
        if (block % 700 == 0)
            walk.setMood ((block / 700 * 2) % ChordWalk::numMoods);
        walk.process (480);
        chordTrack.update (walk.notes(), 48000, 480);
        bassTrack.update (std::span (walk.notes()).first (1), 48000, 480, walk.notes());
        std::vector<int> all;
        for (int note = 0; note < 128; ++note)
            if (chordTrack.isSounding (note) || bassTrack.isSounding (note))
                all.push_back (note);
        most = std::max (most, static_cast<int> (all.size()));
        for (auto a : all)
            for (auto b : all)
            {
                wrong += (b - a) % 12 == 1 || (b - a) % 12 == 11;
                steps += b - a == 2;
            }
    }
    std::cout << "sounding notes over many mood changes: " << wrong << " minor seconds, " << steps << " blocks with a step, " << most << " notes at most\n";
    CHECK (wrong == 0);
    CHECK (steps < 600);
    CHECK (most > 4); // Old and new notes still overlap.
}

static void controllerIsLearnedAndFollows()
{
    using Map = ControlMap;
    Map map ({ { "level", Map::Kind::knob }, { "pan", Map::Kind::knob, 0, true }, { "mood", Map::Kind::knob, 5 },
               { "mute", Map::Kind::button }, { "solo", Map::Kind::button }, { "next", Map::Kind::trigger } });
    const auto cc = [] (int number) { return Map::Control { "BCR", 2, number }; };
    double now = 0.0;
    const auto turn = [&] (int number, int value, double wait = 1000.0) { now += wait; return map.receive (cc (number), value, now); };

    CHECK (! turn (81, 50)); // Nothing is linked yet.
    map.learn (0, true);
    CHECK (! turn (65, 127) && ! map.binding (0)); // A button can not become a knob.
    turn (81, 50);
    turn (81, 51, 10.0); // The first knob still moves.
    CHECK (map.binding (0)->control == cc (81) && map.learning() == 1u);
    turn (82, 60);
    turn (83, 70);
    turn (65, 127);            // Stays on until the next press.
    turn (66, 127);
    turn (66, 0, 120.0);       // Goes off with the finger.
    CHECK (map.learning() == 5u);
    turn (67, 127);
    CHECK (! map.learning() && map.binding (5)->control == cc (67));
    CHECK (! map.binding (3)->momentary && map.binding (4)->momentary);

    auto event = turn (81, 127);
    CHECK (event && event->target == 0 && event->value == 1.0f);
    CHECK (! map.receive ({ "Other", 2, 81 }, 5, now) && ! map.receive ({ "BCR", 1, 81 }, 5, now));
    CHECK (turn (82, 63)->value == 0.5f && turn (82, 64)->value == 0.5f);
    CHECK (turn (83, 40)->value == 0.25f);
    CHECK (turn (65, 0)->target == 3 && turn (65, 127)->target == 3); // Each message is one press.
    CHECK (turn (66, 127)->target == 4 && ! turn (66, 0));
    CHECK (turn (67, 0)->target == 5);

    // The rings.
    turn (81, 20);
    CHECK (! map.feedback (0, 0.9f, now + 100.0)); // The hand is still there.
    const auto sent = map.feedback (0, 0.9f, now + 300.0);
    CHECK (sent && sent->value == 114 && sent->control == cc (81));
    CHECK (! map.feedback (0, 0.9f, now + 400.0));
    CHECK (! map.feedback (2, 0.25f, now + 400.0)); // The knob is at 40, which is already this mood.
    CHECK (map.feedback (2, 0.5f, now + 400.0)->value == 64);
    CHECK (map.feedback (3, 0.0f, now + 400.0)->value == 0);
    CHECK (map.feedback (4, 1.0f, now + 400.0)->value == 127);
    map.sendAllAgain();
    CHECK (map.feedback (0, 0.9f, now + 500.0)->value == 114);
    CHECK (! map.feedback (0, std::numeric_limits<float>::quiet_NaN(), now + 500.0));

    map.learn (1, false); // The same knob moves to another control.
    turn (81, 30);
    CHECK (! map.learning() && ! map.binding (0) && map.binding (1)->control == cc (81));
    map.forget (1);
    CHECK (! turn (81, 40));
}

static void boostKeepsTheCeiling()
{
    SafetyStage safety;
    safety.setBoostDb (10.0f);
    safety.prepare (48000.0);
    std::vector<float> data (4800);
    for (std::size_t i = 0; i < data.size(); ++i)
        data[i] = 0.1f * std::sin (0.05f * static_cast<float> (i));
    auto* channel = data.data();
    safety.process (&channel, 1, 4800);
    CHECK (std::abs (safety.lastPeak() - 0.3162f) < 0.002f); // 10 dB more, and clean.
    std::fill (data.begin(), data.end(), 0.9f);
    safety.process (&channel, 1, 4800);
    CHECK (safety.lastPeak() <= SafetyStage::ceiling);
    std::fill (data.begin(), data.end(), 3.0e38f);
    safety.process (&channel, 1, 4800);
    CHECK (safety.lastPeak() <= SafetyStage::ceiling && std::isfinite (data[100]));
}

static void toneMotionMovesAndStaysSafe()
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        // Returns the quietest and the loudest second, left and right together.
        const auto run = [rate] (float brightness, float movement, float step)
        {
            ToneMotion motion;
            motion.setBrightness (brightness);
            motion.setMovement (movement);
            motion.prepare (rate);
            const auto second = static_cast<int> (rate);
            std::vector<float> left (static_cast<std::size_t> (second)), right (left.size());
            double low = 1.0e9, high = 0.0;
            float phase = 0.0f;
            for (int s = 0; s < 40; ++s)
            {
                for (std::size_t i = 0; i < left.size(); ++i)
                {
                    left[i] = right[i] = 0.25f * std::sin (phase);
                    phase = std::fmod (phase + step / static_cast<float> (rate), 6.2831853f);
                }
                motion.process (left.data(), right.data(), second);
                double sum = 0.0;
                for (std::size_t i = 0; i < left.size(); ++i)
                    sum += static_cast<double> (left[i]) * left[i] + static_cast<double> (right[i]) * right[i];
                low = std::min (low, std::sqrt (sum / second));
                high = std::max (high, std::sqrt (sum / second));
            }
            return std::pair { low, high };
        };
        constexpr float bass = 1000.0f, treble = 40000.0f; // Radians per second: 160 Hz and 6.4 kHz.
        const auto still = run (0.75f, 0.0f, bass), moving = run (0.75f, 1.0f, bass);
        CHECK (still.second - still.first < 0.01 && still.first > 0.22);   // No movement leaves a low note alone.
        CHECK (moving.second > moving.first * 1.3 && moving.second < 0.3); // It moves and never gets louder.
        CHECK (run (0.2f, 0.0f, treble).second < run (1.0f, 0.0f, treble).first * 0.1);

        ToneMotion motion;
        motion.prepare (rate);
        std::vector<float> left (1000, 1.0e20f), right (1000, std::numeric_limits<float>::quiet_NaN());
        motion.process (left.data(), right.data(), 1000);
        CHECK (std::all_of (left.begin(), left.end(), [] (float x) { return std::isfinite (x); }));
        CHECK (std::all_of (right.begin(), right.end(), [] (float x) { return std::isfinite (x); }));
    }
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
        CHECK (pitch % 12 == 0 || pitch % 12 == 3 || pitch % 12 == 5 || pitch % 12 == 7 || pitch % 12 == 10);
}

static void densityAndLengthShapeEveryPart()
{
    constexpr std::array chord { 38, 57, 64, 66 + 1 };
    const auto count = [&] (float density) { const auto part = chordPart (chord, density); return std::count_if (part.begin(), part.end(), [] (int n) { return n >= 0; }); };
    CHECK (count (0.0f) == 1 && count (0.17f) == 2 && count (0.5f) == 4 && count (1.0f) >= 5);
    CHECK (chordPart (chord, 0.0f)[0] == 38);

    // Returns the starts and the seconds with sound in ten minutes. The chord changes by itself.
    const auto bass = [] (float density, float seconds)
    {
        ChordWalk walk;
        walk.prepare (48000.0);
        BassPart part;
        part.prepare (48000.0);
        part.setDensity (density);
        part.setSeconds (seconds);
        int starts = 0, wrong = 0, last = -1;
        double sounding = 0.0;
        for (int block = 0; block < 100 * 600; ++block)
        {
            walk.process (480);
            part.process (walk.notes(), 1.0f, 480);
            const auto now = part.note();
            starts += now >= 0 && now != last;
            sounding += now >= 0 ? 0.01 : 0.0;
            wrong += now >= 0 && now != walk.notes()[0] && now != walk.notes()[0] + 12;
            last = now;
        }
        CHECK (wrong == 0);
        return std::pair { starts, sounding };
    };
    const auto rare = bass (0.0f, 0.5f), middle = bass (0.5f, 0.5f), busy = bass (1.0f, 0.2f), held = bass (0.5f, heldForever), longer = bass (1.0f, 5.0f);
    std::cout << "bass in ten minutes: " << rare.first << " rare, " << middle.first << " middle, " << busy.first << " busy, " << held.first << " held\n";
    CHECK (rare.first >= 15 && rare.first < 40 && middle.first > 90 && busy.first > 800);
    CHECK (std::abs (rare.second - 0.5 * rare.first) < 1.0);
    CHECK (held.first < 60 && held.second > 599.0); // It sounds all the time and never starts again.
    CHECK (longer.first > 800);                     // A long note makes room for the next one.

    const auto melody = [] (float density, float seconds, bool single)
    {
        ChordWalk walk;
        walk.prepare (48000.0);
        LoopMelody line;
        line.prepare (48000.0);
        line.setSingle (single);
        line.setDensity (density);
        line.setSeconds (seconds);
        std::array last { -1, -1, -1, -1 };
        int starts = 0, wrong = 0;
        double sounding = 0.0;
        for (int block = 0; block < 100 * 600; ++block)
        {
            if (block % 1100 == 0)
                walk.setMood (block / 1100 % ChordWalk::numMoods);
            walk.process (480);
            line.process (walk.notes(), {}, 1.0f, 480);
            for (std::size_t v = 0; v < last.size(); ++v)
            {
                const auto now = line.notes()[v];
                starts += now >= 0 && now != last[v];
                sounding += now >= 0 ? 0.01 : 0.0;
                for (auto other : walk.notes())
                    wrong += now >= 0 && (std::abs (now - other) % 12 == 1 || std::abs (now - other) % 12 == 11);
                last[v] = now;
            }
        }
        CHECK (wrong == 0);
        return std::pair { starts, sounding };
    };
    for (bool single : { false, true })
    {
        const auto few = melody (0.0f, 1.0f, single), some = melody (0.5f, 1.0f, single), many = melody (1.0f, 1.0f, single);
        const auto hold = melody (0.5f, heldForever, single);
        std::cout << (single ? "single notes" : "melody") << " in ten minutes: " << few.first << " rare, " << some.first << " middle, " << many.first << " busy\n";
        CHECK (few.first > 2 && few.first * 4 < some.first && some.first * 3 < many.first * 2);
        CHECK (some.second < 1.02 * some.first && hold.second > some.second * 2.0);
    }
    CHECK (noteSeconds (1.0f) == heldForever && std::abs (noteSeconds (0.0f) - 0.1f) < 0.001f && noteSeconds (0.99f) < 12.0f);
}

static void meterShowsTheLevelBeforeTheLimiter()
{
    SafetyStage safety;
    safety.prepare (48000.0);
    std::vector<float> left (480, 0.25f), right (480, 0.5f);
    std::array channels { left.data(), right.data() };
    safety.process (channels.data(), 2, 480);
    CHECK (safety.inputPeak (0) == 0.25f && safety.inputPeak (1) == 0.5f && safety.lowestGain() == 1.0f);
    std::fill (left.begin(), left.end(), 2.0f);
    safety.process (channels.data(), 2, 480);
    CHECK (safety.inputPeak (0) == 2.0f && std::abs (safety.lowestGain() - 0.4456f) < 0.001f);
}

static void fullBrightnessLeavesTheSoundAlone()
{
    ToneMotion motion;
    motion.setBrightness (1.0f);
    motion.setMovement (0.0f);
    motion.prepare (48000.0);
    std::vector<float> left (4800), right (4800);
    for (std::size_t i = 0; i < left.size(); ++i)
        left[i] = right[i] = 0.5f * std::sin (1.9f * static_cast<float> (i)); // 14.5 kHz.
    const auto before = left;
    motion.process (left.data(), right.data(), 4800);
    float difference = 0.0f;
    for (std::size_t i = 0; i < left.size(); ++i)
        difference = std::max (difference, std::abs (left[i] - before[i]));
    CHECK (difference < 1.0e-5f);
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

static void clockKeepsPluginsInStep()
{
    for (float speed : { 0.25f, 0.5f, 0.84f, 1.0f, 1.41f, 2.0f, 5.7f, 8.0f })
    {
        StepClock clock;
        clock.prepare (48000.0);
        std::int64_t ticks = 0;
        int wrong = 0;
        for (int block = 0; block < 9000; ++block)
        {
            clock.process (speed, 512);
            clock.eachTick (4, [&] (std::int64_t tick, int sample) { wrong += tick != ticks++ || sample < 0 || sample >= 512; });
        }
        CHECK (wrong == 0);
        CHECK (std::abs (static_cast<double> (ticks) - 9000 * 512 / 48000.0 * speed / 0.6 * 4) < 2.0);
        CHECK (clock.tempo() >= 70.0 && clock.tempo() < 140.0);
        const auto beatsPerStep = std::log2 (clock.beats() / clock.steps());
        CHECK (std::abs (beatsPerStep - std::round (beatsPerStep)) < 1.0e-6); // Half, one, two or four beats.
    }
}

/** Runs a line through the weaver for ten minutes, with all moods, and looks at every note. */
static void runningLinesFollowTheHarmony()
{
    for (auto kind : { RunningLine::Kind::arpeggio, RunningLine::Kind::rhythm })
        for (int style = 0; style < 4; ++style)
            for (float density : { 0.0f, 0.5f, 1.0f })
            {
                ChordWalk walk;
                walk.prepare (48000.0);
                StepClock clock;
                clock.prepare (48000.0);
                RunningLine line;
                line.prepare (1);
                line.setKind (kind);
                line.setStyle (style);
                line.setDensity (density);
                line.setSeconds (0.1f);
                NoteWeaver weaver;
                int starts = 0, wrong = 0, order = 0, sounding = 0, onBeat = 0;
                std::vector<int> pitches;
                for (int block = 0; block < 48000 * 600 / 512; ++block)
                {
                    if (block % 1100 == 0)
                        walk.setMood (block / 1100 % ChordWalk::numMoods);
                    walk.process (512);
                    clock.process (1.0f, 512);
                    line.process (walk.notes(), {}, clock, 48000.0, 512);
                    int before = 0;
                    for (const auto& event : weaver.play (line.events()))
                    {
                        order += event.sample < before || event.sample >= 512;
                        before = event.sample;
                        sounding += event.on ? 1 : -1;
                        order += sounding < 0 || sounding > 1;
                        if (! event.on)
                            continue;
                        ++starts;
                        pitches.push_back (event.note);
                        const auto steps = clock.steps() + event.sample / 48000.0 / 0.6;
                        onBeat += std::abs (steps - std::round (steps)) < 0.001;
                        for (auto c : walk.notes())
                        {
                            const auto distance = std::abs (event.note - c);
                            wrong += distance != 0 && (distance < 3 || distance % 12 == 1 || distance % 12 == 11);
                        }
                    }
                }
                std::sort (pitches.begin(), pitches.end());
                const auto range = std::unique (pitches.begin(), pitches.end()) - pitches.begin();
                if (kind == RunningLine::Kind::rhythm && style < 3)
                    CHECK (pitches[static_cast<std::size_t> (range) - 1] <= 45); // Only the bass of the chord.
                if (kind == RunningLine::Kind::arpeggio)
                    CHECK (range > 8);
                CHECK (wrong == 0 && order == 0);
                CHECK (starts >= 400 && starts <= 8100);
                if (kind == RunningLine::Kind::rhythm && (style == RunningLine::rolling || (style == RunningLine::offBeat && density < 0.4f)))
                    CHECK (onBeat == 0);
                weaver.releaseAll();
                for (int note = 0; note < 128; ++note)
                    CHECK (! weaver.isSounding (note));
            }
}

static void secondMelodyKeepsItsPlace()
{
    for (int relation = 0; relation < CounterMelody::numRelations; ++relation)
        for (float density : { 0.0f, 0.5f, 1.0f })
        {
            ChordWalk walk;
            walk.prepare (48000.0);
            LoopMelody first;
            first.prepare (48000.0, 2);
            CounterMelody second;
            second.prepare (48000.0, 3);
            second.setRelation (relation);
            second.setDensity (density);
            int starts = 0, wrongSide = 0, clash = 0, jumps = 0, contrary = 0, along = 0, last = -1, lastPitch = -1;
            int leadBefore = -1, leadNow = -1;
            std::uint32_t heard = 0;
            for (int block = 0; block < 100 * 1200; ++block)
            {
                if (block % 1100 == 0)
                    walk.setMood (block / 1100 % ChordWalk::numMoods);
                walk.process (480);
                const std::array mine { second.note() };
                first.process (walk.notes(), mine, 1.0f, 480);
                const auto lead = first.lead();
                if (lead.starts != heard)
                {
                    heard = lead.starts;
                    leadBefore = leadNow;
                    leadNow = lead.note;
                }
                second.process (walk.notes(), first.notes(), lead, 1.0f, 480);
                const auto note = second.note();
                if (note >= 0)
                {
                    wrongSide += lead.highest >= 0 && ((relation == CounterMelody::higher && note <= lead.highest) || (relation == CounterMelody::lower && note >= lead.lowest));
                    for (auto c : walk.notes())   clash += std::abs (note - c) % 12 == 1 || std::abs (note - c) % 12 == 11;
                    for (auto c : first.notes())  clash += c >= 0 && (std::abs (note - c) % 12 == 1 || std::abs (note - c) % 12 == 11);
                    if (note != last)
                    {
                        ++starts;
                        jumps += lastPitch >= 0 && std::abs (note - lastPitch) > 12;
                        if (lastPitch >= 0 && leadBefore >= 0 && leadNow != leadBefore)
                            ((note - lastPitch) * (leadNow - leadBefore) < 0 ? contrary : along) += 1;
                        lastPitch = note;
                    }
                }
                last = note;
            }
            std::cout << "second melody " << relation << " at " << density << ": " << starts << " notes in 20 minutes, " << jumps << " large jumps, " << contrary << " against and " << along << " along\n";
            CHECK (wrongSide == 0 && clash == 0);
            CHECK (starts > 8 && starts < 700);
            CHECK (relation == CounterMelody::higher || relation == CounterMelody::lower || jumps == 0);
            CHECK (relation != CounterMelody::answer || along == 0);
        }
}

int main()
{
    clockKeepsPluginsInStep();
    runningLinesFollowTheHarmony();
    secondMelodyKeepsItsPlace();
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
    keysShareNotesWithTheChord();
    chordsMoveInEveryMoodAndNeverClash();
    allPartsTogetherStayOpen();
    boostKeepsTheCeiling();
    controllerIsLearnedAndFollows();
    soundingNotesHaveNoMinorSecond();
    toneMotionMovesAndStaysSafe();
    densityAndLengthShapeEveryPart();
    meterShowsTheLevelBeforeTheLimiter();
    fullBrightnessLeavesTheSoundAlone();
    envOrderIsCorrect();
    std::cout << checks - failures << " of " << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
