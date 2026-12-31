#pragma once

#include "../model/FxTypes.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace effectiz::dsp
{

constexpr double kTwoPi = 6.28318530717958647692;
constexpr double kPi    = 3.14159265358979323846;

inline float sanitize(float x) noexcept
{
    return std::isfinite(x) ? x : 0.0f;
}

inline float softLimit(float x) noexcept
{
    if (!std::isfinite(x))
        return 0.0f;
    // Transparent below ~0.85, smoothly approaches +/-1.0
    const float ax = std::abs(x);
    if (ax <= 0.85f)
        return x;
    const float excess = (ax - 0.85f) / 0.15f;
    const float shaped = 0.85f + 0.15f * std::tanh(excess);
    return x >= 0.0f ? shaped : -shaped;
}

inline float softClipDrive(float x, float drive) noexcept
{
    const float d = juce::jlimit(0.0f, 1.0f, drive);
    if (d < 0.001f)
        return x;
    const float k = 1.0f + d * 4.0f;
    return std::tanh(x * k) / std::tanh(k);
}

inline double computeRegionEnvelope(double beat, const FxRegion& r, double bpm, double minFadeMs = 5.0) noexcept
{
    const double len = r.lengthBeats();
    if (len <= 1.0e-5 || beat < r.startBeat || beat >= r.endBeat)
        return 0.0;

    const double t = juce::jlimit(0.0, 1.0, (beat - r.startBeat) / len);
    const double safeBpm = juce::jmax(20.0, bpm);
    const double minFadeBeats = (minFadeMs * 0.001) * (safeBpm / 60.0);
    const double edgeFrac = juce::jlimit(0.001, 0.45, minFadeBeats / len);

    double shapeGain = 1.0;
    switch (r.shape)
    {
        case EnvelopeShape::Smooth:
        {
            const double fade = juce::jmax(edgeFrac, juce::jmin(0.18, 0.12));
            if (t < fade)
                shapeGain = 0.5 - 0.5 * std::cos(kPi * (t / fade));
            else if (t > 1.0 - fade)
                shapeGain = 0.5 - 0.5 * std::cos(kPi * ((1.0 - t) / fade));
            break;
        }
        case EnvelopeShape::Sharp:
        {
            if (t < edgeFrac)
                shapeGain = t / edgeFrac;
            else if (t > 1.0 - edgeFrac)
                shapeGain = (1.0 - t) / edgeFrac;
            break;
        }
        case EnvelopeShape::RampUp:
        {
            shapeGain = std::pow(t, 1.45);
            if (t > 1.0 - edgeFrac)
                shapeGain *= (1.0 - t) / edgeFrac;
            break;
        }
        case EnvelopeShape::RampDown:
        {
            shapeGain = std::pow(1.0 - t, 1.45);
            if (t < edgeFrac)
                shapeGain *= t / edgeFrac;
            break;
        }
        case EnvelopeShape::Bell:
        {
            shapeGain = std::sin(kPi * t);
            shapeGain = shapeGain * shapeGain;
            break;
        }
        default:
            break;
    }

    return juce::jlimit(0.0, 1.0, shapeGain);
}

class SimpleBiquad
{
public:
    enum class Type { LowPass, HighPass, BandPass, LowShelf, HighShelf };

    void reset() noexcept
    {
        z1_ = 0.0f;
        z2_ = 0.0f;
    }

    void setParams(Type type, double sampleRate, float freqHz, float q = 0.707f, float gainDb = 0.0f) noexcept
    {
        const double sr = juce::jmax(8000.0, sampleRate);
        const double fc = juce::jlimit(18.0, sr * 0.45, static_cast<double>(freqHz));
        const double qSafe = juce::jlimit(0.25, 10.0, static_cast<double>(q));

        const double w0 = kTwoPi * fc / sr;
        const double cosw = std::cos(w0);
        const double sinw = std::sin(w0);
        const double alpha = sinw / (2.0 * qSafe);
        const double A = std::pow(10.0, static_cast<double>(gainDb) / 40.0);

        double b0 = 1.0, b1 = 0.0, b2 = 0.0;
        double a0 = 1.0, a1 = 0.0, a2 = 0.0;

        switch (type)
        {
            case Type::LowPass:
                b0 = (1.0 - cosw) * 0.5;
                b1 = 1.0 - cosw;
                b2 = b0;
                a0 = 1.0 + alpha;
                a1 = -2.0 * cosw;
                a2 = 1.0 - alpha;
                break;
            case Type::HighPass:
                b0 = (1.0 + cosw) * 0.5;
                b1 = -(1.0 + cosw);
                b2 = b0;
                a0 = 1.0 + alpha;
                a1 = -2.0 * cosw;
                a2 = 1.0 - alpha;
                break;
            case Type::BandPass:
                b0 = alpha;
                b1 = 0.0;
                b2 = -alpha;
                a0 = 1.0 + alpha;
                a1 = -2.0 * cosw;
                a2 = 1.0 - alpha;
                break;
            case Type::LowShelf:
            {
                const double sqrtA = std::sqrt(A);
                const double twoSqrtAAlpha = 2.0 * sqrtA * alpha;
                b0 = A * ((A + 1.0) - (A - 1.0) * cosw + twoSqrtAAlpha);
                b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cosw);
                b2 = A * ((A + 1.0) - (A - 1.0) * cosw - twoSqrtAAlpha);
                a0 = (A + 1.0) + (A - 1.0) * cosw + twoSqrtAAlpha;
                a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cosw);
                a2 = (A + 1.0) + (A - 1.0) * cosw - twoSqrtAAlpha;
                break;
            }
            case Type::HighShelf:
            {
                const double sqrtA = std::sqrt(A);
                const double twoSqrtAAlpha = 2.0 * sqrtA * alpha;
                b0 = A * ((A + 1.0) + (A - 1.0) * cosw + twoSqrtAAlpha);
                b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cosw);
                b2 = A * ((A + 1.0) + (A - 1.0) * cosw - twoSqrtAAlpha);
                a0 = (A + 1.0) - (A - 1.0) * cosw + twoSqrtAAlpha;
                a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cosw);
                a2 = (A + 1.0) - (A - 1.0) * cosw - twoSqrtAAlpha;
                break;
            }
        }

        const double invA0 = 1.0 / a0;
        b0_ = static_cast<float>(b0 * invA0);
        b1_ = static_cast<float>(b1 * invA0);
        b2_ = static_cast<float>(b2 * invA0);
        a1_ = static_cast<float>(a1 * invA0);
        a2_ = static_cast<float>(a2 * invA0);
    }

    float process(float x) noexcept
    {
        const float in = sanitize(x);
        const float y = b0_ * in + z1_;
        z1_ = b1_ * in - a1_ * y + z2_;
        z2_ = b2_ * in - a2_ * y;
        if (!std::isfinite(z1_) || !std::isfinite(z2_))
        {
            z1_ = 0.0f;
            z2_ = 0.0f;
            return 0.0f;
        }
        return y;
    }

private:
    float b0_ = 1.0f, b1_ = 0.0f, b2_ = 0.0f;
    float a1_ = 0.0f, a2_ = 0.0f;
    float z1_ = 0.0f, z2_ = 0.0f;
};

class HermiteDelayLine
{
public:
    void prepare(int maxSamples)
    {
        size_ = juce::jmax(16, maxSamples);
        buffer_.assign(static_cast<size_t>(size_), 0.0f);
        writePos_ = 0;
    }

    void reset() noexcept
    {
        std::fill(buffer_.begin(), buffer_.end(), 0.0f);
        writePos_ = 0;
    }

    int size() const noexcept { return size_; }

    void write(float sample) noexcept
    {
        if (buffer_.empty())
            return;
        buffer_[static_cast<size_t>(writePos_)] = sanitize(sample);
        if (++writePos_ >= size_)
            writePos_ = 0;
    }

    float read(float delaySamples) const noexcept
    {
        if (buffer_.empty())
            return 0.0f;

        const float clampedDelay = juce::jlimit(1.0f, static_cast<float>(size_ - 3), delaySamples);
        float readPos = static_cast<float>(writePos_) - clampedDelay;
        while (readPos < 0.0f)
            readPos += static_cast<float>(size_);

        const int i1 = static_cast<int>(readPos) % size_;
        const float frac = readPos - std::floor(readPos);

        const int i0 = (i1 - 1 + size_) % size_;
        const int i2 = (i1 + 1) % size_;
        const int i3 = (i1 + 2) % size_;

        const float y0 = buffer_[static_cast<size_t>(i0)];
        const float y1 = buffer_[static_cast<size_t>(i1)];
        const float y2 = buffer_[static_cast<size_t>(i2)];
        const float y3 = buffer_[static_cast<size_t>(i3)];

        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return sanitize(((c3 * frac + c2) * frac + c1) * frac + c0);
    }

    float readAtOffset(int intOffset) const noexcept
    {
        if (buffer_.empty())
            return 0.0f;
        int pos = writePos_ - juce::jlimit(1, size_ - 1, intOffset);
        while (pos < 0) pos += size_;
        return buffer_[static_cast<size_t>(pos % size_)];
    }

private:
    std::vector<float> buffer_;
    int size_ = 0;
    int writePos_ = 0;
};

/**
 * Stereo 2-head Hann-windowed rotating delay-line pitch shifter.
 * Tuned for vocals (45ms grain window), zero clicks, allocation-free after prepare().
 */
class DualGrainPitchShifter
{
public:
    void prepare(double sampleRate)
    {
        sampleRate_ = juce::jmax(8000.0, sampleRate);
        grainSize_ = static_cast<float>(sampleRate_ * 0.045);
        const int bufSize = static_cast<int>(grainSize_ * 3.0f) + 64;
        delayL_.prepare(bufSize);
        delayR_.prepare(bufSize);
        reset();
    }

    void reset() noexcept
    {
        delayL_.reset();
        delayR_.reset();
        phase_ = 0.0f;
    }

    void process(float inL, float inR, float semitones, float& outL, float& outR) noexcept
    {
        delayL_.write(inL);
        delayR_.write(inR);

        const float st = juce::jlimit(-24.0f, 24.0f, semitones);
        const float ratio = std::pow(2.0f, st / 12.0f);
        const float speed = (1.0f - ratio) / juce::jmax(16.0f, grainSize_);

        phase_ += speed;
        while (phase_ >= 1.0f) phase_ -= 1.0f;
        while (phase_ < 0.0f)  phase_ += 1.0f;

        const float phase2 = (phase_ + 0.5f >= 1.0f) ? (phase_ - 0.5f) : (phase_ + 0.5f);

        const float w1 = 0.5f - 0.5f * std::cos(static_cast<float>(kTwoPi) * phase_);
        const float w2 = 0.5f - 0.5f * std::cos(static_cast<float>(kTwoPi) * phase2);

        const float d1 = 4.0f + phase_ * grainSize_;
        const float d2 = 4.0f + phase2 * grainSize_;

        outL = sanitize(delayL_.read(d1) * w1 + delayL_.read(d2) * w2);
        outR = sanitize(delayR_.read(d1) * w1 + delayR_.read(d2) * w2);
    }

private:
    double sampleRate_ = 44100.0;
    float grainSize_ = 1984.0f;
    float phase_ = 0.0f;
    HermiteDelayLine delayL_, delayR_;
};

/**
 * Self-contained stereo Schroeder/Moorer reverb with damping, HPF, size/decay, and freeze support.
 * Completely allocation-free after prepare().
 */
class StereoReverb
{
public:
    void prepare(double sampleRate)
    {
        sampleRate_ = juce::jmax(8000.0, sampleRate);
        const double srScale = sampleRate_ / 44100.0;

        static constexpr int kCombBaseL[4] = { 1557, 1617, 1491, 1422 };
        static constexpr int kCombBaseR[4] = { 1580, 1640, 1514, 1445 };
        static constexpr int kAllpBaseL[2] = { 225, 556 };
        static constexpr int kAllpBaseR[2] = { 248, 579 };

        for (int i = 0; i < 4; ++i)
        {
            combL_[i].prepare(static_cast<int>(kCombBaseL[i] * srScale * 1.4) + 16,
                              static_cast<int>(kCombBaseL[i] * srScale));
            combR_[i].prepare(static_cast<int>(kCombBaseR[i] * srScale * 1.4) + 16,
                              static_cast<int>(kCombBaseR[i] * srScale));
        }
        for (int i = 0; i < 2; ++i)
        {
            allpL_[i].prepare(static_cast<int>(kAllpBaseL[i] * srScale) + 16,
                              static_cast<int>(kAllpBaseL[i] * srScale));
            allpR_[i].prepare(static_cast<int>(kAllpBaseR[i] * srScale) + 16,
                              static_cast<int>(kAllpBaseR[i] * srScale));
        }
        hpL_.setParams(SimpleBiquad::Type::HighPass, sampleRate_, 180.0f, 0.707f);
        hpR_.setParams(SimpleBiquad::Type::HighPass, sampleRate_, 180.0f, 0.707f);
        reset();
    }

    void reset() noexcept
    {
        for (int i = 0; i < 4; ++i)
        {
            combL_[i].reset();
            combR_[i].reset();
        }
        for (int i = 0; i < 2; ++i)
        {
            allpL_[i].reset();
            allpR_[i].reset();
        }
        hpL_.reset();
        hpR_.reset();
    }

    void process(float inL, float inR, float decay, float damping, float stereoWidth,
                 float& outL, float& outR, bool freeze = false) noexcept
    {
        const float fb = freeze ? 0.992f : juce::jlimit(0.15f, 0.96f, 0.35f + decay * 0.60f);
        const float damp = freeze ? 0.12f : juce::jlimit(0.05f, 0.85f, damping);
        const float inputGain = freeze ? 0.0f : 0.22f;

        const float mono = 0.5f * (sanitize(inL) + sanitize(inR)) * inputGain;

        float accL = 0.0f;
        float accR = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            accL += combL_[i].process(mono + (freeze ? 0.0f : sanitize(inL) * 0.06f), fb, damp);
            accR += combR_[i].process(mono + (freeze ? 0.0f : sanitize(inR) * 0.06f), fb, damp);
        }

        for (int i = 0; i < 2; ++i)
        {
            accL = allpL_[i].process(accL, 0.5f);
            accR = allpR_[i].process(accR, 0.5f);
        }

        accL = hpL_.process(accL);
        accR = hpR_.process(accR);

        const float mid = 0.5f * (accL + accR);
        const float side = 0.5f * (accL - accR) * juce::jlimit(0.0f, 1.5f, stereoWidth);
        outL = sanitize(mid + side);
        outR = sanitize(mid - side);
    }

private:
    struct Comb
    {
        std::vector<float> buf;
        int len = 1;
        int pos = 0;
        float lp = 0.0f;

        void prepare(int capacity, int delayLen)
        {
            buf.assign(static_cast<size_t>(juce::jmax(16, capacity)), 0.0f);
            len = juce::jlimit(8, static_cast<int>(buf.size()) - 1, delayLen);
            pos = 0;
            lp = 0.0f;
        }
        void reset() noexcept
        {
            std::fill(buf.begin(), buf.end(), 0.0f);
            pos = 0;
            lp = 0.0f;
        }
        float process(float in, float fb, float damp) noexcept
        {
            const float out = buf[static_cast<size_t>(pos)];
            lp = out * (1.0f - damp) + lp * damp;
            buf[static_cast<size_t>(pos)] = sanitize(in + lp * fb);
            if (++pos >= len) pos = 0;
            return out;
        }
    };

    struct Allpass
    {
        std::vector<float> buf;
        int len = 1;
        int pos = 0;

        void prepare(int capacity, int delayLen)
        {
            buf.assign(static_cast<size_t>(juce::jmax(16, capacity)), 0.0f);
            len = juce::jlimit(8, static_cast<int>(buf.size()) - 1, delayLen);
            pos = 0;
        }
        void reset() noexcept
        {
            std::fill(buf.begin(), buf.end(), 0.0f);
            pos = 0;
        }
        float process(float in, float g) noexcept
        {
            const float delayed = buf[static_cast<size_t>(pos)];
            const float y = -in * g + delayed;
            buf[static_cast<size_t>(pos)] = sanitize(in + y * g);
            if (++pos >= len) pos = 0;
            return y;
        }
    };

    double sampleRate_ = 44100.0;
    std::array<Comb, 4> combL_, combR_;
    std::array<Allpass, 2> allpL_, allpR_;
    SimpleBiquad hpL_, hpR_;
};

} // namespace effectiz::dsp
