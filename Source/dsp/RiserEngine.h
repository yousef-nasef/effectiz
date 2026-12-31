#pragma once

#include "../model/PresetLibrary.h"
#include "DspUtils.h"
#include <vector>

namespace effectiz::dsp
{

/**
 * Vocal Riser Engine (Effectiz signature 7th module!):
 * Transforms any vocal phrase into a cinematic rising tension builder:
 *  - Captures & freezes the vocal tail into an airy stereo wash
 *  - Smoothly pitches up (0 -> +12 st, or preset range)
 *  - Sweeps resonant BP/HP filter upward across the region (350 Hz -> 8-10 kHz)
 *  - Layers subtle reversed-grain lift + stereo widening + exponential crescendo
 *  - Optional rhythmic accelerating Gate Build & Drop Impact burst at peak!
 */
class RiserEngine
{
public:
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
        noiseSeed_ = 0x12345678u;
        reverb_.reset();
        shifter_.reset();
        bpL_.reset(); bpR_.reset();
        hpL_.reset(); hpR_.reset();
    }

    void processSample(float inL, float inR, bool isActive, uint32_t regionId,
                       double regionProgress, const RiserParams& params, double bpm,
                       float& wetOutL, float& wetOutR) noexcept
    {
        // Always keep rolling buffer warm for the reverse-lift layer
        if (grainCap_ > 0)
        {
            revBufL_[static_cast<size_t>(writePos_)] = sanitize(inL);
            revBufR_[static_cast<size_t>(writePos_)] = sanitize(inR);
            if (++writePos_ >= grainCap_)
                writePos_ = 0;
        }

        if (!isActive)
        {
            // Let riser reverb tail decay cleanly after region ends
            if (activeRegionId_ != 0)
            {
                float tailL = 0.0f, tailR = 0.0f;
                reverb_.process(0.0f, 0.0f, 0.80f, 0.30f, params.stereoSpread, tailL, tailR, false);
                if (std::abs(tailL) < 1.0e-4f && std::abs(tailR) < 1.0e-4f)
                    activeRegionId_ = 0;
                wetOutL = sanitize(tailL * 0.45f);
                wetOutR = sanitize(tailR * 0.45f);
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
            filterCounter_ = 0;
        }

        const float t = static_cast<float>(juce::jlimit(0.0, 1.0, regionProgress));
        const bool shouldFreeze = (t > 0.22f) && (params.freezeAmount > 0.5f);

        // Rising pitch shifter feed
        const float currentSt = params.pitchStartSt + (params.pitchEndSt - params.pitchStartSt) * std::pow(t, 1.15f);
        float pL = 0.0f, pR = 0.0f;
        shifter_.process(inL, inR, currentSt, pL, pR);

        // Reversed vocal lift grain
        float rL = 0.0f, rR = 0.0f;
        if (grainCap_ > 64 && params.reverseLayer > 0.01f)
        {
            const int sliceLen = juce::jlimit(128, grainCap_ - 8, static_cast<int>(sampleRate_ * 0.35));
            if (revReadPos_ >= sliceLen) revReadPos_ = 0;
            int idx = writePos_ - 1 - revReadPos_;
            while (idx < 0) idx += grainCap_;
            const float f = static_cast<float>(revReadPos_) / static_cast<float>(sliceLen);
            const float win = 0.5f - 0.5f * std::cos(static_cast<float>(kTwoPi) * f);
            rL = revBufL_[static_cast<size_t>(idx % grainCap_)] * win * params.reverseLayer;
            rR = revBufR_[static_cast<size_t>(idx % grainCap_)] * win * params.reverseLayer;
            ++revReadPos_;
        }

        // Feed stereo riser wash reverb
        const float washInL = pL * 0.72f + rL * 0.60f + inL * 0.25f;
        const float washInR = pR * 0.72f + rR * 0.60f + inR * 0.25f;
        float vL = 0.0f, vR = 0.0f;
        const float dynamicWidth = 0.35f + t * params.stereoSpread * 0.95f;
        reverb_.process(washInL, washInR, params.reverbDecay, 0.22f, dynamicWidth, vL, vR, shouldFreeze);

        // Subtle airy shimmer noise layer at top of sweep (enhances vocal riser lift)
        const float airNoise = nextWhiteNoise() * (0.045f * t * t);

        float sigL = (vL * 0.95f + pL * 0.45f + rL * 0.35f + airNoise);
        float sigR = (vR * 0.95f + pR * 0.45f + rR * 0.35f - airNoise * 0.7f);

        // Exponential sweeping resonant HP + BP filters (350 Hz -> 8-10 kHz)
        if (++filterCounter_ >= 16)
        {
            filterCounter_ = 0;
            const float ratio = juce::jmax(1.01f, params.filterEndHz / juce::jmax(40.0f, params.filterStartHz));
            const float freq = juce::jlimit(80.0f, static_cast<float>(sampleRate_ * 0.42),
                                            params.filterStartHz * std::pow(ratio, t));
            bpL_.setParams(SimpleBiquad::Type::BandPass, sampleRate_, freq, params.resonance);
            bpR_.setParams(SimpleBiquad::Type::BandPass, sampleRate_, freq, params.resonance);
            hpL_.setParams(SimpleBiquad::Type::HighPass, sampleRate_, freq * 0.42f, 0.707f);
            hpR_.setParams(SimpleBiquad::Type::HighPass, sampleRate_, freq * 0.42f, 0.707f);
        }

        const float bpOutL = bpL_.process(sigL);
        const float bpOutR = bpR_.process(sigR);
        const float hpOutL = hpL_.process(sigL);
        const float hpOutR = hpR_.process(sigR);

        sigL = hpOutL * 0.58f + bpOutL * 0.75f;
        sigR = hpOutR * 0.58f + bpOutR * 0.75f;

        // Exponential crescendo envelope with peak release
        float env = std::pow(t, 1.55f) * 1.15f;
        if (t > 0.94f)
            env *= (1.0f - t) / 0.06f;

        // Optional accelerating Gate Build
        if (params.gateBuild)
        {
            const double safeBpm = juce::jmax(20.0, bpm);
            double divPerBeat = 2.0; // 1/8
            if (t > 0.72f)      divPerBeat = 8.0; // 1/32
            else if (t > 0.42f) divPerBeat = 4.0; // 1/16
            gatePhase_ += (safeBpm / 60.0) * divPerBeat / sampleRate_;
            if (gatePhase_ >= 1.0) gatePhase_ -= 1.0;
            const float g = (gatePhase_ < 0.55) ? 1.0f : 0.14f;
            env *= g;
        }

        // Optional Drop Impact burst right at peak (t > 0.90)
        if (params.dropImpact && t > 0.88f)
        {
            const float impactAmt = (t - 0.88f) / 0.12f;
            const float sub = std::sin(static_cast<float>(kTwoPi) * 65.0f * (1.0f - impactAmt * 0.4f) * t);
            sigL += sub * 0.35f * (1.0f - impactAmt * 0.5f);
            sigR += sub * 0.35f * (1.0f - impactAmt * 0.5f);
        }

        wetOutL = sanitize(sigL * env);
        wetOutR = sanitize(sigR * env);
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
    uint32_t noiseSeed_ = 0x12345678u;

    StereoReverb reverb_;
    DualGrainPitchShifter shifter_;
    SimpleBiquad bpL_, bpR_, hpL_, hpR_;
};

} // namespace effectiz::dsp
