#include <JuceHeader.h>
#include "dsp/EffectizEngine.h"
#include "model/FxTypes.h"
#include "model/PresetLibrary.h"
#include "model/TimelineAudioStore.h"
#include <cmath>
#include <iostream>

using namespace effectiz;

namespace
{

constexpr double kSampleRate = 44100.0;
constexpr double kBpm = 120.0;

juce::AudioBuffer<float> makeSyntheticVocal(double durationSeconds)
{
    const int numSamples = static_cast<int>(kSampleRate * durationSeconds);
    juce::AudioBuffer<float> buf(2, numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        const double t = static_cast<double>(i) / kSampleRate;
        const double vibrato = 1.0 + 0.008 * std::sin(2.0 * effectiz::dsp::kTwoPi * 5.2 * t);
        const double f0 = 220.0 * vibrato;
        const double phraseEnv = 0.5 + 0.5 * std::sin(effectiz::dsp::kTwoPi * 1.5 * t);
        const float sample = static_cast<float>(
            (0.45 * std::sin(effectiz::dsp::kTwoPi * f0 * t)
           + 0.25 * std::sin(effectiz::dsp::kTwoPi * f0 * 2.0 * t)
           + 0.14 * std::sin(effectiz::dsp::kTwoPi * f0 * 3.0 * t)
           + 0.06 * std::sin(effectiz::dsp::kTwoPi * f0 * 4.0 * t))
            * (0.25 + 0.75 * phraseEnv) * 0.72);
        buf.setSample(0, i, sample);
        buf.setSample(1, i, sample);
    }
    return buf;
}

bool checkSignalHealth(const juce::AudioBuffer<float>& buf, float& maxPeakOut, double& rmsOut)
{
    double sumSq = 0.0;
    float peak = 0.0f;
    const int n = buf.getNumSamples();
    const int chs = buf.getNumChannels();
    for (int c = 0; c < chs; ++c)
    {
        const float* p = buf.getReadPointer(c);
        for (int i = 0; i < n; ++i)
        {
            const float s = p[i];
            if (!std::isfinite(s))
                return false;
            const float a = std::abs(s);
            if (a > peak) peak = a;
            sumSq += static_cast<double>(s) * static_cast<double>(s);
        }
    }
    maxPeakOut = peak;
    rmsOut = std::sqrt(sumSq / static_cast<double>(juce::jmax(1, n * chs)));
    return peak <= 1.05f;
}

double computeDiffRms(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    double sumSq = 0.0;
    const int n = juce::jmin(a.getNumSamples(), b.getNumSamples());
    for (int i = 0; i < n; ++i)
    {
        const double dL = a.getSample(0, i) - b.getSample(0, i);
        const double dR = a.getSample(1, i) - b.getSample(1, i);
        sumSq += 0.5 * (dL * dL + dR * dR);
    }
    return std::sqrt(sumSq / static_cast<double>(juce::jmax(1, n)));
}

} // namespace

int main()
{
    int failures = 0;
    auto check = [&](bool cond, const juce::String& label)
    {
        if (cond)
            std::cout << "[PASS] " << label << "\n";
        else
        {
            std::cerr << "[FAIL] " << label << "\n";
            ++failures;
        }
    };

    PresetLibrary presets;
    const auto dryFull = makeSyntheticVocal(4.0); // 8 beats at 120 BPM

    std::array<float, kNumFxTypes> fullMix{};
    for (int i = 0; i < kNumFxTypes; ++i)
        fullMix[static_cast<size_t>(i)] = 1.0f;

    // 1. Test every single FX engine individually
    for (int t = 0; t < kNumFxTypes; ++t)
    {
        const auto fx = static_cast<FxType>(t);
        TimelineAudioStore store;
        store.prepare(kSampleRate);
        store.setAudioBuffer(dryFull, kSampleRate, "TestVocal");

        RegionSnapshot snap;
        FxRegion r;
        r.id = static_cast<uint32_t>(t + 1);
        r.type = fx;
        r.startBeat = 1.0;
        r.endBeat = 5.0;
        r.presetIndex = 0;
        r.throwTimeIdx = 0; // 1/8
        r.throwStyleIdx = 4; // SPACE
        snap.add(r);

        effectiz::dsp::EffectizEngine engine;
        engine.prepare(kSampleRate);
        engine.rebuildReverseCache(store, snap, presets, kBpm);

        juce::AudioBuffer<float> wet(dryFull);
        constexpr int kBlock = 512;
        for (int pos = 0; pos < wet.getNumSamples(); pos += kBlock)
        {
            const int n = juce::jmin(kBlock, wet.getNumSamples() - pos);
            juce::AudioBuffer<float> view(wet.getArrayOfWritePointers(), 2, pos, n);
            const double startBeat = (static_cast<double>(pos) / kSampleRate) * (kBpm / 60.0);
            engine.processBlock(view, startBeat, kBpm, snap, presets, fullMix, 1.0f, true, pos);
        }

        float peak = 0.0f;
        double rms = 0.0;
        const bool healthy = checkSignalHealth(wet, peak, rms);
        const double diff = computeDiffRms(dryFull, wet);

        std::cout << "  -> " << getFxName(fx)
                  << " | peak=" << peak
                  << " rms=" << rms
                  << " diffVsDry=" << diff << "\n";

        check(healthy, juce::String(getFxName(fx)) + " finite & bounded (peak <= 1.05)");
        check(diff > 0.01, juce::String(getFxName(fx)) + " produces audible wet change");
    }

    // 2. Test overlapping multi-FX regions (Stutter + Throw + Reverse + Riser)
    {
        TimelineAudioStore store;
        store.prepare(kSampleRate);
        store.setAudioBuffer(dryFull, kSampleRate, "OverlapTest");

        RegionSnapshot snap;
        FxRegion r1; r1.id = 1; r1.type = FxType::Stutter; r1.startBeat = 1.0; r1.endBeat = 3.0; r1.presetIndex = 0;
        FxRegion r2; r2.id = 2; r2.type = FxType::Throw;   r2.startBeat = 2.0; r2.endBeat = 4.0; r2.throwTimeIdx = 1; r2.throwStyleIdx = 0;
        FxRegion r3; r3.id = 3; r3.type = FxType::Reverse; r3.startBeat = 3.0; r3.endBeat = 5.0; r3.presetIndex = 1;
        FxRegion r4; r4.id = 4; r4.type = FxType::Riser;   r4.startBeat = 3.5; r4.endBeat = 6.5; r4.presetIndex = 1;
        snap.add(r1); snap.add(r2); snap.add(r3); snap.add(r4);

        effectiz::dsp::EffectizEngine engine;
        engine.prepare(kSampleRate);
        engine.rebuildReverseCache(store, snap, presets, kBpm);

        juce::AudioBuffer<float> wet(dryFull);
        constexpr int kBlock = 256;
        for (int pos = 0; pos < wet.getNumSamples(); pos += kBlock)
        {
            const int n = juce::jmin(kBlock, wet.getNumSamples() - pos);
            juce::AudioBuffer<float> view(wet.getArrayOfWritePointers(), 2, pos, n);
            const double startBeat = (static_cast<double>(pos) / kSampleRate) * (kBpm / 60.0);
            engine.processBlock(view, startBeat, kBpm, snap, presets, fullMix, 1.0f, true, pos);
        }

        float peak = 0.0f;
        double rms = 0.0;
        check(checkSignalHealth(wet, peak, rms), "Overlapping multi-FX signal finite & bounded");
        check(computeDiffRms(dryFull, wet) > 0.05, "Overlapping multi-FX audibly transforms vocal");

        // 3. Test offline 24-bit WAV export & readback
        const auto tempWav = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                 .getChildFile("effectiz_selftest_out.wav");
        juce::String err;
        const bool exported = effectiz::dsp::EffectizEngine::renderOfflineToWav(
            store, snap, presets, fullMix, 1.0f, kBpm, tempWav, err);
        check(exported, "Offline 24-bit WAV export succeeded (" + err + ")");

        if (exported)
        {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(tempWav));
            check(reader != nullptr && reader->numChannels == 2 && reader->lengthInSamples > dryFull.getNumSamples(),
                  "Exported WAV is valid stereo with tail");
            tempWav.deleteFile();
        }
    }

    // 4. Test TimelineAudioStore live capture + readback parity
    {
        TimelineAudioStore store;
        store.prepare(kSampleRate);
        const int capLen = 2048;
        juce::AudioBuffer<float> in(2, capLen);
        for (int i = 0; i < capLen; ++i)
        {
            const float v = std::sin(static_cast<float>(i) * 0.05f) * 0.6f;
            in.setSample(0, i, v);
            in.setSample(1, i, -v);
        }
        store.writeLiveBlock(1024, in, capLen);
        std::vector<float> outL(capLen), outR(capLen);
        store.readRange(1024, outL.data(), outR.data(), capLen);
        float maxErr = 0.0f;
        for (int i = 0; i < capLen; ++i)
        {
            maxErr = juce::jmax(maxErr, std::abs(outL[static_cast<size_t>(i)] - in.getSample(0, i)));
            maxErr = juce::jmax(maxErr, std::abs(outR[static_cast<size_t>(i)] - in.getSample(1, i)));
        }
        check(maxErr < 1.0e-6f && store.hasAudio(), "TimelineAudioStore live capture readback parity");
    }

    // 5. Test FxRegion XML serialization round-trip
    {
        FxRegion orig;
        orig.id = 42;
        orig.type = FxType::Riser;
        orig.startBeat = 3.25;
        orig.endBeat = 7.75;
        orig.presetIndex = 4;
        orig.throwTimeIdx = 2;
        orig.throwStyleIdx = 5;
        orig.mixOverride = 0.77f;
        orig.shape = EnvelopeShape::Bell;

        std::unique_ptr<juce::XmlElement> xml(orig.toXml());
        const auto copy = FxRegion::fromXml(*xml);
        const bool match = (copy.id == orig.id)
                        && (copy.type == orig.type)
                        && (std::abs(copy.startBeat - orig.startBeat) < 1.0e-6)
                        && (std::abs(copy.endBeat - orig.endBeat) < 1.0e-6)
                        && (copy.presetIndex == orig.presetIndex)
                        && (copy.throwTimeIdx == orig.throwTimeIdx)
                        && (copy.throwStyleIdx == orig.throwStyleIdx)
                        && (std::abs(copy.mixOverride - orig.mixOverride) < 1.0e-5f)
                        && (copy.shape == orig.shape);
        check(match, "FxRegion XML serialization round-trip");
    }

    // 6. Regression test: live DAW capture starting late in timeline (Bars 17-20, beats 64..80 at 121 BPM)
    {
        constexpr double testBpm = 121.0;
        TimelineAudioStore store;
        store.prepare(kSampleRate);

        const int64_t startSamp = store.beatToSample(64.0, testBpm);
        const int64_t endSamp   = store.beatToSample(80.0, testBpm);
        const int capLen = static_cast<int>(endSamp - startSamp);

        // First write silence at beat 0..4 to mimic DAW pre-roll
        juce::AudioBuffer<float> silence(2, 1024);
        silence.clear();
        store.writeLiveBlock(0, silence, 1024);

        // Now write real vocal audio at bars 17-20
        juce::AudioBuffer<float> vocal(2, capLen);
        for (int i = 0; i < capLen; ++i)
        {
            const float s = std::sin(static_cast<float>(i) * 0.04f) * 0.55f;
            vocal.setSample(0, i, s);
            vocal.setSample(1, i, s);
        }
        store.writeLiveBlock(startSamp, vocal, capLen);

        const double sigStartB = store.getSignalStartBeat(testBpm);
        const double sigEndB   = store.getSignalEndBeat(testBpm);
        check(std::abs(sigStartB - 64.0) < 0.05 && std::abs(sigEndB - 80.0) < 0.05,
              "Late DAW capture tracks signalStart/End accurately (bars 17-20)");

        std::vector<float> readL(2048), readR(2048);
        store.readRange(startSamp, readL.data(), readR.data(), 2048);
        float maxRead = 0.0f;
        for (int i = 0; i < 2048; ++i)
            maxRead = juce::jmax(maxRead, std::abs(readL[static_cast<size_t>(i)]));
        check(maxRead > 0.4f, "Late DAW capture playback at beat 64 produces non-zero audio");
    }

    std::cout << "\n=== Effectiz Self-Test Finished | Failures: " << failures << " ===\n";
    return failures == 0 ? 0 : 1;
}
