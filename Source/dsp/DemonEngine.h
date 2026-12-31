#pragma once

#include "../model/PresetLibrary.h"
#include "DspUtils.h"

namespace effectiz::dsp
{

/**
 * Demon vocal engine: deep pitch shift (-5 to -17 st or animated Build sweep),
 * formant low-shelf weight, asymmetric warmth saturation, stereo widening,
 * and optional cavernous dark reverb.
 */
class DemonEngine
{
public:
    void prepare(double sampleRate)
    {
        sampleRate_ = juce::jmax(8000.0, sampleRate);
        shifter_.prepare(sampleRate_);
        haasR_.prepare(static_cast<int>(sampleRate_ * 0.08) + 16);
        reverb_.prepare(sampleRate_);
        reset();
    }

    void reset() noexcept
    {
        shifter_.reset();
        haasR_.reset();
        reverb_.reset();
        lowShelfL_.reset(); lowShelfR_.reset();
        lowPassL_.reset();  lowPassR_.reset();
        lastShelfGain_ = -999.0f;
    }

    void processSample(float inL, float inR, bool isActive, double regionProgress,
                       const DemonParams& params, float& outL, float& outR) noexcept
    {
        const float targetSt = params.buildDown
            ? (params.semitones * static_cast<float>(juce::jlimit(0.0, 1.0, regionProgress)))
            : params.semitones;

        const float feedL = isActive ? inL : 0.0f;
        const float feedR = isActive ? inR : 0.0f;

        float pL = 0.0f, pR = 0.0f;
        shifter_.process(feedL, feedR, targetSt, pL, pR);

        if (std::abs(params.formantLowGainDb - lastShelfGain_) > 0.1f)
        {
            lastShelfGain_ = params.formantLowGainDb;
            lowShelfL_.setParams(SimpleBiquad::Type::LowShelf, sampleRate_, 260.0f, 0.7f, params.formantLowGainDb);
            lowShelfR_.setParams(SimpleBiquad::Type::LowShelf, sampleRate_, 260.0f, 0.7f, params.formantLowGainDb);
            lowPassL_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, 4200.0f, 0.707f);
            lowPassR_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, 4200.0f, 0.707f);
        }

        // Low formant emphasis + gentle grit saturation
        float dL = softClipDrive(lowShelfL_.process(pL), params.drive);
        float dR = softClipDrive(lowShelfR_.process(pR), params.drive);
        dL = lowPassL_.process(dL);
        dR = lowPassR_.process(dR);

        // Stereo micro-offset for menacing width
        haasR_.write(dR);
        const float spreadDelay = static_cast<float>(sampleRate_ * 0.011 * params.stereoWidth);
        const float wR = dR * (1.0f - params.stereoWidth * 0.5f)
                       + haasR_.read(juce::jmax(2.0f, spreadDelay)) * (params.stereoWidth * 0.5f);

        float vL = 0.0f, vR = 0.0f;
        if (params.reverbSend > 0.01f)
            reverb_.process(dL, wR, 0.80f, 0.65f, 1.0f, vL, vR, false);

        const float dryA = isActive ? params.dryBlend : 0.0f;
        outL = sanitize(dL * 0.95f + feedL * dryA + vL * params.reverbSend * 0.55f);
        outR = sanitize(wR * 0.95f + feedR * dryA + vR * params.reverbSend * 0.55f);
    }

private:
    double sampleRate_ = 44100.0;
    DualGrainPitchShifter shifter_;
    HermiteDelayLine haasR_;
    StereoReverb reverb_;
    SimpleBiquad lowShelfL_, lowShelfR_, lowPassL_, lowPassR_;
    float lastShelfGain_ = -999.0f;
};

} // namespace effectiz::dsp
