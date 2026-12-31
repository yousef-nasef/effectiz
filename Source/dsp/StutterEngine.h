#pragma once

#include "../model/PresetLibrary.h"
#include "DspUtils.h"
#include <vector>

namespace effectiz::dsp
{

/**
 * Tempo-synced Vocal Stutter / Beat Repeat engine.
 * Latches the vocal at region entry and loops slices with smooth 3ms cosine crossfades.
 * Supports 1/8, 1/16, Triplets, Dry Stutter, Ping Pong, Nintendo (bitcrush), Hall, and Accelerate.
 */
class StutterEngine
{
public:
    void prepare(double sampleRate)
    {
        sampleRate_ = juce::jmax(8000.0, sampleRate);
        maxCapture_ = static_cast<int>(sampleRate_ * 1.5);
        capL_.assign(static_cast<size_t>(maxCapture_), 0.0f);
        capR_.assign(static_cast<size_t>(maxCapture_), 0.0f);
        hallReverb_.prepare(sampleRate_);
        reset();
    }

    void reset() noexcept
    {
        std::fill(capL_.begin(), capL_.end(), 0.0f);
        std::fill(capR_.begin(), capR_.end(), 0.0f);
        activeRegionId_ = 0;
        capturedLen_ = 0;
        targetSliceLen_ = 0;
        playPos_ = 0;
        repeatCount_ = 0;
        crushCounter_ = 0;
        holdL_ = holdR_ = 0.0f;
        hallReverb_.reset();
    }

    void processSample(float inL, float inR, bool isActive, uint32_t regionId,
                       double regionProgress, const StutterParams& params, double bpm,
                       float& outL, float& outR) noexcept
    {
        if (!isActive || maxCapture_ < 64)
        {
            activeRegionId_ = 0;
            capturedLen_ = 0;
            playPos_ = 0;
            repeatCount_ = 0;
            outL = sanitize(inL);
            outR = sanitize(inR);
            return;
        }

        const double safeBpm = juce::jmax(20.0, bpm);
        double divBeats = juce::jmax(0.0625, static_cast<double>(params.divisionBeats));
        if (params.accelerate)
        {
            if (regionProgress > 0.72)      divBeats *= 0.25;
            else if (regionProgress > 0.42) divBeats *= 0.50;
        }

        const int sliceLen = juce::jlimit(64, maxCapture_ - 1,
                                          static_cast<int>(divBeats * (60.0 / safeBpm) * sampleRate_));

        if (regionId != activeRegionId_)
        {
            activeRegionId_ = regionId;
            capturedLen_ = 0;
            targetSliceLen_ = sliceLen;
            playPos_ = 0;
            repeatCount_ = 0;
            crushCounter_ = 0;
        }

        // Capture initial slice cleanly from live input
        if (capturedLen_ < targetSliceLen_)
        {
            capL_[static_cast<size_t>(capturedLen_)] = sanitize(inL);
            capR_[static_cast<size_t>(capturedLen_)] = sanitize(inR);
            ++capturedLen_;
            outL = sanitize(inL);
            outR = sanitize(inR);
            return;
        }

        const int activeLen = juce::jlimit(64, capturedLen_, sliceLen);
        if (playPos_ >= activeLen)
        {
            playPos_ = 0;
            ++repeatCount_;
        }

        float sL = capL_[static_cast<size_t>(playPos_)];
        float sR = capR_[static_cast<size_t>(playPos_)];

        // 3ms click-free cosine crossfade at loop edges + optional gate shaping
        const float duty = juce::jlimit(0.15f, 1.0f, params.gate);
        const int audibleLen = juce::jmax(32, static_cast<int>(activeLen * duty));
        const int fadeLen = juce::jmin(audibleLen / 3, static_cast<int>(sampleRate_ * 0.003));
        float env = 1.0f;
        if (playPos_ >= audibleLen)
        {
            env = 0.0f;
        }
        else if (fadeLen > 1)
        {
            if (playPos_ < fadeLen)
                env = 0.5f - 0.5f * std::cos(static_cast<float>(kPi) * (static_cast<float>(playPos_) / fadeLen));
            else if (playPos_ > audibleLen - fadeLen)
                env = 0.5f - 0.5f * std::cos(static_cast<float>(kPi) * (static_cast<float>(audibleLen - playPos_) / fadeLen));
        }
        sL *= env;
        sR *= env;

        // Optional Nintendo bit-crush / sample-rate reduction
        if (params.bitCrush > 0.01f)
        {
            const int holdStep = 1 + static_cast<int>(params.bitCrush * 9.0f);
            if (crushCounter_++ >= holdStep)
            {
                crushCounter_ = 0;
                const float levels = std::pow(2.0f, 12.0f - params.bitCrush * 8.0f);
                holdL_ = std::round(sL * levels) / levels;
                holdR_ = std::round(sR * levels) / levels;
            }
            sL = sL * (1.0f - params.bitCrush) + holdL_ * params.bitCrush;
            sR = sR * (1.0f - params.bitCrush) + holdR_ * params.bitCrush;
        }

        // Optional alternating Ping-Pong panning per stutter hit
        if (params.pingPong > 0.01f)
        {
            const bool rightHit = (repeatCount_ & 1) != 0;
            const float gainL = rightHit ? (1.0f - params.pingPong * 0.85f) : 1.0f;
            const float gainR = rightHit ? 1.0f : (1.0f - params.pingPong * 0.85f);
            sL *= gainL;
            sR *= gainR;
        }

        // Optional Hall reverb wash
        if (params.reverbSend > 0.01f)
        {
            float vL = 0.0f, vR = 0.0f;
            hallReverb_.process(sL, sR, 0.78f, 0.35f, 0.9f, vL, vR, false);
            sL += vL * params.reverbSend * 0.70f;
            sR += vR * params.reverbSend * 0.70f;
        }

        ++playPos_;
        outL = sanitize(sL);
        outR = sanitize(sR);
    }

private:
    double sampleRate_ = 44100.0;
    int maxCapture_ = 0;
    std::vector<float> capL_, capR_;
    uint32_t activeRegionId_ = 0;
    int capturedLen_ = 0;
    int targetSliceLen_ = 0;
    int playPos_ = 0;
    int repeatCount_ = 0;
    int crushCounter_ = 0;
    float holdL_ = 0.0f, holdR_ = 0.0f;
    StereoReverb hallReverb_;
};

} // namespace effectiz::dsp
