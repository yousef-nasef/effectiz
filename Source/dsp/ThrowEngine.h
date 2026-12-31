#pragma once

#include "../model/PresetLibrary.h"
#include "DspUtils.h"

namespace effectiz::dsp
{

/**
 * Soundtoys EchoBoy-inspired Vocal Delay Throw Engine:
 *  - Sample-accurate tempo lock (zero drift, zero stretched R/L taps, 5 ms de-zipper crossfade)
 *  - True L<->R ping-pong bouncing with mono vocal send
 *  - Input sibilance softener (7.5 kHz LP) so S/T echoes stay silky
 *  - Asymmetric tube/tape saturation + DC blocker inside feedback loop
 *    so each repeat gets progressively warmer and sits deeper in the mix
 *  - Subtle wow/chorus width strictly POST-feedback loop (never drifts the beat grid!)
 *  - Musical vocal auto-ducking (ducks wet throw while lead vocal is active, blooms in gaps)
 *  - High-density diffusion reverb send for SPACE / VERB / TAPE styles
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

        // Tiny post-loop stereo chorus/wow micro-delays (outside feedback path!)
        const int maxWow = static_cast<int>(sampleRate_ * 0.03) + 16;
        wowL_.prepare(maxWow);
        wowR_.prepare(maxWow);

        reverb_.prepare(sampleRate_);
        reset();
    }

    void reset() noexcept
    {
        delayL_.reset();
        delayR_.reset();
        wowL_.reset();
        wowR_.reset();
        sibLpL_.reset();
        sibLpR_.reset();
        hpL_.reset(); hpR_.reset();
        lpL_.reset(); lpR_.reset();
        reverb_.reset();

        dcX1L_ = dcY1L_ = 0.0f;
        dcX1R_ = dcY1R_ = 0.0f;
        lfoPhase_ = 0.0f;
        duckEnv_ = 0.0f;
        lastStyleSig_ = -1;
        curDelaySamp_ = 0.0f;
        prevDelaySamp_ = 0.0f;
        xfadePos_ = 1.0f;
        delayInitialized_ = false;
        sibLpL_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, 7500.0f, 0.707f);
        sibLpR_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, 7500.0f, 0.707f);
    }

    void processSample(float inL, float inR, float sendAmount,
                       const ThrowParams& params, double delayBeats, double bpm,
                       float& wetOutL, float& wetOutR,
                       float dryVocalEnvInput = -1.0f) noexcept
    {
        const double safeBpm = juce::jmax(20.0, bpm);
        const double targetBeats = (params.beatMultOverride > 0.0f)
                                 ? static_cast<double>(params.beatMultOverride)
                                 : delayBeats;

        // Exact sample-accurate tempo-locked delay time (ZERO drift!)
        const float exactDelaySamp = static_cast<float>(juce::jlimit(
            sampleRate_ * 0.015,
            static_cast<double>(delayL_.size() - 8),
            targetBeats * (60.0 / safeBpm) * sampleRate_));

        if (!delayInitialized_)
        {
            curDelaySamp_ = exactDelaySamp;
            prevDelaySamp_ = exactDelaySamp;
            xfadePos_ = 1.0f;
            delayInitialized_ = true;
        }
        else if (std::abs(exactDelaySamp - curDelaySamp_) > 1.0f)
        {
            // Trigger clean 5 ms dual-tap crossfade (no pitch warp, no timing lag!)
            prevDelaySamp_ = curDelaySamp_;
            curDelaySamp_ = exactDelaySamp;
            xfadePos_ = 0.0f;
        }

        // Update style filters inside feedback loop
        const int styleSig = static_cast<int>(params.lowCutHz) * 7 + static_cast<int>(params.highCutHz);
        if (styleSig != lastStyleSig_)
        {
            lastStyleSig_ = styleSig;
            hpL_.setParams(SimpleBiquad::Type::HighPass, sampleRate_, params.lowCutHz, 0.707f);
            hpR_.setParams(SimpleBiquad::Type::HighPass, sampleRate_, params.lowCutHz, 0.707f);
            lpL_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, params.highCutHz, 0.707f);
            lpR_.setParams(SimpleBiquad::Type::LowPass, sampleRate_, params.highCutHz, 0.707f);
        }

        // Read exact tempo-locked taps (identical delay on L and R for dead-on beat sync!)
        float readL = 0.0f;
        float readR = 0.0f;
        if (xfadePos_ < 1.0f)
        {
            const float xfadeStep = 1.0f / juce::jmax(16.0f, static_cast<float>(sampleRate_ * 0.005));
            xfadePos_ = juce::jmin(1.0f, xfadePos_ + xfadeStep);
            const float wNew = 0.5f - 0.5f * std::cos(static_cast<float>(kPi) * xfadePos_);
            const float wOld = 1.0f - wNew;
            readL = delayL_.read(prevDelaySamp_) * wOld + delayL_.read(curDelaySamp_) * wNew;
            readR = delayR_.read(prevDelaySamp_) * wOld + delayR_.read(curDelaySamp_) * wNew;
        }
        else
        {
            readL = delayL_.read(curDelaySamp_);
            readR = delayR_.read(curDelaySamp_);
        }

        // EchoBoy progressive analog saturation + DC block + musical tone shaping
        const float satL = dcBlockL(echoBoySaturate(readL, params.drive));
        const float satR = dcBlockR(echoBoySaturate(readR, params.drive));
        const float filtL = lpL_.process(hpL_.process(satL));
        const float filtR = lpR_.process(hpR_.process(satR));

        // Input vocal sibilance softener so S/T echoes stay silky smooth
        const float cleanSendL = sibLpL_.process(sanitize(inL)) * sendAmount;
        const float cleanSendR = sibLpR_.process(sanitize(inR)) * sendAmount;
        const float monoSend = 0.5f * (cleanSendL + cleanSendR);

        // True Ping-Pong feeding: L gets full mono hit, R gets attenuated by (1 - pp)
        const float pp = juce::jlimit(0.0f, 1.0f, params.pingPong);
        const float sendL = (pp > 0.05f) ? monoSend : cleanSendL;
        const float sendR = (pp > 0.05f) ? (monoSend * (1.0f - pp)) : cleanSendR;

        // Cross-feed inside loop at EXACT same delay time -> dead-on L/R/L/R ping-pong!
        const float fb = juce::jlimit(0.0f, 0.88f, params.feedback);
        const float fbL = filtL * (1.0f - pp) + filtR * pp;
        const float fbR = filtR * (1.0f - pp) + filtL * pp;

        delayL_.write(sanitize(sendL + fbL * fb));
        delayR_.write(sanitize(sendR + fbR * fb));

        // Post-loop EchoBoy wow/chorus stereo width (OUTSIDE feedback path — zero beat drift!)
        float outL = filtL;
        float outR = filtR;
        if (params.modulation > 0.005f)
        {
            wowL_.write(filtL);
            wowR_.write(filtR);
            lfoPhase_ += static_cast<float>(kTwoPi * 0.72 / sampleRate_);
            if (lfoPhase_ >= static_cast<float>(kTwoPi))
                lfoPhase_ -= static_cast<float>(kTwoPi);
            const float depthMs = params.modulation * 1.4f;
            const float baseMs = 2.2f;
            const float dLsamp = static_cast<float>((baseMs + std::sin(lfoPhase_) * depthMs) * 0.001 * sampleRate_);
            const float dRsamp = static_cast<float>((baseMs - std::sin(lfoPhase_) * depthMs) * 0.001 * sampleRate_);
            const float modAmt = juce::jlimit(0.0f, 0.55f, params.modulation * 0.9f);
            outL = outL * (1.0f - modAmt) + wowL_.read(dLsamp) * modAmt;
            outR = outR * (1.0f - modAmt) + wowR_.read(dRsamp) * modAmt;
        }

        // Diffusion reverb smear for SPACE / VERB / TAPE styles (post-loop)
        if (params.reverbSend > 0.01f)
        {
            float vL = 0.0f, vR = 0.0f;
            reverb_.process(outL, outR, 0.74f, 0.36f, 0.95f, vL, vR, false);
            const float vAmt = params.reverbSend * 0.62f;
            outL += vL * vAmt;
            outR += vR * vAmt;
        }

        // Musical vocal auto-ducking (ducks up to ~ -4.5 dB while dry vocal is singing)
        const float envIn = (dryVocalEnvInput >= 0.0f)
                          ? dryVocalEnvInput
                          : juce::jmax(std::abs(inL), std::abs(inR));
        const float coeff = (envIn > duckEnv_) ? atkCoeff() : relCoeff();
        duckEnv_ += coeff * (envIn - duckEnv_);
        const float duckAmount = juce::jlimit(0.0f, 1.0f, duckEnv_ * 2.2f);
        const float duckGain = 1.0f - 0.40f * duckAmount; // gentle 0 -> -4.4 dB tuck

        wetOutL = sanitize(outL * duckGain);
        wetOutR = sanitize(outR * duckGain);
    }

private:
    float atkCoeff() const noexcept
    {
        return 1.0f - std::exp(-1.0f / juce::jmax(1.0f, static_cast<float>(sampleRate_ * 0.008)));
    }

    float relCoeff() const noexcept
    {
        return 1.0f - std::exp(-1.0f / juce::jmax(1.0f, static_cast<float>(sampleRate_ * 0.140)));
    }

    static float echoBoySaturate(float x, float drive) noexcept
    {
        const float d = juce::jlimit(0.0f, 1.0f, drive);
        if (d < 0.005f)
            return x;
        const float k = 1.0f + d * 2.6f;
        const float bias = 0.04f * d; // subtle asymmetric 2nd-harmonic tube/tape warmth
        const float y = std::tanh((x + bias) * k) - std::tanh(bias * k);
        return y / std::tanh(k);
    }

    float dcBlockL(float x) noexcept
    {
        const float y = x - dcX1L_ + 0.995f * dcY1L_;
        dcX1L_ = x;
        dcY1L_ = y;
        return y;
    }

    float dcBlockR(float x) noexcept
    {
        const float y = x - dcX1R_ + 0.995f * dcY1R_;
        dcX1R_ = x;
        dcY1R_ = y;
        return y;
    }

    double sampleRate_ = 44100.0;
    HermiteDelayLine delayL_, delayR_;
    HermiteDelayLine wowL_, wowR_;
    SimpleBiquad sibLpL_, sibLpR_;
    SimpleBiquad hpL_, hpR_, lpL_, lpR_;
    StereoReverb reverb_;

    float dcX1L_ = 0.0f, dcY1L_ = 0.0f;
    float dcX1R_ = 0.0f, dcY1R_ = 0.0f;
    float lfoPhase_ = 0.0f;
    float duckEnv_ = 0.0f;
    float curDelaySamp_ = 0.0f;
    float prevDelaySamp_ = 0.0f;
    float xfadePos_ = 1.0f;
    bool delayInitialized_ = false;
    int lastStyleSig_ = -1;
};

} // namespace effectiz::dsp
