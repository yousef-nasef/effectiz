#pragma once

#include "../model/PresetLibrary.h"
#include "DspUtils.h"

namespace effectiz::dsp
{

/**
 * Variable-speed Tape Stop / Spin-Up / Half-Time / Cassette Wobble engine.
 * Uses a Hermite-interpolated circular delay buffer with dynamic LP darkening.
 */
class TapeEngine
{
public:
    void prepare(double sampleRate)
    {
        sampleRate_ = juce::jmax(8000.0, sampleRate);
        const int bufSamples = static_cast<int>(sampleRate_ * 4.5) + 64;
        delayL_.prepare(bufSamples);
        delayR_.prepare(bufSamples);
        reset();
    }

    void reset() noexcept
    {
        delayL_.reset();
        delayR_.reset();
        lpL_.reset();
        lpR_.reset();
        activeRegionId_ = 0;
        readOffset_ = 1.0;
        wobblePhase_ = 0.0f;
        lpL_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, 18000.0f, 0.707f);
        lpR_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, 18000.0f, 0.707f);
        lpUpdateCounter_ = 0;
    }

    void processSample(float inL, float inR, bool isActive, uint32_t regionId,
                       double regionProgress, const TapeParams& params,
                       float& outL, float& outR) noexcept
    {
        delayL_.write(inL);
        delayR_.write(inR);

        if (!isActive)
        {
            activeRegionId_ = 0;
            readOffset_ += 0.02 * (1.0 - readOffset_);
            outL = sanitize(inL);
            outR = sanitize(inR);
            return;
        }

        if (regionId != activeRegionId_)
        {
            activeRegionId_ = regionId;
            if (params.mode == 1) // Spin-up starts slower and further back
                readOffset_ = juce::jmin(static_cast<double>(delayL_.size() - 16), sampleRate_ * 0.25);
            else
                readOffset_ = 2.0;
        }

        const double t = juce::jlimit(0.0, 1.0, regionProgress);
        double speed = 1.0;

        switch (params.mode)
        {
            case 0: // Tape Stop (decelerate 1.0 -> 0.0)
                speed = std::pow(1.0 - t, juce::jmax(0.4f, params.curve));
                break;
            case 1: // Spin-Up (accelerate 0.05 -> 1.0)
                speed = 0.05 + 0.95 * std::pow(t, juce::jmax(0.4f, params.curve));
                break;
            case 2: // Half-Time (0.5x speed)
                speed = 0.5;
                break;
            case 3: // Cassette Wobble (pitch flutter around 1.0x)
            default:
                speed = 1.0;
                break;
        }

        // Subtle wow & flutter modulation
        wobblePhase_ += static_cast<float>(kTwoPi * (params.mode == 3 ? 3.2 : 1.4) / sampleRate_);
        if (wobblePhase_ >= static_cast<float>(kTwoPi))
            wobblePhase_ -= static_cast<float>(kTwoPi);
        const double wobble = std::sin(wobblePhase_) * params.flutter * (params.mode == 3 ? 38.0 : 8.0);

        // Advance read head offset: delay increases by (1 - speed) samples per sample
        readOffset_ = juce::jlimit(2.0, static_cast<double>(delayL_.size() - 16),
                                   readOffset_ + (1.0 - speed));

        const float effectiveOffset = static_cast<float>(juce::jlimit(
            2.0, static_cast<double>(delayL_.size() - 16), readOffset_ + wobble));

        float sL = delayL_.read(effectiveOffset);
        float sR = delayR_.read(effectiveOffset);

        // Tape saturation warmth
        sL = softClipDrive(sL, params.saturation);
        sR = softClipDrive(sR, params.saturation);

        // Dynamic low-pass darkening as tape slows down
        if (++lpUpdateCounter_ >= 32)
        {
            lpUpdateCounter_ = 0;
            const float cutoff = juce::jlimit(220.0f, 18000.0f,
                params.lowPassHz + static_cast<float>(speed) * (16000.0f - params.lowPassHz));
            lpL_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, cutoff, 0.707f);
            lpR_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, cutoff, 0.707f);
        }

        sL = lpL_.process(sL);
        sR = lpR_.process(sR);

        // Smooth fade to silence at the very bottom of a Tape Stop
        if (params.mode == 0 && speed < 0.04)
        {
            const float stopFade = static_cast<float>(speed / 0.04);
            sL *= stopFade;
            sR *= stopFade;
        }

        outL = sanitize(sL);
        outR = sanitize(sR);
    }

private:
    double sampleRate_ = 44100.0;
    HermiteDelayLine delayL_, delayR_;
    SimpleBiquad lpL_, lpR_;
    uint32_t activeRegionId_ = 0;
    double readOffset_ = 2.0;
    float wobblePhase_ = 0.0f;
    int lpUpdateCounter_ = 0;
};

} // namespace effectiz::dsp
