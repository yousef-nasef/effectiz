#pragma once

#include "../model/FxTypes.h"
#include "../model/PresetLibrary.h"
#include "../model/TimelineAudioStore.h"
#include "DemonEngine.h"
#include "DoublerEngine.h"
#include "DspUtils.h"
#include "ReverseEngine.h"
#include "RiserEngine.h"
#include "StutterEngine.h"
#include "TapeEngine.h"
#include "ThrowEngine.h"
#include <array>

namespace effectiz::dsp
{

/**
 * Master Effectiz DSP orchestrator combining all 7 drawn vocal FX engines:
 *   THROW, REVERSE, STUTTER, TAPE, DEMON, DOUBLER, RISER
 * Handles both real-time block processing and offline 24-bit WAV rendering.
 */
class EffectizEngine
{
public:
    void prepare(double sampleRate)
    {
        sampleRate_ = juce::jmax(8000.0, sampleRate);
        throwEngine_.prepare(sampleRate_);
        reverseEngine_.prepare(sampleRate_);
        stutterEngine_.prepare(sampleRate_);
        tapeEngine_.prepare(sampleRate_);
        demonEngine_.prepare(sampleRate_);
        doublerEngine_.prepare(sampleRate_);
        riserEngine_.prepare(sampleRate_);
    }

    void reset() noexcept
    {
        throwEngine_.reset();
        reverseEngine_.reset();
        stutterEngine_.reset();
        tapeEngine_.reset();
        demonEngine_.reset();
        doublerEngine_.reset();
        riserEngine_.reset();
    }

    void rebuildReverseCache(const TimelineAudioStore& store,
                             const RegionSnapshot& snapshot,
                             const PresetLibrary& presets,
                             double bpm)
    {
        reverseEngine_.rebuildCacheFromStore(store, snapshot, presets, bpm);
        riserEngine_.rebuildCacheFromStore(store, snapshot, presets, bpm);
    }

    void invalidateReverseCache() noexcept
    {
        reverseEngine_.invalidateCache();
        riserEngine_.invalidateCache();
    }

    void processBlock(juce::AudioBuffer<float>& buffer,
                      double startBeat,
                      double bpm,
                      const RegionSnapshot& snapshot,
                      const PresetLibrary& presets,
                      const std::array<float, kNumFxTypes>& moduleMix,
                      float outputGainLinear,
                      bool useReverseCache = false,
                      int64_t startTimelineSample = 0,
                      float throwFeedbackOverride = -1.0f) noexcept
    {
        const int numSamples = buffer.getNumSamples();
        const int numCh = buffer.getNumChannels();
        if (numSamples <= 0 || numCh <= 0)
            return;

        const double safeBpm = juce::jmax(20.0, bpm);
        const double beatsPerSample = (safeBpm / 60.0) / sampleRate_;

        float* chL = buffer.getWritePointer(0);
        float* chR = numCh > 1 ? buffer.getWritePointer(1) : nullptr;

        for (int i = 0; i < numSamples; ++i)
        {
            const double beat = startBeat + static_cast<double>(i) * beatsPerSample;
            const int64_t timelineSample = startTimelineSample + i;

            const float dryL = sanitize(chL[i]);
            const float dryR = chR ? sanitize(chR[i]) : dryL;

            reverseEngine_.pushDrySample(dryL, dryR);

            // Locate active region (if any) per FX type for this sample
            std::array<const FxRegion*, kNumFxTypes> active{};
            std::array<double, kNumFxTypes> activeEnv{};
            std::array<double, kNumFxTypes> activeProg{};

            for (int rIdx = 0; rIdx < snapshot.count; ++rIdx)
            {
                const auto& r = snapshot.regions[static_cast<size_t>(rIdx)];
                if (r.containsBeat(beat))
                {
                    const int tIdx = static_cast<int>(r.type);
                    const double env = computeRegionEnvelope(beat, r, safeBpm);
                    if (env >= activeEnv[static_cast<size_t>(tIdx)])
                    {
                        active[static_cast<size_t>(tIdx)] = &r;
                        activeEnv[static_cast<size_t>(tIdx)] = env;
                        const double len = juce::jmax(1.0e-5, r.lengthBeats());
                        activeProg[static_cast<size_t>(tIdx)] = juce::jlimit(0.0, 1.0, (beat - r.startBeat) / len);
                    }
                }
            }

            auto effectiveMix = [&](FxType t) noexcept -> float
            {
                const size_t idx = static_cast<size_t>(t);
                const float globalM = juce::jlimit(0.0f, 1.0f, moduleMix[idx]);
                if (active[idx] != nullptr && active[idx]->mixOverride >= 0.0f)
                    return juce::jlimit(0.0f, 1.0f, active[idx]->mixOverride * globalM);
                return globalM;
            };

            float curL = dryL;
            float curR = dryR;

            // 1. STUTTER (replaces dry by mix when active)
            {
                const auto* r = active[static_cast<size_t>(FxType::Stutter)];
                const StutterParams p = r ? presets.getPresetOrDefault(FxType::Stutter, r->presetIndex).stutterP
                                          : StutterParams{};
                float stL = 0.0f, stR = 0.0f;
                stutterEngine_.processSample(curL, curR, r != nullptr, r ? r->id : 0,
                                             activeProg[static_cast<size_t>(FxType::Stutter)],
                                             p, safeBpm, stL, stR);
                if (r != nullptr)
                {
                    const float w = static_cast<float>(activeEnv[static_cast<size_t>(FxType::Stutter)])
                                  * effectiveMix(FxType::Stutter);
                    curL = curL * (1.0f - w) + stL * w;
                    curR = curR * (1.0f - w) + stR * w;
                }
            }

            // 2. TAPE (replaces dry by mix when active)
            {
                const auto* r = active[static_cast<size_t>(FxType::Tape)];
                const TapeParams p = r ? presets.getPresetOrDefault(FxType::Tape, r->presetIndex).tapeP
                                       : TapeParams{};
                float tpL = 0.0f, tpR = 0.0f;
                tapeEngine_.processSample(curL, curR, r != nullptr, r ? r->id : 0,
                                          activeProg[static_cast<size_t>(FxType::Tape)],
                                          p, tpL, tpR);
                if (r != nullptr)
                {
                    const float w = static_cast<float>(activeEnv[static_cast<size_t>(FxType::Tape)])
                                  * effectiveMix(FxType::Tape);
                    curL = curL * (1.0f - w) + tpL * w;
                    curR = curR * (1.0f - w) + tpR * w;
                }
            }

            // 3. DEMON (parallel blend over signal)
            {
                const auto* r = active[static_cast<size_t>(FxType::Demon)];
                const DemonParams p = r ? presets.getPresetOrDefault(FxType::Demon, r->presetIndex).demonP
                                        : DemonParams{};
                float dmL = 0.0f, dmR = 0.0f;
                demonEngine_.processSample(curL, curR, r != nullptr,
                                           activeProg[static_cast<size_t>(FxType::Demon)],
                                           p, dmL, dmR);
                if (r != nullptr)
                {
                    const float w = static_cast<float>(activeEnv[static_cast<size_t>(FxType::Demon)])
                                  * effectiveMix(FxType::Demon);
                    curL = curL * (1.0f - w) + dmL * w;
                    curR = curR * (1.0f - w) + dmR * w;
                }
            }

            // 4. DOUBLER (parallel stereo widening)
            {
                const auto* r = active[static_cast<size_t>(FxType::Doubler)];
                const DoublerParams p = r ? presets.getPresetOrDefault(FxType::Doubler, r->presetIndex).doublerP
                                          : DoublerParams{};
                float dbL = 0.0f, dbR = 0.0f;
                doublerEngine_.processSample(curL, curR, r != nullptr, p, dbL, dbR);
                if (r != nullptr)
                {
                    const float w = static_cast<float>(activeEnv[static_cast<size_t>(FxType::Doubler)])
                                  * effectiveMix(FxType::Doubler);
                    curL += dbL * w * 0.72f;
                    curR += dbR * w * 0.72f;
                }
            }

            // 5. REVERSE (true lookahead reverse-reverb cache when available, else rolling fallback)
            {
                float rvL = 0.0f, rvR = 0.0f;
                bool usedCache = false;
                if (useReverseCache)
                    usedCache = reverseEngine_.readCachedSample(timelineSample, rvL, rvR);

                const auto* r = active[static_cast<size_t>(FxType::Reverse)];
                if (usedCache)
                {
                    const float m = juce::jlimit(0.0f, 1.0f, moduleMix[static_cast<size_t>(FxType::Reverse)]);
                    curL = curL * (1.0f - m * 0.35f) + rvL * m * 0.85f;
                    curR = curR * (1.0f - m * 0.35f) + rvR * m * 0.85f;
                }
                else if (r != nullptr)
                {
                    const ReverseParams p = presets.getPresetOrDefault(FxType::Reverse, r->presetIndex).reverseP;
                    reverseEngine_.processFallbackSample(dryL, dryR, p, safeBpm, rvL, rvR);
                    const float w = static_cast<float>(activeEnv[static_cast<size_t>(FxType::Reverse)])
                                  * effectiveMix(FxType::Reverse);
                    curL = curL * (1.0f - w * 0.55f) + rvL * w;
                    curR = curR * (1.0f - w * 0.55f) + rvR * w;
                }
            }

            // 6. THROW (EchoBoy-grade tempo-locked delay send with vocal auto-ducking & tail)
            {
                const auto* r = active[static_cast<size_t>(FxType::Throw)];
                ThrowParams p;
                double delayBeats = 1.0;
                float sendAmt = 0.0f;

                if (r != nullptr)
                {
                    lastThrowParams_ = makeThrowStyleParams(r->throwStyleIdx);
                    lastThrowBeats_ = getThrowMatrixBeats(r->throwTimeIdx);
                    // Override with non-matrix preset if presetIndex points to SLAP/VERB/SPECIAL
                    if (r->throwStyleIdx < 0 || r->presetIndex >= 100)
                    {
                        const int pIdx = r->presetIndex >= 100 ? (r->presetIndex - 100) : r->presetIndex;
                        lastThrowParams_ = presets.getPresetOrDefault(FxType::Throw, pIdx).throwP;
                    }
                    // Send by region envelope only (apply Mix cleanly once at wet return!)
                    sendAmt = static_cast<float>(activeEnv[static_cast<size_t>(FxType::Throw)]);
                }

                p = lastThrowParams_;
                if (throwFeedbackOverride >= 0.0f)
                    p.feedback = juce::jlimit(0.0f, 0.90f, throwFeedbackOverride);
                delayBeats = lastThrowBeats_;
                float thL = 0.0f, thR = 0.0f;
                const float dryPeak = juce::jmax(std::abs(dryL), std::abs(dryR));
                throwEngine_.processSample(curL, curR, sendAmt, p, delayBeats, safeBpm, thL, thR, dryPeak);
                const float throwMix = (r != nullptr)
                                     ? effectiveMix(FxType::Throw)
                                     : juce::jlimit(0.0f, 1.0f, moduleMix[static_cast<size_t>(FxType::Throw)]);
                curL += thL * throwMix * 0.90f;
                curR += thR * throwMix * 0.90f;
            }

            // 7. RISER (Vocal Riser: true lookahead reverse-reverb swell + opening LP + FX, or live fallback)
            {
                const auto* r = active[static_cast<size_t>(FxType::Riser)];
                float rsL = 0.0f, rsR = 0.0f;
                bool usedRiserCache = false;
                if (useReverseCache)
                    usedRiserCache = riserEngine_.readCachedSample(timelineSample, rsL, rsR);

                if (usedRiserCache)
                {
                    riserEngine_.pushDrySample(dryL, dryR);
                    const float m = (r != nullptr)
                        ? effectiveMix(FxType::Riser)
                        : juce::jlimit(0.0f, 1.0f, moduleMix[static_cast<size_t>(FxType::Riser)]);
                    curL += rsL * m * 0.92f;
                    curR += rsR * m * 0.92f;
                }
                else
                {
                    const RiserParams p = r ? presets.getPresetOrDefault(FxType::Riser, r->presetIndex).riserP
                                            : RiserParams{};
                    riserEngine_.processSample(dryL, dryR, r != nullptr, r ? r->id : 0,
                                               activeProg[static_cast<size_t>(FxType::Riser)],
                                               p, safeBpm, rsL, rsR);
                    const float rsMix = r ? (static_cast<float>(activeEnv[static_cast<size_t>(FxType::Riser)])
                                             * effectiveMix(FxType::Riser))
                                          : juce::jlimit(0.0f, 1.0f, moduleMix[static_cast<size_t>(FxType::Riser)]);
                    curL += rsL * rsMix;
                    curR += rsR * rsMix;
                }
            }

            // Output gain + transparent soft limiter
            curL = softLimit(curL * outputGainLinear);
            curR = softLimit(curR * outputGainLinear);

            chL[i] = curL;
            if (chR)
                chR[i] = curR;
        }
    }

    /**
     * Renders the full processed timeline (including true lookahead reverse reverb and tails)
     * into a 24-bit stereo WAV file for TO DAW drag-out or manual export.
     */
    static bool renderOfflineToWav(const TimelineAudioStore& store,
                                   const RegionSnapshot& snapshot,
                                   const PresetLibrary& presets,
                                   const std::array<float, kNumFxTypes>& moduleMix,
                                   float outputGainLinear,
                                   double bpm,
                                   const juce::File& outFile,
                                   juce::String& errorOut,
                                   float throwFeedbackOverride = -1.0f)
    {
        if (!store.hasAudio())
        {
            errorOut = "No audio loaded or captured yet.";
            return false;
        }

        const double sr = store.getSampleRate();
        const int64_t audioEnd = store.getCapturedEndSample();
        // Add 2.0 seconds tail so throws/risers fade cleanly
        const int64_t totalSamples = juce::jmin<int64_t>(
            store.getCapacitySamples() + static_cast<int64_t>(sr * 2.0),
            audioEnd + static_cast<int64_t>(sr * 2.0));

        EffectizEngine offline;
        offline.prepare(sr);
        offline.rebuildReverseCache(store, snapshot, presets, bpm);

        juce::WavAudioFormat wavFormat;
        if (outFile.existsAsFile())
            outFile.deleteFile();

        std::unique_ptr<juce::FileOutputStream> stream(outFile.createOutputStream());
        if (!stream || !stream->openedOk())
        {
            errorOut = "Could not create output WAV file: " + outFile.getFullPathName();
            return false;
        }

        std::unique_ptr<juce::AudioFormatWriter> writer(
            wavFormat.createWriterFor(stream.get(), sr, 2, 24, {}, 0));
        if (!writer)
        {
            errorOut = "Could not initialize WAV writer.";
            return false;
        }
        stream.release(); // writer now owns the stream

        constexpr int kBlock = 512;
        juce::AudioBuffer<float> block(2, kBlock);
        const double safeBpm = juce::jmax(20.0, bpm);

        for (int64_t pos = 0; pos < totalSamples; pos += kBlock)
        {
            const int n = static_cast<int>(juce::jmin<int64_t>(kBlock, totalSamples - pos));
            block.setSize(2, n, false, false, true);
            store.readRange(pos, block.getWritePointer(0), block.getWritePointer(1), n);

            const double blockStartBeat = (static_cast<double>(pos) / sr) * (safeBpm / 60.0);
            offline.processBlock(block, blockStartBeat, safeBpm, snapshot, presets,
                                 moduleMix, outputGainLinear, true, pos, throwFeedbackOverride);
            writer->writeFromAudioSampleBuffer(block, 0, n);
        }

        writer.reset();
        return outFile.existsAsFile() && outFile.getSize() > 44;
    }

private:
    double sampleRate_ = 44100.0;
    ThrowEngine throwEngine_;
    ReverseEngine reverseEngine_;
    StutterEngine stutterEngine_;
    TapeEngine tapeEngine_;
    DemonEngine demonEngine_;
    DoublerEngine doublerEngine_;
    RiserEngine riserEngine_;

    ThrowParams lastThrowParams_ = makeThrowStyleParams(0);
    double lastThrowBeats_ = 0.75;
};

} // namespace effectiz::dsp
