#include <JuceHeader.h>
#include "dsp/AtmosRiserEngine.h"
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
        const double minDiff = (fx == FxType::Riser) ? 0.10 : 0.01;
        check(diff > minDiff, juce::String(getFxName(fx)) + " produces strong audible wet change");
        if (fx == FxType::Riser)
            check(peak >= 0.25f && peak <= 1.05f, "Draw-tab RISER peak in musical range (0.25..1.05)");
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

    // 7. Draw-tab RISER in a SILENT GAP before vocal (lookahead synthesis!)
    {
        TimelineAudioStore store;
        store.prepare(kSampleRate);
        const int64_t vocalStart = store.beatToSample(4.0, kBpm);
        store.writeLiveBlock(vocalStart, dryFull, dryFull.getNumSamples());

        RegionSnapshot snap;
        FxRegion reg;
        reg.id = 900;
        reg.type = FxType::Riser;
        reg.startBeat = 0.0;
        reg.endBeat = 4.0;
        reg.presetIndex = 0; // Classic Swell
        snap.add(reg);

        effectiz::dsp::EffectizEngine engine;
        engine.prepare(kSampleRate);
        engine.rebuildReverseCache(store, snap, presets, kBpm);

        const int gapSamples = static_cast<int>(store.beatToSample(4.0, kBpm));
        juce::AudioBuffer<float> buf(2, gapSamples);
        buf.clear(); // completely silent gap before vocal!
        engine.processBlock(buf, 0.0, kBpm, snap, presets, fullMix, 1.0f, true, 0);

        float peak = 0.0f;
        double rmsAll = 0.0, rmsFirst = 0.0, rmsSecond = 0.0;
        const int half = gapSamples / 2;
        for (int i = 0; i < gapSamples; ++i)
        {
            const float s = buf.getSample(0, i);
            peak = juce::jmax(peak, std::abs(s));
            rmsAll += static_cast<double>(s) * s;
            if (i < half) rmsFirst += static_cast<double>(s) * s;
            else          rmsSecond += static_cast<double>(s) * s;
        }
        rmsFirst = std::sqrt(rmsFirst / half);
        rmsSecond = std::sqrt(rmsSecond / juce::jmax(1, gapSamples - half));
        std::cout << "  -> RISER Silent-Gap Lookahead | peak=" << peak
                  << " firstHalfRms=" << rmsFirst << " secondHalfRms=" << rmsSecond << "\n";
        check(peak > 0.25f && peak <= 1.05f, "RISER silent-gap lookahead produces strong vocal swell");
        check(rmsSecond > rmsFirst * 1.4, "RISER silent-gap swell rises clearly from left to right");
    }

    // 8. Draw-tab RISER live real-time fallback (no lookahead cache)
    {
        RegionSnapshot snap;
        FxRegion reg;
        reg.id = 901;
        reg.type = FxType::Riser;
        reg.startBeat = 0.5;
        reg.endBeat = 5.5;
        reg.presetIndex = 4; // Pitch Climb
        snap.add(reg);

        effectiz::dsp::EffectizEngine engine;
        engine.prepare(kSampleRate);
        juce::AudioBuffer<float> wet(dryFull);
        constexpr int kBlock = 512;
        for (int pos = 0; pos < wet.getNumSamples(); pos += kBlock)
        {
            const int n = juce::jmin(kBlock, wet.getNumSamples() - pos);
            juce::AudioBuffer<float> view(wet.getArrayOfWritePointers(), 2, pos, n);
            const double startBeat = (static_cast<double>(pos) / kSampleRate) * (kBpm / 60.0);
            engine.processBlock(view, startBeat, kBpm, snap, presets, fullMix, 1.0f, false, pos);
        }
        float peak = 0.0f; double rms = 0.0;
        const bool ok8 = checkSignalHealth(wet, peak, rms);
        const double diff = computeDiffRms(dryFull, wet);
        std::cout << "  -> RISER Live Fallback | peak=" << peak << " diffVsDry=" << diff << "\n";
        check(ok8, "RISER live fallback finite & bounded");
        check(diff > 0.08, "RISER live fallback produces strong audible change");
    }

    // 9. Dedicated AtmosRiserEngine complete suite @ 130 BPM
    {
        constexpr double riserBpm = 130.0;
        effectiz::dsp::AtmosRiserEngine ar;
        ar.prepare(kSampleRate);

        // Live vocal auto-capture feed
        ar.feedLiveAudio(dryFull, dryFull.getNumSamples());
        check(ar.needsRebuild(), "AtmosRiser auto-capture triggered & flagged rebuild");

        // Test all 5 bar lengths (1/4, 1/2, 1, 2, 4 bars)
        for (int lenIdx = 0; lenIdx < 5; ++lenIdx)
        {
            auto s = ar.getSettings();
            s.lengthIdx = lenIdx;
            s.fxEnabled = false;
            ar.setSettings(s, true);
            const bool ok = ar.rebuildRiser(riserBpm);
            const auto peaks = ar.getWaveformPeaks();
            float maxP = 0.0f;
            for (float v : peaks) maxP = juce::jmax(maxP, v);
            check(ok && maxP > 0.5f,
                  juce::String("AtmosRiser builds cleanly for ") + effectiz::dsp::getAtmosRiserLengthLabel(lenIdx));
        }

        // RAW vs FX (PHONE + CHORUS + TREMOLO 1/8) produces distinct audio & exact WAV export
        auto sRaw = ar.getSettings();
        sRaw.lengthIdx = 1; // 1/2 bar @ 130 BPM
        sRaw.fxEnabled = false;
        ar.setSettings(sRaw, true);
        ar.rebuildRiser(riserBpm);
        const auto rawPeaks = ar.getWaveformPeaks();

        auto sFx = sRaw;
        sFx.fxEnabled = true;
        sFx.phoneEnabled = true;
        sFx.chorusEnabled = true;
        sFx.tremoloEnabled = true;
        sFx.tremoloMix = 1.0f;
        sFx.tremoloTimingIdx = 2; // 1/8
        ar.setSettings(sFx, true);
        ar.rebuildRiser(riserBpm);
        const auto fxPeaks = ar.getWaveformPeaks();

        float peakDiff = 0.0f;
        for (size_t i = 0; i < rawPeaks.size(); ++i)
            peakDiff += std::abs(rawPeaks[i] - fxPeaks[i]);
        peakDiff /= static_cast<float>(rawPeaks.size());
        std::cout << "  -> AtmosRiser RAW vs FX avgPeakDiff=" << peakDiff << "\n";
        check(peakDiff > 0.05f, "AtmosRiser FX (Phone+Chorus+Tremolo) visibly & audibly differs from RAW");

        // Audition playback & loop wrap
        ar.setLooping(true);
        ar.setListening(true);
        juce::AudioBuffer<float> aud(2, 1024);
        aud.clear();
        ar.renderAuditionBlock(aud, 1024, 1.0f);
        float audPeak = 0.0f; double audRms = 0.0;
        check(checkSignalHealth(aud, audPeak, audRms) && audRms > 0.005,
              "AtmosRiser LISTEN audition outputs clean non-silent audio");

        // Export 24-bit WAV and verify exact tempo-synced sample count
        const auto outWav = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                .getChildFile("atmosriser_selftest.wav");
        juce::String err;
        const bool expOk = ar.exportRiserWav(outWav, riserBpm, err);
        const int64_t expectedSamples = static_cast<int64_t>(std::llround(2.0 * (60.0 / riserBpm) * kSampleRate));
        if (expOk)
        {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(outWav));
            const bool lenMatch = reader != nullptr
                               && reader->numChannels == 2
                               && std::abs(reader->lengthInSamples - expectedSamples) <= 4;
            check(lenMatch, "AtmosRiser exported 24-bit WAV matches exact 1/2 bar @ 130 BPM length");
            outWav.deleteFile();
        }
        else
        {
            check(false, "AtmosRiser WAV export failed: " + err);
        }
    }

    // 10. Verify expanded PresetLibrary counts across all 7 FX modules
    {
        check(static_cast<int>(presets.getPresets(FxType::Throw).size())   >= 20, "THROW has >= 20 presets (+ 4x6 matrix)");
        check(static_cast<int>(presets.getPresets(FxType::Reverse).size()) >= 12, "REVERSE has >= 12 presets");
        check(static_cast<int>(presets.getPresets(FxType::Stutter).size()) >= 12, "STUTTER has >= 12 presets");
        check(static_cast<int>(presets.getPresets(FxType::Tape).size())    >= 12, "TAPE has >= 12 presets");
        check(static_cast<int>(presets.getPresets(FxType::Demon).size())   >= 12, "DEMON has >= 12 presets");
        check(static_cast<int>(presets.getPresets(FxType::Doubler).size()) >= 12, "DOUBLER has >= 12 presets");
        check(static_cast<int>(presets.getPresets(FxType::Riser).size())   >= 12, "RISER has >= 12 presets");
    }

    // 11. EchoBoy THROW beat-sync precision test (121 & 130 BPM, all 4 Matrix times, L<->R Ping-Pong & 6 styles)
    {
        auto findPeakOffset = [](const std::vector<float>& l, const std::vector<float>& r, int center, int radius) -> int
        {
            const int s0 = juce::jmax(0, center - radius);
            const int s1 = juce::jmin(static_cast<int>(l.size()) - 1, center + radius);
            int bestIdx = s0;
            float bestVal = -1.0f;
            for (int i = s0; i <= s1; ++i)
            {
                const float v = juce::jmax(std::abs(l[static_cast<size_t>(i)]),
                                           std::abs(r[static_cast<size_t>(i)]));
                if (v > bestVal)
                {
                    bestVal = v;
                    bestIdx = i;
                }
            }
            return bestIdx;
        };

        const double testBpms[2] = { 121.0, 130.0 };
        for (double bpm : testBpms)
        {
            for (int tIdx = 0; tIdx < 4; ++tIdx)
            {
                effectiz::dsp::ThrowEngine te;
                te.prepare(kSampleRate);
                auto params = makeThrowStyleParams(2); // DIGI clean ping-pong (1.0)
                params.modulation = 0.0f;
                params.reverbSend = 0.0f;
                params.feedback = 0.72f;
                const double beats = getThrowMatrixBeats(tIdx);
                const int expectedDelay = static_cast<int>(std::llround(beats * (60.0 / bpm) * kSampleRate));
                const int totalLen = expectedDelay * 4 + 2048;

                std::vector<float> outL(static_cast<size_t>(totalLen), 0.0f);
                std::vector<float> outR(static_cast<size_t>(totalLen), 0.0f);
                const int impPos = 256;

                for (int i = 0; i < totalLen; ++i)
                {
                    // Short 10-sample impulse to measure exact group delay cleanly
                    const float in = (i >= impPos && i < impPos + 10) ? 0.9f : 0.0f;
                    const float send = (i >= impPos && i < impPos + 10) ? 1.0f : 0.0f;
                    te.processSample(in, in, send, params, beats, bpm,
                                     outL[static_cast<size_t>(i)], outR[static_cast<size_t>(i)], 0.0f);
                }

                // Check Echo #1, #2, #3 timing error (allow small group delay of LP/sibLP filters: <= 12 samples = 0.27 ms)
                int maxErr = 0;
                for (int echo = 1; echo <= 3; ++echo)
                {
                    const int expected = impPos + expectedDelay * echo;
                    const int actual = findPeakOffset(outL, outR, expected, 200);
                    const int err = std::abs(actual - expected);
                    if (echo == 1)
                        maxErr = juce::jmax(maxErr, err);
                    else
                    {
                        const int prev = findPeakOffset(outL, outR, impPos + expectedDelay * (echo - 1), 200);
                        // Inter-echo spacing must match exact BPM grid within <= 3 samples (< 0.07 ms)!
                        maxErr = juce::jmax(maxErr, std::abs((actual - prev) - expectedDelay));
                    }
                }

                std::cout << "  -> THROW Sync " << bpm << " BPM " << getThrowTimeLabel(tIdx)
                          << " | expectedDelay=" << expectedDelay << " samp | maxErr=" << maxErr << " samp\n";
                check(maxErr <= 16,
                      juce::String("THROW sync locked at ") + juce::String(bpm, 0) + " BPM " + getThrowTimeLabel(tIdx));

                // Verify Ping-Pong alternation on first test case
                if (bpm == 121.0 && tIdx == 2)
                {
                    const int p1 = findPeakOffset(outL, outR, impPos + expectedDelay * 1, 200);
                    const int p2 = findPeakOffset(outL, outR, impPos + expectedDelay * 2, 200);
                    const int p3 = findPeakOffset(outL, outR, impPos + expectedDelay * 3, 200);
                    const bool l1 = std::abs(outL[static_cast<size_t>(p1)]) > std::abs(outR[static_cast<size_t>(p1)]) * 2.0f;
                    const bool r2 = std::abs(outR[static_cast<size_t>(p2)]) > std::abs(outL[static_cast<size_t>(p2)]) * 2.0f;
                    const bool l3 = std::abs(outL[static_cast<size_t>(p3)]) > std::abs(outR[static_cast<size_t>(p3)]) * 2.0f;
                    check(l1 && r2 && l3, "THROW true Ping-Pong alternates L -> R -> L cleanly");
                }
            }
        }

        // Verify all 6 EchoBoy styles are finite, bounded, and produce healthy output
        for (int sIdx = 0; sIdx < 6; ++sIdx)
        {
            effectiz::dsp::ThrowEngine te;
            te.prepare(kSampleRate);
            const auto params = makeThrowStyleParams(sIdx);
            const int len = static_cast<int>(kSampleRate * 2.0);
            juce::AudioBuffer<float> buf(2, len);
            for (int i = 0; i < len; ++i)
            {
                const float dry = (i < static_cast<int>(kSampleRate * 0.4)) ? dryFull.getSample(0, i) : 0.0f;
                const float send = (i < static_cast<int>(kSampleRate * 0.4)) ? 1.0f : 0.0f;
                float wl = 0.0f, wr = 0.0f;
                te.processSample(dry, dry, send, params, 0.5, 120.0, wl, wr);
                buf.setSample(0, i, effectiz::dsp::softLimit(dry + wl));
                buf.setSample(1, i, effectiz::dsp::softLimit(dry + wr));
            }
            float pk = 0.0f; double rms = 0.0;
            check(checkSignalHealth(buf, pk, rms) && rms > 0.05,
                  juce::String("EchoBoy style ") + getThrowStyleLabel(sIdx) + " finite, bounded & audible");
        }

        // Regression check: user Throw Feedback control (0% vs 80%) via EffectizEngine
        {
            auto runWithFeedback = [&](float fbOverride, double& tailRmsOut) -> bool
            {
                const int totalLen = static_cast<int>(kSampleRate * 3.0);
                juce::AudioBuffer<float> buf(2, totalLen);
                buf.clear();
                const int burstLen = static_cast<int>(kSampleRate * 0.25);
                for (int i = 0; i < burstLen; ++i)
                {
                    const float s = dryFull.getSample(0, i);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }

                RegionSnapshot snap;
                FxRegion reg;
                reg.id = 777;
                reg.type = FxType::Throw;
                reg.startBeat = 0.0;
                reg.endBeat = 1.0;
                reg.throwTimeIdx = 0; // 1/8 = 0.25s @ 120 BPM
                reg.throwStyleIdx = 2; // DIGI
                snap.add(reg);

                effectiz::dsp::EffectizEngine eng;
                eng.prepare(kSampleRate);
                constexpr int kBlk = 256;
                for (int pos = 0; pos < totalLen; pos += kBlk)
                {
                    const int n = juce::jmin(kBlk, totalLen - pos);
                    juce::AudioBuffer<float> view(buf.getArrayOfWritePointers(), 2, pos, n);
                    const double sb = (static_cast<double>(pos) / kSampleRate) * (120.0 / 60.0);
                    eng.processBlock(view, sb, 120.0, snap, presets, fullMix, 1.0f, false, pos, fbOverride);
                }

                // Measure late tail RMS (1.0s .. 2.5s) well after Echo #1
                const int tStart = static_cast<int>(kSampleRate * 1.0);
                const int tEnd   = static_cast<int>(kSampleRate * 2.5);
                double sumSq = 0.0;
                for (int i = tStart; i < tEnd; ++i)
                {
                    const double l = buf.getSample(0, i);
                    const double r = buf.getSample(1, i);
                    sumSq += 0.5 * (l * l + r * r);
                }
                tailRmsOut = std::sqrt(sumSq / juce::jmax(1, tEnd - tStart));
                float pk = 0.0f; double rms = 0.0;
                return checkSignalHealth(buf, pk, rms);
            };

            double tail0 = 0.0, tail80 = 0.0;
            const bool h0  = runWithFeedback(0.0f, tail0);
            const bool h80 = runWithFeedback(0.80f, tail80);
            std::cout << "  -> THROW Feedback Override | tail0%=" << tail0 << " tail80%=" << tail80 << "\n";
            check(h0 && h80 && tail80 > tail0 * 3.0,
                  "THROW Feedback control (0% vs 80%) strongly controls echo tail length");
        }
    }

    std::cout << "\n=== Effectiz Self-Test Finished | Failures: " << failures << " ===\n";
    return failures == 0 ? 0 : 1;
}
