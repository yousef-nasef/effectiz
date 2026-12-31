#pragma once

#include "FxTypes.h"
#include <atomic>
#include <cmath>
#include <vector>

namespace effectiz
{

/**
 * Pre-allocated stereo timeline buffer supporting BOTH:
 *  - Live DAW timeline capture (lock-free, allocation-free on audio thread)
 *  - Drag-and-drop WAV/MP3/AIFF/FLAC/OGG file import (resampled on message thread)
 * Also maintains a fast min/max peak summary cache for 60 FPS waveform rendering.
 */
class TimelineAudioStore
{
public:
    static constexpr double kMaxDurationSeconds = 240.0;
    static constexpr int kPeakBlockSize = 256;

    struct PeakPair
    {
        float minVal = 0.0f;
        float maxVal = 0.0f;
    };

    TimelineAudioStore() = default;

    void prepare(double sampleRate)
    {
        const double sr = (sampleRate > 8000.0 && sampleRate <= 384000.0) ? sampleRate : 44100.0;
        const int64_t newCapacity = static_cast<int64_t>(std::ceil(sr * kMaxDurationSeconds));

        if (std::abs(sr - sampleRate_) > 1.0 || capacitySamples_ < newCapacity)
        {
            sampleRate_ = sr;
            capacitySamples_ = newCapacity;
            audio_.setSize(2, static_cast<int>(capacitySamples_), false, true, false);
            audio_.clear();

            const int numPeaks = static_cast<int>((capacitySamples_ + kPeakBlockSize - 1) / kPeakBlockSize);
            peaks_.assign(static_cast<size_t>(numPeaks), PeakPair{});
            capturedStartSample_.store(0, std::memory_order_release);
            capturedEndSample_.store(0, std::memory_order_release);
            signalStartSample_.store(-1, std::memory_order_release);
            signalEndSample_.store(0, std::memory_order_release);
            waveformVersion_.fetch_add(1, std::memory_order_release);
        }
    }

    double getSampleRate() const noexcept { return sampleRate_; }
    int64_t getCapacitySamples() const noexcept { return capacitySamples_; }

    int64_t getCapturedStartSample() const noexcept { return capturedStartSample_.load(std::memory_order_acquire); }
    int64_t getCapturedEndSample() const noexcept { return capturedEndSample_.load(std::memory_order_acquire); }
    int64_t getSignalStartSample() const noexcept { return signalStartSample_.load(std::memory_order_acquire); }
    int64_t getSignalEndSample() const noexcept { return signalEndSample_.load(std::memory_order_acquire); }

    bool hasAudio() const noexcept { return capturedEndSample_.load(std::memory_order_acquire) > 0; }

    double getSignalStartBeat(double bpm) const noexcept
    {
        const int64_t s = signalStartSample_.load(std::memory_order_acquire);
        if (s < 0 || sampleRate_ <= 0.0)
            return 0.0;
        return sampleToBeat(s, bpm);
    }

    double getSignalEndBeat(double bpm) const noexcept
    {
        const int64_t e = signalEndSample_.load(std::memory_order_acquire);
        if (e <= 0 || sampleRate_ <= 0.0)
            return getTotalDurationBeats(bpm);
        return sampleToBeat(e, bpm);
    }

    AudioSourceMode getMode() const noexcept
    {
        return static_cast<AudioSourceMode>(sourceMode_.load(std::memory_order_acquire));
    }

    void setMode(AudioSourceMode mode) noexcept
    {
        sourceMode_.store(static_cast<int>(mode), std::memory_order_release);
    }

    bool isAutoCaptureEnabled() const noexcept { return autoCapture_.load(std::memory_order_acquire); }
    void setAutoCaptureEnabled(bool enabled) noexcept { autoCapture_.store(enabled, std::memory_order_release); }

    juce::String getImportedFileName() const
    {
        const juce::SpinLock::ScopedLockType lock(metaLock_);
        return importedFileName_;
    }

    uint32_t getWaveformVersion() const noexcept
    {
        return waveformVersion_.load(std::memory_order_acquire);
    }

    double getTotalDurationBeats(double bpm) const noexcept
    {
        const double safeBpm = juce::jmax(20.0, bpm);
        const int64_t endSamp = capturedEndSample_.load(std::memory_order_acquire);
        if (endSamp <= 0 || sampleRate_ <= 0.0)
            return 16.0;
        return (static_cast<double>(endSamp) / sampleRate_) * (safeBpm / 60.0);
    }

    int64_t beatToSample(double beat, double bpm) const noexcept
    {
        const double safeBpm = juce::jmax(20.0, bpm);
        return static_cast<int64_t>(std::llround(beat * (60.0 / safeBpm) * sampleRate_));
    }

    double sampleToBeat(int64_t sample, double bpm) const noexcept
    {
        const double safeBpm = juce::jmax(20.0, bpm);
        if (sampleRate_ <= 0.0)
            return 0.0;
        return (static_cast<double>(sample) / sampleRate_) * (safeBpm / 60.0);
    }

    /**
     * Real-time safe write of incoming dry DAW audio into the timeline buffer.
     */
    void writeLiveBlock(int64_t startSample, const juce::AudioBuffer<float>& inBuffer, int numSamples) noexcept
    {
        if (capacitySamples_ <= 0 || numSamples <= 0 || startSample < 0)
            return;
        if (startSample >= capacitySamples_)
            return;

        const int writeCount = static_cast<int>(juce::jmin<int64_t>(numSamples, capacitySamples_ - startSample));
        const int numCh = inBuffer.getNumChannels();
        if (numCh <= 0)
            return;

        const float* srcL = inBuffer.getReadPointer(0);
        const float* srcR = numCh > 1 ? inBuffer.getReadPointer(1) : srcL;

        float* dstL = audio_.getWritePointer(0) + startSample;
        float* dstR = audio_.getWritePointer(1) + startSample;

        bool anySignal = false;
        for (int i = 0; i < writeCount; ++i)
        {
            const float l = std::isfinite(srcL[i]) ? srcL[i] : 0.0f;
            const float r = std::isfinite(srcR[i]) ? srcR[i] : 0.0f;
            dstL[i] = l;
            dstR[i] = r;
            if (std::abs(l) > 1.0e-5f || std::abs(r) > 1.0e-5f)
                anySignal = true;
        }

        // Update peak summary blocks overlapped by this write
        const int64_t endSample = startSample + writeCount;
        const int firstPeak = static_cast<int>(startSample / kPeakBlockSize);
        const int lastPeak = static_cast<int>((endSample - 1) / kPeakBlockSize);
        const int numPeaks = static_cast<int>(peaks_.size());

        const float* baseL = audio_.getReadPointer(0);
        const float* baseR = audio_.getReadPointer(1);
        for (int p = firstPeak; p <= lastPeak && p < numPeaks; ++p)
        {
            const int64_t bStart = static_cast<int64_t>(p) * kPeakBlockSize;
            const int64_t bEnd = juce::jmin(bStart + kPeakBlockSize, capacitySamples_);
            float mn = 0.0f;
            float mx = 0.0f;
            for (int64_t s = bStart; s < bEnd; ++s)
            {
                const float mono = 0.5f * (baseL[s] + baseR[s]);
                if (mono < mn) mn = mono;
                if (mono > mx) mx = mono;
            }
            peaks_[static_cast<size_t>(p)] = { mn, mx };
        }

        if (anySignal)
        {
            int64_t prevSigStart = signalStartSample_.load(std::memory_order_relaxed);
            while (prevSigStart < 0 || startSample < prevSigStart)
            {
                if (signalStartSample_.compare_exchange_weak(prevSigStart, startSample,
                                                             std::memory_order_release,
                                                             std::memory_order_relaxed))
                    break;
            }
            int64_t prevSigEnd = signalEndSample_.load(std::memory_order_relaxed);
            while (endSample > prevSigEnd)
            {
                if (signalEndSample_.compare_exchange_weak(prevSigEnd, endSample,
                                                           std::memory_order_release,
                                                           std::memory_order_relaxed))
                    break;
            }
        }

        if (anySignal || endSample > capturedEndSample_.load(std::memory_order_relaxed))
        {
            const int64_t prevEnd = capturedEndSample_.load(std::memory_order_relaxed);
            if (endSample > prevEnd)
                capturedEndSample_.store(endSample, std::memory_order_release);
            waveformVersion_.fetch_add(1, std::memory_order_release);
        }
    }

    /**
     * Real-time safe read from timeline buffer (fills out-of-range positions with zeros).
     */
    void readRange(int64_t startSample, float* outL, float* outR, int numSamples) const noexcept
    {
        if (numSamples <= 0)
            return;

        if (capacitySamples_ <= 0 || outL == nullptr || outR == nullptr)
        {
            if (outL) std::fill_n(outL, numSamples, 0.0f);
            if (outR) std::fill_n(outR, numSamples, 0.0f);
            return;
        }

        const float* srcL = audio_.getReadPointer(0);
        const float* srcR = audio_.getReadPointer(1);
        const int64_t validEnd = juce::jmin(capacitySamples_, capturedEndSample_.load(std::memory_order_acquire));

        for (int i = 0; i < numSamples; ++i)
        {
            const int64_t pos = startSample + i;
            if (pos >= 0 && pos < validEnd)
            {
                outL[i] = srcL[pos];
                outR[i] = srcR[pos];
            }
            else
            {
                outL[i] = 0.0f;
                outR[i] = 0.0f;
            }
        }
    }

    /**
     * Writes an arbitrary stereo buffer directly into the timeline (used by self-tests & offline tools).
     */
    void setAudioBuffer(const juce::AudioBuffer<float>& source, double sourceSampleRate, const juce::String& label = "Imported")
    {
        if (capacitySamples_ <= 0 || source.getNumSamples() <= 0 || source.getNumChannels() <= 0)
            return;

        audio_.clear();
        const double ratio = sourceSampleRate / juce::jmax(8000.0, sampleRate_);
        const int64_t targetSamples = juce::jmin<int64_t>(
            capacitySamples_,
            static_cast<int64_t>(std::llround(static_cast<double>(source.getNumSamples()) / juce::jmax(0.01, ratio))));

        if (std::abs(ratio - 1.0) < 1.0e-5)
        {
            const int copyCount = static_cast<int>(targetSamples);
            audio_.copyFrom(0, 0, source, 0, 0, copyCount);
            if (source.getNumChannels() > 1)
                audio_.copyFrom(1, 0, source, 1, 0, copyCount);
            else
                audio_.copyFrom(1, 0, source, 0, 0, copyCount);
        }
        else
        {
            juce::LagrangeInterpolator interpL, interpR;
            const int numSrc = source.getNumSamples();
            const float* inL = source.getReadPointer(0);
            const float* inR = source.getNumChannels() > 1 ? source.getReadPointer(1) : inL;
            const int outCount = static_cast<int>(targetSamples);
            interpL.process(ratio, inL, audio_.getWritePointer(0), outCount, numSrc, 0);
            interpR.process(ratio, inR, audio_.getWritePointer(1), outCount, numSrc, 0);
        }

        rebuildPeaks(targetSamples);
        capturedStartSample_.store(0, std::memory_order_release);
        capturedEndSample_.store(targetSamples, std::memory_order_release);
        signalStartSample_.store(0, std::memory_order_release);
        signalEndSample_.store(targetSamples, std::memory_order_release);
        setMode(AudioSourceMode::ImportedFile);
        {
            const juce::SpinLock::ScopedLockType lock(metaLock_);
            importedFileName_ = label;
        }
        waveformVersion_.fetch_add(1, std::memory_order_release);
    }

    /**
     * Loads WAV, MP3, AIFF, FLAC, or OGG from disk on message/worker thread.
     */
    bool loadAudioFile(const juce::File& file, juce::String& errorOut)
    {
        if (!file.existsAsFile())
        {
            errorOut = "File does not exist.";
            return false;
        }

        juce::AudioFormatManager formatManager;
        formatManager.registerBasicFormats();

        std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
        if (!reader)
        {
            errorOut = "Unsupported audio format: " + file.getFileExtension();
            return false;
        }

        if (reader->lengthInSamples <= 0 || reader->numChannels == 0)
        {
            errorOut = "Audio file is empty.";
            return false;
        }

        const int64_t maxSrcSamples = static_cast<int64_t>(std::ceil(reader->sampleRate * kMaxDurationSeconds));
        const int numToRead = static_cast<int>(juce::jmin<int64_t>(reader->lengthInSamples, maxSrcSamples));
        const int numCh = juce::jmin(2, static_cast<int>(reader->numChannels));

        juce::AudioBuffer<float> temp(numCh, numToRead);
        if (!reader->read(&temp, 0, numToRead, 0, true, numCh > 1))
        {
            errorOut = "Failed to decode audio samples.";
            return false;
        }

        setAudioBuffer(temp, reader->sampleRate, file.getFileName());
        return true;
    }

    void clearAudio()
    {
        audio_.clear();
        std::fill(peaks_.begin(), peaks_.end(), PeakPair{});
        capturedStartSample_.store(0, std::memory_order_release);
        capturedEndSample_.store(0, std::memory_order_release);
        signalStartSample_.store(-1, std::memory_order_release);
        signalEndSample_.store(0, std::memory_order_release);
        setMode(AudioSourceMode::LiveCapture);
        {
            const juce::SpinLock::ScopedLockType lock(metaLock_);
            importedFileName_.clear();
        }
        waveformVersion_.fetch_add(1, std::memory_order_release);
    }

    PeakPair getPeakForSampleRange(int64_t startSample, int64_t endSample) const noexcept
    {
        if (peaks_.empty() || endSample <= startSample)
            return {};

        const int64_t validEnd = capturedEndSample_.load(std::memory_order_acquire);
        if (validEnd <= 0 || startSample >= validEnd)
            return {};

        const int64_t clampedStart = juce::jmax<int64_t>(0, startSample);
        const int64_t clampedEnd = juce::jmin<int64_t>(validEnd, endSample);
        if (clampedEnd <= clampedStart)
            return {};

        const int numPeaks = static_cast<int>(peaks_.size());
        const int pStart = juce::jlimit(0, numPeaks - 1, static_cast<int>(clampedStart / kPeakBlockSize));
        const int pEnd = juce::jlimit(pStart, numPeaks - 1, static_cast<int>((clampedEnd - 1) / kPeakBlockSize));

        float mn = 0.0f;
        float mx = 0.0f;
        for (int p = pStart; p <= pEnd; ++p)
        {
            const auto pk = peaks_[static_cast<size_t>(p)];
            if (pk.minVal < mn) mn = pk.minVal;
            if (pk.maxVal > mx) mx = pk.maxVal;
        }
        return { mn, mx };
    }

private:
    void rebuildPeaks(int64_t validSamples) noexcept
    {
        std::fill(peaks_.begin(), peaks_.end(), PeakPair{});
        const float* baseL = audio_.getReadPointer(0);
        const float* baseR = audio_.getReadPointer(1);
        const int numPeaks = static_cast<int>(peaks_.size());

        for (int p = 0; p < numPeaks; ++p)
        {
            const int64_t bStart = static_cast<int64_t>(p) * kPeakBlockSize;
            if (bStart >= validSamples)
                break;
            const int64_t bEnd = juce::jmin(bStart + kPeakBlockSize, validSamples);
            float mn = 0.0f;
            float mx = 0.0f;
            for (int64_t s = bStart; s < bEnd; ++s)
            {
                const float mono = 0.5f * (baseL[s] + baseR[s]);
                if (mono < mn) mn = mono;
                if (mono > mx) mx = mono;
            }
            peaks_[static_cast<size_t>(p)] = { mn, mx };
        }
    }

    double sampleRate_ = 44100.0;
    int64_t capacitySamples_ = 0;
    juce::AudioBuffer<float> audio_;
    std::vector<PeakPair> peaks_;

    std::atomic<int64_t> capturedStartSample_{ 0 };
    std::atomic<int64_t> capturedEndSample_{ 0 };
    std::atomic<int64_t> signalStartSample_{ -1 };
    std::atomic<int64_t> signalEndSample_{ 0 };
    std::atomic<int> sourceMode_{ static_cast<int>(AudioSourceMode::LiveCapture) };
    std::atomic<bool> autoCapture_{ true };
    std::atomic<uint32_t> waveformVersion_{ 0 };

    mutable juce::SpinLock metaLock_;
    juce::String importedFileName_;
};

} // namespace effectiz
