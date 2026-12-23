#include <moodfield/AudioChoice.h>
#include <moodfield/EnvConfig.h>
#include <moodfield/Fade.h>
#include <moodfield/SafetyStage.h>
#include <moodfield/TestTone.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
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
    envOrderIsCorrect();
    std::cout << checks - failures << " of " << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
