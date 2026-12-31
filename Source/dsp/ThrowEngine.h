#pragma once

#include "../model/PresetLibrary.h"
#include "DspUtils.h"

namespace effectiz::dsp
{

/**
 * Tempo-synced Stereo / Ping-Pong Delay Throw with 6 signature colorations
 * (TAPE, ANLG, DIGI, PHONE, SPACE, DARK) plus SLAP, VERB, and SPECIAL presets.
 * Echo tails naturally ring out after the drawn region ends.
 */
class ThrowEngine
{
public:
    void prepare(double sampleRate)
    {
        sampleRate_ = juce::jmax(8000.0, sampleRate);
        const int maxDelay = static_cast<int>(sampleRate_ * 4.5) + 64;
        delayL_.prepare(maxDelay);
        delayR_.prepare(maxDelay);
        reverb_.prepare(sampleRate_);
        reset();
    }

    void reset() noexcept
    {
        delayL_.reset();
        delayR_.reset();
        hpL_.reset(); hpR_.reset();
        lpL_.reset(); lpR_.reset();
        reverb_.reset();
        lfoPhase_ = 0.0f;
        lastStyleSig_ = -1;
        smoothedDelaySamp_ = static_cast<float>(sampleRate_ * 0.375);
    }

    void processSample(float inL, float inR, float sendAmount,
                       const ThrowParams& params, double delayBeats, double bpm,
                       float& wetOutL, float& wetOutR) noexcept
    {
        const double safeBpm = juce::jmax(20.0, bpm);
        const float targetBeats = (params.beatMultOverride > 0.0f)
                                ? params.beatMultOverride
                                : static_cast<float>(delayBeats);
        const float targetSamp = juce::jlimit(
            static_cast<float>(sampleRate_ * 0.025),
            static_cast<float>(delayL_.size() - 8),
            static_cast<float>(targetBeats * (60.0 / safeBpm) * sampleRate_));

        // Smooth delay time changes to avoid harsh clicks
        smoothedDelaySamp_ += 0.002f * (targetSamp - smoothedDelaySamp_);

        const int styleSig = static_cast<int>(params.lowCutHz) * 7 + static_cast<int>(params.highCutHz);
        if (styleSig != lastStyleSig_)
        {
            lastStyleSig_ = styleSig;
            hpL_.setParams(SimpleBiquad::Type::HighPass, sampleRate_, params.lowCutHz, 0.707f);
            hpR_.setParams(SimpleBiquad::Type::HighPass, sampleRate_, params.lowCutHz, 0.707f);
            lpL_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, params.highCutHz, 0.707f);
            lpR_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, params.highCutHz, 0.707f);
        }

        // Subtle analog/tape flutter modulation
        lfoPhase_ += static_cast<float>(kTwoPi * 0.65 / sampleRate_);
        if (lfoPhase_ >= static_cast<float>(kTwoPi))
            lfoPhase_ -= static_cast<float>(kTwoPi);
        const float modSamp = std::sin(lfoPhase_) * params.modulation * static_cast<float>(sampleRate_ * 0.0025);

        const float readL = delayL_.read(smoothedDelaySamp_ + modSamp);
        const float readR = delayR_.read(smoothedDelaySamp_ * (1.0f + 0.015f * params.pingPong) - modSamp);

        const float filtL = lpL_.process(hpL_.process(softClipDrive(readL, params.drive)));
        const float filtR = lpR_.process(hpR_.process(softClipDrive(readR, params.drive)));

        const float fb = juce::jlimit(0.0f, 0.88f, params.feedback);
        const float pp = juce::jlimit(0.0f, 1.0f, params.pingPong);

        const float sendL = sanitize(inL) * sendAmount;
        const float sendR = sanitize(inR) * sendAmount;

        // Cross-feed for ping-pong stereo bounce
        const float fbL = filtL * (1.0f - pp) + filtR * pp;
        const float fbR = filtR * (1.0f - pp) + filtL * pp;

        delayL_.write(sendL + fbL * fb);
        delayR_.write(sendR + fbR * fb);

        float verbL = 0.0f, verbR = 0.0f;
        if (params.reverbSend > 0.01f)
            reverb_.process(filtL, filtR, 0.72f, 0.38f, 0.9f, verbL, verbR, false);

        const float vAmt = params.reverbSend * 0.65f;
        wetOutL = sanitize(filtL + verbL * vAmt);
        wetOutR = sanitize(filtR + verbR * vAmt);
    }

private:
    double sampleRate_ = 44100.0;
    HermiteDelayLine delayL_, delayR_;
    SimpleBiquad hpL_, hpR_, lpL_, lpR_;
    StereoReverb reverb_;
    float lfoPhase_ = 0.0f;
    float smoothedDelaySamp_ = 16000.0f;
    int lastStyleSig_ = -1;
};

} // namespace effectiz::dsp
