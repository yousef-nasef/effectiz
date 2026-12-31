#pragma once

#include "../model/PresetLibrary.h"
#include "../model/TimelineAudioStore.h"
#include "AtmosRiserEngine.h"
#include "DspUtils.h"
#include <vector>

namespace effectiz::dsp
{

/**
 * Upgraded Draw-Tab Vocal Riser Engine:
 *  - True Lookahead Riser Cache: synthesizes lush, tempo-synced reverse-reverb vocal risers
 *    EVEN when drawn in a silent gap before the vocal phrase!
 *  - Opening resonant Low-Pass filter (450 Hz -> 14 kHz) + gentle 160 Hz HPF so vocal
 *    body and presence swell dramatically instead of getting filtered away.
 *  - Optional Phone, Chorus, tempo-synced Tremolo, Gate Build, and Drop Impact.
 *  - Strong real-time fallback for first-pass live DAW playback.
 */
class RiserEngine
{
public:
    static constexpr int kMaxCachedRegions = 16;
    static constexpr int kMaxCacheSamplesPerRegion = 44100 * 10;

    struct CachedRiser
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
        grainCap_ = static_cast<int>(sampleRate_ * 1.2);
        revBufL_.assign(static_cast<size_t>(grainCap_), 0.0f);
        revBufR_.assign(static_cast<size_t>(grainCap_), 0.0f);
        reverb_.prepare(sampleRate_);
        shifter_.prepare(sampleRate_);
        reset();
    }

    void reset() noexcept
    {
        std::fill(revBufL_.begin(), revBufL_.end(), 0.0f);
        std::fill(revBufR_.begin(), revBufR_.end(), 0.0f);
        writePos_ = 0;
        revReadPos_ = 0;
        activeRegionId_ = 0;
        filterCounter_ = 0;
        gatePhase_ = 0.0;
        tremPhase_ = 0.0;
        noiseSeed_ = 0x12345678u;
        reverb_.reset();
        shifter_.reset();
        lpL_.reset(); lpR_.reset();
        hpL_.reset(); hpR_.reset();
    }

    void invalidateCache() noexcept
    {
        cache_.clear();
    }

    /**
     * Pre-renders true lookahead vocal risers for every RISER region in snapshot.
     * Searches for source vocal inside:
     *   1) [endBeat, endBeat + 2.0 beats] (upcoming vocal phrase — classic riser workflow!)
     *   2) [startBeat, endBeat] (drawn directly over vocal)
     *   3) Nearest captured vocal starting from signalStartSample (even in silent intro gaps!)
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
        const int maxLen = juce::jmin(kMaxCacheSamplesPerRegion, static_cast<int>(sampleRate_ * 8.0));

        auto sliceHasEnergy = [](const std::vector<float>& l, const std::vector<float>& r) noexcept -> bool
        {
            float pk = 0.0f;
            for (size_t i = 0; i < l.size(); ++i)
                pk = juce::jmax(pk, juce::jmax(std::abs(l[i]), std::abs(r[i])));
            return pk > 0.01f;
        };

        int built = 0;
        for (int i = 0; i < snapshot.count && built < kMaxCachedRegions; ++i)
        {
            const auto& reg = snapshot.regions[static_cast<size_t>(i)];
            if (reg.type != FxType::Riser)
                continue;

            const auto& p = presets.getPresetOrDefault(FxType::Riser, reg.presetIndex).riserP;
            const int64_t regStart = store.beatToSample(reg.startBeat, safeBpm);
            const int64_t regEnd   = store.beatToSample(reg.endBeat, safeBpm);
            const int regLen = static_cast<int>(juce::jlimit<int64_t>(512, maxLen, regEnd - regStart));

            const int grabMax = static_cast<int>(juce::jmin<int64_t>(regLen, static_cast<int64_t>(sampleRate_ * 0.9)));
            std::vector<float> srcL(static_cast<size_t>(grabMax), 0.0f);
            std::vector<float> srcR(static_cast<size_t>(grabMax), 0.0f);

            // 1. Check upcoming phrase right after riser ends
            store.readRange(regEnd, srcL.data(), srcR.data(), grabMax);

            // 2. Fallback: vocal inside drawn region
            if (!sliceHasEnergy(srcL, srcR))
                store.readRange(regStart, srcL.data(), srcR.data(), grabMax);

            // 3. Fallback: earliest active vocal anywhere in store
            if (!sliceHasEnergy(srcL, srcR))
            {
                const int64_t sigStart = juce::jmax<int64_t>(0, store.getSignalStartSample());
                store.readRange(sigStart, srcL.data(), srcR.data(), grabMax);
            }

            if (!sliceHasEnergy(srcL, srcR))
                continue;

            // Trim leading silence inside src
            int firstLoud = 0;
            for (int s = 0; s < grabMax; ++s)
            {
                if (std::abs(srcL[static_cast<size_t>(s)]) > 0.008f
                    || std::abs(srcR[static_cast<size_t>(s)]) > 0.008f)
                {
                    firstLoud = s;
                    break;
                }
            }
            const int sliceLen = juce::jmax(128, grabMax - firstLoud);

            StereoReverb rev;
            rev.prepare(sampleRate_);
            DualGrainPitchShifter shifter;
            shifter.prepare(sampleRate_);
            SimpleBiquad lpL, lpR, hpL, hpR;

            std::vector<float> revWetL(static_cast<size_t>(regLen), 0.0f);
            std::vector<float> revWetR(static_cast<size_t>(regLen), 0.0f);

            for (int s = 0; s < regLen; ++s)
            {
                float inL = 0.0f, inR = 0.0f;
                if (s < sliceLen)
                {
                    const int revIdx = firstLoud + (sliceLen - 1 - s);
                    const float f = static_cast<float>(s) / static_cast<float>(juce::jmax(1, sliceLen - 1));
                    const float win = 0.5f - 0.5f * std::cos(static_cast<float>(kTwoPi) * f);
                    inL = srcL[static_cast<size_t>(revIdx)] * win;
                    inR = srcR[static_cast<size_t>(revIdx)] * win;
                }
                float oL = 0.0f, oR = 0.0f;
                rev.process(inL, inR, juce::jlimit(0.84f, 0.96f, p.reverbDecay),
                            0.25f, p.stereoSpread, oL, oR, false);
                revWetL[static_cast<size_t>(s)] = oL + inL * 0.35f;
                revWetR[static_cast<size_t>(s)] = oR + inR * 0.35f;
            }

            // Re-reverse + opening resonant Low-Pass sweep + pitch climb + optional FX
            CachedRiser entry;
            entry.regionId = reg.id;
            entry.startSample = regStart;
            entry.lengthSamples = regLen;
            entry.bufL.resize(static_cast<size_t>(regLen));
            entry.bufR.resize(static_cast<size_t>(regLen));

            float maxPeak = 1.0e-5f;
            const double tremRate = 1.0 / juce::jmax(0.02, getTremoloTimingBeats(p.tremoloTimingIdx) * (60.0 / safeBpm));
            int fCnt = 0;

            for (int s = 0; s < regLen; ++s)
            {
                const int srcIdx = regLen - 1 - s;
                const float t = static_cast<float>(s) / static_cast<float>(juce::jmax(1, regLen - 1));
                float sigL = revWetL[static_cast<size_t>(srcIdx)];
                float sigR = revWetR[static_cast<size_t>(srcIdx)];

                // Optional pitch climb layer blended smoothly
                if (std::abs(p.pitchEndSt - p.pitchStartSt) > 0.1f)
                {
                    const float st = p.pitchStartSt + (p.pitchEndSt - p.pitchStartSt) * std::pow(t, 1.15f);
                    float pL = 0.0f, pR = 0.0f;
                    shifter.process(sigL, sigR, st, pL, pR);
                    sigL = sigL * 0.55f + pL * 0.65f;
                    sigR = sigR * 0.55f + pR * 0.65f;
                }

                // Opening resonant Low-Pass sweep (keeps vocal body rich & loud!)
                if ((fCnt++ & 15) == 0)
                {
                    const float startHz = juce::jlimit(250.0f, 3000.0f, p.filterStartHz);
                    const float endHz   = juce::jlimit(3500.0f, 16000.0f, p.filterEndHz);
                    const float lpHz = juce::jlimit(200.0f, static_cast<float>(sampleRate_ * 0.44),
                                                    startHz * std::pow(endHz / startHz, t));
                    lpL.setParams(SimpleBiquad::Type::LowPass, sampleRate_, lpHz, juce::jlimit(0.6f, 2.2f, p.resonance * 0.7f));
                    lpR.setParams(SimpleBiquad::Type::LowPass, sampleRate_, lpHz, juce::jlimit(0.6f, 2.2f, p.resonance * 0.7f));
                    hpL.setParams(SimpleBiquad::Type::HighPass, sampleRate_, 155.0f, 0.707f);
                    hpR.setParams(SimpleBiquad::Type::HighPass, sampleRate_, 155.0f, 0.707f);
                }

                sigL = hpL.process(lpL.process(sigL));
                sigR = hpR.process(lpR.process(sigR));

                // Optional telephone bandpass tint
                if (p.phoneMix > 0.01f)
                {
                    sigL = softClipDrive(sigL, 0.35f) * (1.0f + 0.15f * p.phoneMix);
                    sigR = softClipDrive(sigR, 0.35f) * (1.0f + 0.15f * p.phoneMix);
                }

                // Smooth exponential rise envelope (thick, lush vocal swell)
                float env = 0.22f + 0.78f * std::pow(t, 1.15f);
                if (s < 160) env *= static_cast<float>(s) / 160.0f;
                if (s > regLen - 160) env *= static_cast<float>(regLen - s) / 160.0f;

                // Optional Gate Build
                if (p.gateBuild)
                {
                    double divPerBeat = (t > 0.72f) ? 8.0 : ((t > 0.42f) ? 4.0 : 2.0);
                    const double beatPos = (static_cast<double>(s) / sampleRate_) * (safeBpm / 60.0);
                    const double gp = std::fmod(beatPos * divPerBeat, 1.0);
                    env *= (gp < 0.55) ? 1.0f : 0.15f;
                }

                // Optional Tempo-Synced Tremolo
                if (p.tremoloMix > 0.01f)
                {
                    const double tSec = static_cast<double>(s) / sampleRate_;
                    const float lfo = 0.5f * (1.0f + static_cast<float>(std::cos(kTwoPi * tremRate * tSec)));
                    env *= (1.0f - p.tremoloMix) + p.tremoloMix * (0.10f + 0.90f * lfo);
                }

                // Optional Drop Impact sub boost at peak
                if (p.dropImpact && t > 0.86f)
                {
                    const float im = (t - 0.86f) / 0.14f;
                    const float sub = std::sin(static_cast<float>(kTwoPi) * 68.0f * (1.0f - 0.4f * im) * t);
                    sigL += sub * 0.35f;
                    sigR += sub * 0.35f;
                }

                const float outL = sanitize(sigL * env);
                const float outR = sanitize(sigR * env);
                entry.bufL[static_cast<size_t>(s)] = outL;
                entry.bufR[static_cast<size_t>(s)] = outR;
                maxPeak = juce::jmax(maxPeak, juce::jmax(std::abs(outL), std::abs(outR)));
            }

            // Gentle glue compression/saturation so the swell feels full & cinematic, then normalize to 0.90 peak
            const float preNorm = juce::jmin(10.0f, 1.15f / maxPeak);
            float postPeak = 1.0e-5f;
            for (int s = 0; s < regLen; ++s)
            {
                const float l = softClipDrive(entry.bufL[static_cast<size_t>(s)] * preNorm, 0.45f);
                const float r = softClipDrive(entry.bufR[static_cast<size_t>(s)] * preNorm, 0.45f);
                entry.bufL[static_cast<size_t>(s)] = l;
                entry.bufR[static_cast<size_t>(s)] = r;
                postPeak = juce::jmax(postPeak, juce::jmax(std::abs(l), std::abs(r)));
            }
            const float norm = 0.90f / postPeak;
            for (int s = 0; s < regLen; ++s)
            {
                entry.bufL[static_cast<size_t>(s)] *= norm;
                entry.bufR[static_cast<size_t>(s)] *= norm;
            }

            entry.valid = true;
            cache_.push_back(std::move(entry));
            ++built;
        }
    }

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

    void pushDrySample(float inL, float inR) noexcept
    {
        if (grainCap_ <= 0)
            return;
        revBufL_[static_cast<size_t>(writePos_)] = sanitize(inL);
        revBufR_[static_cast<size_t>(writePos_)] = sanitize(inR);
        if (++writePos_ >= grainCap_)
            writePos_ = 0;
    }

    /**
     * Strong real-time fallback (used during live DAW pass before lookahead cache builds).
     */
    void processSample(float inL, float inR, bool isActive, uint32_t regionId,
                       double regionProgress, const RiserParams& params, double bpm,
                       float& wetOutL, float& wetOutR) noexcept
    {
        pushDrySample(inL, inR);

        if (!isActive)
        {
            if (activeRegionId_ != 0)
            {
                float tailL = 0.0f, tailR = 0.0f;
                reverb_.process(0.0f, 0.0f, 0.80f, 0.25f, params.stereoSpread, tailL, tailR, false);
                if (std::abs(tailL) < 1.0e-4f && std::abs(tailR) < 1.0e-4f)
                    activeRegionId_ = 0;
                wetOutL = sanitize(tailL * 0.65f);
                wetOutR = sanitize(tailR * 0.65f);
            }
            else
            {
                wetOutL = 0.0f;
                wetOutR = 0.0f;
            }
            return;
        }

        if (regionId != activeRegionId_)
        {
            activeRegionId_ = regionId;
            revReadPos_ = 0;
            gatePhase_ = 0.0;
            tremPhase_ = 0.0;
            filterCounter_ = 0;
        }

        const float t = static_cast<float>(juce::jlimit(0.0, 1.0, regionProgress));

        // Rising pitch shifter feed
        const float currentSt = params.pitchStartSt + (params.pitchEndSt - params.pitchStartSt) * std::pow(t, 1.15f);
        float pL = 0.0f, pR = 0.0f;
        shifter_.process(inL, inR, currentSt, pL, pR);

        // Rolling reverse vocal lift grain
        float rL = 0.0f, rR = 0.0f;
        if (grainCap_ > 64)
        {
            const int sliceLen = juce::jlimit(128, grainCap_ - 8, static_cast<int>(sampleRate_ * 0.35));
            if (revReadPos_ >= sliceLen) revReadPos_ = 0;
            int idx = writePos_ - 1 - revReadPos_;
            while (idx < 0) idx += grainCap_;
            const float f = static_cast<float>(revReadPos_) / static_cast<float>(sliceLen);
            const float win = 0.5f - 0.5f * std::cos(static_cast<float>(kTwoPi) * f);
            rL = revBufL_[static_cast<size_t>(idx % grainCap_)] * win;
            rR = revBufR_[static_cast<size_t>(idx % grainCap_)] * win;
            ++revReadPos_;
        }

        // Lush stereo riser wash reverb (keep feeding so it never starves!)
        const float washInL = pL * 0.80f + rL * 0.70f + inL * 0.45f;
        const float washInR = pR * 0.80f + rR * 0.70f + inR * 0.45f;
        float vL = 0.0f, vR = 0.0f;
        reverb_.process(washInL, washInR, juce::jlimit(0.84f, 0.96f, params.reverbDecay),
                        0.22f, 0.45f + t * params.stereoSpread * 0.85f, vL, vR, false);

        const float airNoise = nextWhiteNoise() * (0.06f * t * t);
        float sigL = (vL * 1.45f + pL * 0.85f + rL * 0.60f + airNoise);
        float sigR = (vR * 1.45f + pR * 0.85f + rR * 0.60f - airNoise * 0.7f);

        // Opening resonant Low-Pass sweep + gentle 155 Hz HPF
        if ((filterCounter_++ & 15) == 0)
        {
            const float startHz = juce::jlimit(250.0f, 3000.0f, params.filterStartHz);
            const float endHz   = juce::jlimit(3500.0f, 16000.0f, params.filterEndHz);
            const float lpHz = juce::jlimit(200.0f, static_cast<float>(sampleRate_ * 0.44),
                                            startHz * std::pow(endHz / startHz, t));
            lpL_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, lpHz, juce::jlimit(0.6f, 2.2f, params.resonance * 0.7f));
            lpR_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, lpHz, juce::jlimit(0.6f, 2.2f, params.resonance * 0.7f));
            hpL_.setParams(SimpleBiquad::Type::HighPass, sampleRate_, 155.0f, 0.707f);
            hpR_.setParams(SimpleBiquad::Type::HighPass, sampleRate_, 155.0f, 0.707f);
        }

        sigL = hpL_.process(lpL_.process(sigL));
        sigR = hpR_.process(lpR_.process(sigR));

        // Exponential crescendo envelope
        float env = (0.18f + 0.95f * std::pow(t, 1.25f));
        if (t > 0.95f)
            env *= (1.0f - t) / 0.05f;

        if (params.gateBuild)
        {
            const double safeBpm = juce::jmax(20.0, bpm);
            const double divPerBeat = (t > 0.72f) ? 8.0 : ((t > 0.42f) ? 4.0 : 2.0);
            gatePhase_ += (safeBpm / 60.0) * divPerBeat / sampleRate_;
            if (gatePhase_ >= 1.0) gatePhase_ -= 1.0;
            env *= (gatePhase_ < 0.55) ? 1.0f : 0.14f;
        }

        if (params.tremoloMix > 0.01f)
        {
            const double safeBpm = juce::jmax(20.0, bpm);
            const double rateHz = 1.0 / juce::jmax(0.02, getTremoloTimingBeats(params.tremoloTimingIdx) * (60.0 / safeBpm));
            tremPhase_ += rateHz / sampleRate_;
            if (tremPhase_ >= 1.0) tremPhase_ -= 1.0;
            const float lfo = 0.5f * (1.0f + static_cast<float>(std::cos(kTwoPi * tremPhase_)));
            env *= (1.0f - params.tremoloMix) + params.tremoloMix * (0.10f + 0.90f * lfo);
        }

        if (params.dropImpact && t > 0.88f)
        {
            const float im = (t - 0.88f) / 0.12f;
            const float sub = std::sin(static_cast<float>(kTwoPi) * 65.0f * (1.0f - im * 0.4f) * t);
            sigL += sub * 0.35f;
            sigR += sub * 0.35f;
        }

        wetOutL = sanitize(softLimit(sigL * env));
        wetOutR = sanitize(softLimit(sigR * env));
    }

private:
    float nextWhiteNoise() noexcept
    {
        noiseSeed_ = noiseSeed_ * 1664525u + 1013904223u;
        return (static_cast<float>((noiseSeed_ >> 8) & 0xFFFFu) / 32767.5f) - 1.0f;
    }

    double sampleRate_ = 44100.0;
    int grainCap_ = 0;
    std::vector<float> revBufL_, revBufR_;
    int writePos_ = 0;
    int revReadPos_ = 0;
    uint32_t activeRegionId_ = 0;
    int filterCounter_ = 0;
    double gatePhase_ = 0.0;
    double tremPhase_ = 0.0;
    uint32_t noiseSeed_ = 0x12345678u;

    StereoReverb reverb_;
    DualGrainPitchShifter shifter_;
    SimpleBiquad lpL_, lpR_, hpL_, hpR_;
    std::vector<CachedRiser> cache_;
};

} // namespace effectiz::dsp
