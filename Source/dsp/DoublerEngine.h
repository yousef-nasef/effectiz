#pragma once

#include "../model/PresetLibrary.h"
#include "DspUtils.h"

namespace effectiz::dsp
{

/**
 * Stereo Vocal Doubler engine:
 *  - Haas L/R micro-delays with opposing LFO modulation
 *  - Opposing micro-pitch detune (+/- cents)
 *  - Wet HPF to keep low-end clean and focused
 *  - Optional +12 st octave air layer
 */
class DoublerEngine
{
public:
    void prepare(double sampleRate)
    {
        sampleRate_ = juce::jmax(8000.0, sampleRate);
        const int maxDelay = static_cast<int>(sampleRate_ * 0.09) + 32;
        delayL_.prepare(maxDelay);
        delayR_.prepare(maxDelay);
        shifterL_.prepare(sampleRate_);
        shifterR_.prepare(sampleRate_);
        octShifter_.prepare(sampleRate_);
        reset();
    }

    void reset() noexcept
    {
        delayL_.reset(); delayR_.reset();
        shifterL_.reset(); shifterR_.reset();
        octShifter_.reset();
        hpL_.reset(); hpR_.reset();
        lpL_.reset(); lpR_.reset();
        lfoPhase_ = 0.0f;
        lastFilterSig_ = -1;
    }

    void processSample(float inL, float inR, bool isActive,
                       const DoublerParams& params, float& outL, float& outR) noexcept
    {
        const float mono = 0.5f * (sanitize(inL) + sanitize(inR));
        const float feed = isActive ? mono : 0.0f;

        delayL_.write(feed);
        delayR_.write(feed);

        if (!isActive)
        {
            outL = 0.0f;
            outR = 0.0f;
            return;
        }

        const int fSig = static_cast<int>(params.highPassHz) * 13 + static_cast<int>(params.toneLowPassHz);
        if (fSig != lastFilterSig_)
        {
            lastFilterSig_ = fSig;
            hpL_.setParams(SimpleBiquad::Type::HighPass, sampleRate_, params.highPassHz, 0.707f);
            hpR_.setParams(SimpleBiquad::Type::HighPass, sampleRate_, params.highPassHz, 0.707f);
            lpL_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, params.toneLowPassHz, 0.707f);
            lpR_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, params.toneLowPassHz, 0.707f);
        }

        lfoPhase_ += static_cast<float>(kTwoPi * params.modRateHz / sampleRate_);
        if (lfoPhase_ >= static_cast<float>(kTwoPi))
            lfoPhase_ -= static_cast<float>(kTwoPi);

        const float modMs = std::sin(lfoPhase_) * params.modDepth * 3.2f;
        const float dLsamp = static_cast<float>((params.delayLeftMs + modMs) * 0.001 * sampleRate_);
        const float dRsamp = static_cast<float>((params.delayRightMs - modMs) * 0.001 * sampleRate_);

        const float rawL = delayL_.read(dLsamp);
        const float rawR = delayR_.read(dRsamp);

        // Opposing micro-pitch detune (cents -> semitones)
        const float st = params.detuneCents * 0.01f;
        float detL = 0.0f, unusedR = 0.0f;
        float unusedL = 0.0f, detR = 0.0f;
        shifterL_.process(rawL, rawL, -st, detL, unusedR);
        shifterR_.process(rawR, rawR,  st, unusedL, detR);

        float octL = 0.0f, octR = 0.0f;
        if (params.octaveUpMix > 0.01f)
            octShifter_.process(rawL, rawR, 12.0f, octL, octR);

        float wL = lpL_.process(hpL_.process(detL * 0.85f + rawL * 0.25f + octL * params.octaveUpMix * 0.55f));
        float wR = lpR_.process(hpR_.process(detR * 0.85f + rawR * 0.25f + octR * params.octaveUpMix * 0.55f));

        outL = sanitize(wL);
        outR = sanitize(wR);
    }

private:
    double sampleRate_ = 44100.0;
    HermiteDelayLine delayL_, delayR_;
    DualGrainPitchShifter shifterL_, shifterR_, octShifter_;
    SimpleBiquad hpL_, hpR_, lpL_, lpR_;
    float lfoPhase_ = 0.0f;
    int lastFilterSig_ = -1;
};

} // namespace effectiz::dsp
