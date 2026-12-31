#pragma once

#include "../model/PresetLibrary.h"
#include "../model/TimelineAudioStore.h"
#include "DspUtils.h"
#include <vector>

namespace effectiz::dsp
{

/**
 * True Lookahead Reverse Reverb & Sweep Engine!
 *  - When timeline audio is available, renders a reversed slice -> reverb -> re-reversed
 *    sweep with a natural pre-swell tail leading into the region.
 *  - Also maintains a zero-latency real-time rolling reverse grain fallback so even on
 *    the very first live DAW pass, reverse vocal sweeps are immediately audible.
 */
class ReverseEngine
{
public:
    static constexpr int kMaxCachedRegions = 16;
    static constexpr int kMaxCacheSamplesPerRegion = 44100 * 6; // up to 6s per reverse swell

    struct CachedReverse
    {
        uint32_t regionId = 0;
        int64_t startSample = 0;
        int lengthSamples = 0;
        std::vector<float> bufL;
        std::vector<float> bufR;
        bool valid = false;
    };

    void prepare(double sampleRate)
    {
        sampleRate_ = juce::jmax(8000.0, sampleRate);
        grainCap_ = static_cast<int>(sampleRate_ * 1.5);
        rollingL_.assign(static_cast<size_t>(grainCap_), 0.0f);
        rollingR_.assign(static_cast<size_t>(grainCap_), 0.0f);
        tempReverb_.prepare(sampleRate_);
        toneL_.reset();
        toneR_.reset();
        reset();
    }

    void reset() noexcept
    {
        std::fill(rollingL_.begin(), rollingL_.end(), 0.0f);
        std::fill(rollingR_.begin(), rollingR_.end(), 0.0f);
        rollWrite_ = 0;
        fallbackPhase_ = 0;
        tempReverb_.reset();
        toneL_.reset();
        toneR_.reset();
    }

    void invalidateCache() noexcept
    {
        cache_.clear();
    }

    /**
     * Pre-renders true reverse-reverb audio for all REVERSE regions in snapshot.
     * Safe to call off the audio hot path (e.g., before offline WAV render or on region updates).
     */
    void rebuildCacheFromStore(const TimelineAudioStore& store,
                               const RegionSnapshot& snapshot,
                               const PresetLibrary& presets,
                               double bpm)
    {
        cache_.clear();
        if (!store.hasAudio())
            return;

        const double safeBpm = juce::jmax(20.0, bpm);
        const int maxLen = juce::jmin(kMaxCacheSamplesPerRegion, static_cast<int>(sampleRate_ * 5.0));

        StereoReverb rev;
        rev.prepare(sampleRate_);
        SimpleBiquad lpL, lpR, hpL, hpR;

        int built = 0;
        for (int i = 0; i < snapshot.count && built < kMaxCachedRegions; ++i)
        {
            const auto& r = snapshot.regions[static_cast<size_t>(i)];
            if (r.type != FxType::Reverse)
                continue;

            const auto& preset = presets.getPresetOrDefault(FxType::Reverse, r.presetIndex).reverseP;
            const int64_t regStart = store.beatToSample(r.startBeat, safeBpm);
            const int64_t regEnd   = store.beatToSample(r.endBeat, safeBpm);
            const int regLen = static_cast<int>(juce::jlimit<int64_t>(256, maxLen, regEnd - regStart));
            const int preSwellLen = static_cast<int>(juce::jlimit<double>(sampleRate_ * 0.08, sampleRate_ * 1.5,
                                                                          regLen * (0.35 + preset.decay * 0.45)));
            const int totalLen = juce::jmin(maxLen, regLen + preSwellLen);

            std::vector<float> dryL(static_cast<size_t>(regLen), 0.0f);
            std::vector<float> dryR(static_cast<size_t>(regLen), 0.0f);
            store.readRange(regStart, dryL.data(), dryR.data(), regLen);

            // Reverse the captured slice and feed through stereo reverb
            rev.reset();
            const float lpHz = 1400.0f + preset.brightness * 9000.0f;
            lpL.setParams(SimpleBiquad::Type::LowPass, sampleRate_, lpHz, 0.707f);
            lpR.setParams(SimpleBiquad::Type::LowPass, sampleRate_, lpHz, 0.707f);
            hpL.setParams(SimpleBiquad::Type::HighPass, sampleRate_, 180.0f, 0.707f);
            hpR.setParams(SimpleBiquad::Type::HighPass, sampleRate_, 180.0f, 0.707f);

            std::vector<float> wetL(static_cast<size_t>(totalLen), 0.0f);
            std::vector<float> wetR(static_cast<size_t>(totalLen), 0.0f);

            for (int s = 0; s < totalLen; ++s)
            {
                float inL = 0.0f, inR = 0.0f;
                if (s < regLen)
                {
                    const int revIdx = regLen - 1 - s;
                    // Smooth fade on the reversed input slice
                    float edge = 1.0f;
                    const int fade = juce::jmin(256, regLen / 6);
                    if (s < fade) edge = static_cast<float>(s) / static_cast<float>(fade);
                    else if (s > regLen - fade) edge = static_cast<float>(regLen - s) / static_cast<float>(fade);
                    inL = dryL[static_cast<size_t>(revIdx)] * edge;
                    inR = dryR[static_cast<size_t>(revIdx)] * edge;
                }
                float oL = 0.0f, oR = 0.0f;
                rev.process(inL, inR, preset.decay, preset.damping, preset.stereoWidth, oL, oR, false);
                // Mix direct reversed vocal with reversed reverb tail
                const float directMix = 0.35f;
                wetL[static_cast<size_t>(s)] = hpL.process(lpL.process(oL + inL * directMix));
                wetR[static_cast<size_t>(s)] = hpR.process(lpR.process(oR + inR * directMix));
            }

            // Re-reverse so the reverb swell builds UP into the end of the region
            CachedReverse entry;
            entry.regionId = r.id;
            entry.startSample = regEnd - totalLen;
            entry.lengthSamples = totalLen;
            entry.bufL.resize(static_cast<size_t>(totalLen));
            entry.bufR.resize(static_cast<size_t>(totalLen));

            float maxPeak = 1.0e-4f;
            for (int s = 0; s < totalLen; ++s)
            {
                const int src = totalLen - 1 - s;
                const float env = (s < 256) ? (static_cast<float>(s) / 256.0f)
                                            : ((s > totalLen - 192) ? (static_cast<float>(totalLen - s) / 192.0f) : 1.0f);
                const float l = wetL[static_cast<size_t>(src)] * env;
                const float rv = wetR[static_cast<size_t>(src)] * env;
                entry.bufL[static_cast<size_t>(s)] = l;
                entry.bufR[static_cast<size_t>(s)] = rv;
                maxPeak = juce::jmax(maxPeak, juce::jmax(std::abs(l), std::abs(rv)));
            }

            // Normalize gentle peak so reverse swells stay balanced and audible
            if (maxPeak > 0.01f)
            {
                const float norm = juce::jmin(1.8f, 0.85f / maxPeak);
                for (int s = 0; s < totalLen; ++s)
                {
                    entry.bufL[static_cast<size_t>(s)] *= norm;
                    entry.bufR[static_cast<size_t>(s)] *= norm;
                }
            }

            entry.valid = true;
            cache_.push_back(std::move(entry));
            ++built;
        }
    }

    /**
     * Reads cached true reverse reverb samples if available for this timeline position.
     * Returns true if cache contributed audio.
     */
    bool readCachedSample(int64_t timelineSample, float& outL, float& outR) const noexcept
    {
        float sumL = 0.0f;
        float sumR = 0.0f;
        bool hit = false;

        for (const auto& entry : cache_)
        {
            if (!entry.valid)
                continue;
            const int64_t rel = timelineSample - entry.startSample;
            if (rel >= 0 && rel < entry.lengthSamples)
            {
                sumL += entry.bufL[static_cast<size_t>(rel)];
                sumR += entry.bufR[static_cast<size_t>(rel)];
                hit = true;
            }
        }

        if (hit)
        {
            outL = sanitize(sumL);
            outR = sanitize(sumR);
        }
        return hit;
    }

    /**
     * Always push incoming dry samples so the live rolling reverse-grain fallback is warm.
     */
    void pushDrySample(float inL, float inR) noexcept
    {
        if (grainCap_ <= 0)
            return;
        rollingL_[static_cast<size_t>(rollWrite_)] = sanitize(inL);
        rollingR_[static_cast<size_t>(rollWrite_)] = sanitize(inR);
        if (++rollWrite_ >= grainCap_)
            rollWrite_ = 0;
    }

    /**
     * Real-time rolling reverse grain fallback (used when no cached lookahead buffer exists).
     */
    void processFallbackSample(float inL, float inR, const ReverseParams& preset,
                               double bpm, float& outL, float& outR) noexcept
    {
        if (grainCap_ <= 32)
        {
            outL = outR = 0.0f;
            return;
        }

        const double safeBpm = juce::jmax(20.0, bpm);
        const int sliceLen = juce::jlimit(256, grainCap_ - 4,
                                          static_cast<int>(juce::jmin(1.0, static_cast<double>(preset.lengthBeats) * 0.5)
                                                           * (60.0 / safeBpm) * sampleRate_));

        if (fallbackPhase_ >= sliceLen)
            fallbackPhase_ = 0;

        int readPos = rollWrite_ - 1 - fallbackPhase_;
        while (readPos < 0) readPos += grainCap_;
        readPos %= grainCap_;

        const float frac = static_cast<float>(fallbackPhase_) / static_cast<float>(sliceLen);
        const float win = 0.5f - 0.5f * std::cos(static_cast<float>(kTwoPi) * frac);

        const float rL = rollingL_[static_cast<size_t>(readPos)] * win;
        const float rR = rollingR_[static_cast<size_t>(readPos)] * win;

        float vL = 0.0f, vR = 0.0f;
        tempReverb_.process(rL + inL * 0.15f, rR + inR * 0.15f,
                            preset.decay, preset.damping, preset.stereoWidth, vL, vR, false);

        outL = sanitize(rL * 0.72f + vL * 0.55f);
        outR = sanitize(rR * 0.72f + vR * 0.55f);
        ++fallbackPhase_;
    }

private:
    double sampleRate_ = 44100.0;
    int grainCap_ = 0;
    std::vector<float> rollingL_, rollingR_;
    int rollWrite_ = 0;
    int fallbackPhase_ = 0;
    StereoReverb tempReverb_;
    SimpleBiquad toneL_, toneR_;
    std::vector<CachedReverse> cache_;
};

} // namespace effectiz::dsp
