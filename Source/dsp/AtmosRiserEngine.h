#pragma once

#include "../model/TimelineAudioStore.h"
#include "DspUtils.h"
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace effectiz::dsp
{

struct AtmosRiserSettings
{
    int lengthIdx = 2;            // 0: 1/4, 1: 1/2, 2: 1, 3: 2, 4: 4 bars
    bool fxEnabled = true;        // true = FX, false = RAW
    bool phoneEnabled = false;
    float phoneMix = 0.85f;
    float phoneDrive = 0.45f;
    bool chorusEnabled = false;
    float chorusMix = 0.70f;
    float chorusDepth = 0.60f;
    bool tremoloEnabled = false;
    float tremoloMix = 1.00f;
    int tremoloTimingIdx = 2;     // 0: 1/2, 1: 1/4, 2: 1/8, 3: 1/8T, 4: 1/16, 5: 1/32
};

struct AtmosRiserPreset
{
    const char* name;
    AtmosRiserSettings settings;
};

inline double getAtmosRiserBars(int lengthIdx) noexcept
{
    static constexpr double kBars[5] = { 0.25, 0.5, 1.0, 2.0, 4.0 };
    return kBars[juce::jlimit(0, 4, lengthIdx)];
}

inline const char* getAtmosRiserLengthLabel(int lengthIdx) noexcept
{
    static constexpr const char* kLabels[5] = { "1/4 BAR", "1/2 BAR", "1 BAR", "2 BARS", "4 BARS" };
    return kLabels[juce::jlimit(0, 4, lengthIdx)];
}

inline const char* getAtmosRiserFileTag(int lengthIdx) noexcept
{
    static constexpr const char* kTags[5] = { "1_4Bar", "1_2Bar", "1Bar", "2Bars", "4Bars" };
    return kTags[juce::jlimit(0, 4, lengthIdx)];
}

inline double getTremoloTimingBeats(int timingIdx) noexcept
{
    static constexpr double kBeats[6] = { 2.0, 1.0, 0.5, 1.0 / 3.0, 0.25, 0.125 };
    return kBeats[juce::jlimit(0, 5, timingIdx)];
}

inline const char* getTremoloTimingLabel(int timingIdx) noexcept
{
    static constexpr const char* kLabels[6] = { "1/2", "1/4", "1/8", "1/8T", "1/16", "1/32" };
    return kLabels[juce::jlimit(0, 5, timingIdx)];
}

inline const std::array<AtmosRiserPreset, 10>& getAtmosRiserPresets() noexcept
{
    static const std::array<AtmosRiserPreset, 10> kPresets = {{
        { "Default",           { 2, true,  false, 0.85f, 0.45f, false, 0.70f, 0.60f, false, 1.00f, 2 } },
        { "Quick 1/4 Lift",    { 0, true,  false, 0.85f, 0.45f, false, 0.65f, 0.50f, false, 1.00f, 2 } },
        { "Half Bar Classic",  { 1, true,  false, 0.85f, 0.45f, false, 0.70f, 0.60f, false, 1.00f, 2 } },
        { "1 Bar Epic Rise",   { 2, true,  false, 0.85f, 0.45f, true,  0.65f, 0.60f, false, 1.00f, 2 } },
        { "2 Bar Anthem",      { 3, true,  false, 0.85f, 0.45f, true,  0.80f, 0.75f, false, 1.00f, 2 } },
        { "Tremolo 1/8 Pulse", { 1, true,  false, 0.85f, 0.45f, false, 0.70f, 0.60f, true,  1.00f, 2 } },
        { "Tremolo 1/16 Build",{ 2, true,  false, 0.85f, 0.45f, true,  0.55f, 0.65f, true,  0.95f, 4 } },
        { "Telephone Swell",   { 2, true,  true,  0.92f, 0.58f, false, 0.70f, 0.60f, false, 1.00f, 2 } },
        { "Wide Chorus Wash",  { 3, true,  false, 0.85f, 0.45f, true,  0.92f, 0.85f, false, 1.00f, 2 } },
        { "Full FX Tension",   { 2, true,  true,  0.70f, 0.50f, true,  0.75f, 0.75f, true,  0.90f, 2 } }
    }};
    return kPresets;
}

/**
 * Dedicated AtmosRiser engine replicating the instant vocal reverse-reverb riser workflow:
 *  - Auto-captures a short vocal phrase live from the DAW (or grabs from Timeline / file drop)
 *  - Synthesizes a tempo-synced stereo reverse-reverb riser (1/4, 1/2, 1, 2, or 4 bars)
 *  - Applies switchable RAW / FX chain: PHONE, CHORUS, and tempo-synced TREMOLO (1/2..1/32)
 *  - Lock-free double-buffered audition playback (LISTEN / LOOP)
 *  - Clean 24-bit WAV export for one-drag drop into FL Studio Playlist
 */
class AtmosRiserEngine
{
public:
    static constexpr int kNumWaveformBars = 160;
    static constexpr float kCaptureThreshold = 0.008f; // ~ -42 dBFS
    static constexpr double kMaxCaptureSeconds = 2.5;
    static constexpr double kTargetSnippetSeconds = 0.90;

    AtmosRiserEngine() = default;

    void prepare(double sampleRate)
    {
        sampleRate_ = juce::jmax(8000.0, sampleRate);
        captureCap_ = static_cast<int>(sampleRate_ * kMaxCaptureSeconds);
        targetCaptureLen_ = static_cast<int>(sampleRate_ * kTargetSnippetSeconds);
        captureL_.assign(static_cast<size_t>(captureCap_), 0.0f);
        captureR_.assign(static_cast<size_t>(captureCap_), 0.0f);
        waveformPeaks_.fill(0.0f);

        // Pre-allocate audition double-buffer (up to 4 bars @ 60 BPM = 16s; cap safely at 16s)
        maxRiserSamples_ = static_cast<int>(sampleRate_ * 16.0);
        for (int i = 0; i < 2; ++i)
        {
            playBufL_[i].assign(static_cast<size_t>(maxRiserSamples_), 0.0f);
            playBufR_[i].assign(static_cast<size_t>(maxRiserSamples_), 0.0f);
            playBufLen_[i] = 0;
        }
        activePlayBuf_.store(0, std::memory_order_release);
        playPos_ = 0;
        armed_.store(true, std::memory_order_release);
        capturing_.store(false, std::memory_order_release);
        capturedLen_.store(0, std::memory_order_release);
    }

    double getSampleRate() const noexcept { return sampleRate_; }
    bool hasSourceAudio() const noexcept { return hasSource_.load(std::memory_order_acquire); }
    bool hasRenderedRiser() const noexcept { return hasRiser_.load(std::memory_order_acquire); }
    bool isCaptureArmed() const noexcept { return armed_.load(std::memory_order_acquire); }
    bool isCapturing() const noexcept { return capturing_.load(std::memory_order_acquire); }
    bool needsRebuild() const noexcept { return needsRebuild_.load(std::memory_order_acquire); }
    void requestRebuild() noexcept { needsRebuild_.store(true, std::memory_order_release); }

    bool isListening() const noexcept { return listening_.load(std::memory_order_acquire); }
    void setListening(bool listen) noexcept
    {
        if (listen && !listening_.load(std::memory_order_acquire))
            playPos_ = 0;
        listening_.store(listen, std::memory_order_release);
    }

    bool isLooping() const noexcept { return looping_.load(std::memory_order_acquire); }
    void setLooping(bool loop) noexcept { looping_.store(loop, std::memory_order_release); }

    float getPlayheadFraction() const noexcept { return playheadFrac_.load(std::memory_order_acquire); }
    uint32_t getRenderVersion() const noexcept { return renderVersion_.load(std::memory_order_acquire); }

    AtmosRiserSettings getSettings() const noexcept
    {
        const juce::SpinLock::ScopedLockType lock(settingsLock_);
        return settings_;
    }

    void setSettings(const AtmosRiserSettings& s, bool triggerRebuild = true) noexcept
    {
        {
            const juce::SpinLock::ScopedLockType lock(settingsLock_);
            settings_ = s;
            settings_.lengthIdx = juce::jlimit(0, 4, settings_.lengthIdx);
            settings_.tremoloTimingIdx = juce::jlimit(0, 5, settings_.tremoloTimingIdx);
            settings_.phoneMix = juce::jlimit(0.0f, 1.0f, settings_.phoneMix);
            settings_.phoneDrive = juce::jlimit(0.0f, 1.0f, settings_.phoneDrive);
            settings_.chorusMix = juce::jlimit(0.0f, 1.0f, settings_.chorusMix);
            settings_.chorusDepth = juce::jlimit(0.0f, 1.0f, settings_.chorusDepth);
            settings_.tremoloMix = juce::jlimit(0.0f, 1.0f, settings_.tremoloMix);
        }
        if (triggerRebuild)
            needsRebuild_.store(true, std::memory_order_release);
    }

    void resetCapture() noexcept
    {
        listening_.store(false, std::memory_order_release);
        playheadFrac_.store(0.0f, std::memory_order_release);
        capturing_.store(false, std::memory_order_release);
        capturedLen_.store(0, std::memory_order_release);
        hasSource_.store(false, std::memory_order_release);
        hasRiser_.store(false, std::memory_order_release);
        armed_.store(true, std::memory_order_release);
        needsRebuild_.store(false, std::memory_order_release);

        {
            const juce::SpinLock::ScopedLockType lock(dataLock_);
            sourceL_.clear();
            sourceR_.clear();
            rawL_.clear();
            rawR_.clear();
            fxL_.clear();
            fxR_.clear();
            waveformPeaks_.fill(0.0f);
            sourceLabel_.clear();
        }
        playBufLen_[0] = 0;
        playBufLen_[1] = 0;
        renderVersion_.fetch_add(1, std::memory_order_release);
    }

    juce::String getSourceLabel() const
    {
        const juce::SpinLock::ScopedLockType lock(dataLock_);
        return sourceLabel_;
    }

    std::array<float, kNumWaveformBars> getWaveformPeaks() const
    {
        const juce::SpinLock::ScopedLockType lock(dataLock_);
        return waveformPeaks_;
    }

    /**
     * Real-time safe incoming vocal monitor for automatic live capture.
     */
    void feedLiveAudio(const juce::AudioBuffer<float>& buffer, int numSamples) noexcept
    {
        if (!armed_.load(std::memory_order_acquire) || captureCap_ <= 0 || numSamples <= 0)
            return;

        const int numCh = buffer.getNumChannels();
        if (numCh <= 0)
            return;

        const float* inL = buffer.getReadPointer(0);
        const float* inR = numCh > 1 ? buffer.getReadPointer(1) : inL;

        bool activeCap = capturing_.load(std::memory_order_relaxed);
        int writePos = capturedLen_.load(std::memory_order_relaxed);

        for (int i = 0; i < numSamples; ++i)
        {
            const float l = sanitize(inL[i]);
            const float r = sanitize(inR[i]);
            if (!activeCap)
            {
                if (std::abs(l) > kCaptureThreshold || std::abs(r) > kCaptureThreshold)
                {
                    activeCap = true;
                    writePos = 0;
                    capturing_.store(true, std::memory_order_release);
                }
                else
                {
                    continue;
                }
            }

            if (writePos < captureCap_ && writePos < targetCaptureLen_)
            {
                captureL_[static_cast<size_t>(writePos)] = l;
                captureR_[static_cast<size_t>(writePos)] = r;
                ++writePos;
            }
            else
            {
                capturedLen_.store(writePos, std::memory_order_release);
                capturing_.store(false, std::memory_order_release);
                armed_.store(false, std::memory_order_release);
                needsRebuild_.store(true, std::memory_order_release);
                return;
            }
        }

        capturedLen_.store(writePos, std::memory_order_relaxed);
    }

    /**
     * Real-time safe audition playback for LISTEN / LOOP (outputs into buffer).
     */
    void renderAuditionBlock(juce::AudioBuffer<float>& buffer, int numSamples, float gainLinear = 1.0f) noexcept
    {
        if (!listening_.load(std::memory_order_acquire))
            return;

        const int idx = activePlayBuf_.load(std::memory_order_acquire);
        const int len = playBufLen_[idx];
        if (len <= 0)
        {
            listening_.store(false, std::memory_order_release);
            playheadFrac_.store(0.0f, std::memory_order_release);
            return;
        }

        const bool loop = looping_.load(std::memory_order_acquire);
        const auto& bL = playBufL_[idx];
        const auto& bR = playBufR_[idx];
        float* outL = buffer.getWritePointer(0);
        float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;

        for (int i = 0; i < numSamples; ++i)
        {
            if (playPos_ >= len)
            {
                if (loop)
                    playPos_ = 0;
                else
                {
                    listening_.store(false, std::memory_order_release);
                    playPos_ = 0;
                    playheadFrac_.store(0.0f, std::memory_order_release);
                    return;
                }
            }

            const float sL = bL[static_cast<size_t>(playPos_)] * gainLinear;
            const float sR = bR[static_cast<size_t>(playPos_)] * gainLinear;
            outL[i] = softLimit(outL[i] + sL);
            if (outR)
                outR[i] = softLimit(outR[i] + sR);
            ++playPos_;
        }

        playheadFrac_.store(static_cast<float>(playPos_) / static_cast<float>(juce::jmax(1, len)),
                            std::memory_order_release);
    }

    /**
     * Pulls a clean vocal snippet directly from the main TimelineAudioStore.
     */
    bool setSourceFromStore(const TimelineAudioStore& store, double bpm, bool rebuildNow = true)
    {
        if (!store.hasAudio())
            return false;

        const double sr = store.getSampleRate();
        int64_t startSamp = juce::jmax<int64_t>(0, store.getSignalStartSample());
        const int64_t endSamp = juce::jmax(startSamp + 256, store.getSignalEndSample());
        const int snippetLen = static_cast<int>(juce::jmin<int64_t>(
            static_cast<int64_t>(sr * 1.1), endSamp - startSamp));
        if (snippetLen < 256)
            return false;

        std::vector<float> tmpL(static_cast<size_t>(snippetLen));
        std::vector<float> tmpR(static_cast<size_t>(snippetLen));
        store.readRange(startSamp, tmpL.data(), tmpR.data(), snippetLen);

        setSourceSamples(tmpL, tmpR, "Timeline Vocal");
        if (rebuildNow)
            rebuildRiser(bpm);
        return true;
    }

    /**
     * Directly loads a stereo snippet from memory (used by tests & live capture commit).
     */
    void setSourceSamples(const std::vector<float>& inL, const std::vector<float>& inR,
                          const juce::String& label = "Captured Vocal")
    {
        const int n = static_cast<int>(juce::jmin(inL.size(), inR.size()));
        if (n < 64)
            return;

        // Trim leading silence so the swell always catches real vocal energy
        int firstLoud = 0;
        for (int i = 0; i < n; ++i)
        {
            if (std::abs(inL[static_cast<size_t>(i)]) > 0.005f
                || std::abs(inR[static_cast<size_t>(i)]) > 0.005f)
            {
                firstLoud = i;
                break;
            }
        }
        const int keepLen = juce::jmin(static_cast<int>(sampleRate_ * 1.1), n - firstLoud);
        if (keepLen < 64)
            return;

        {
            const juce::SpinLock::ScopedLockType lock(dataLock_);
            sourceL_.assign(inL.begin() + firstLoud, inL.begin() + firstLoud + keepLen);
            sourceR_.assign(inR.begin() + firstLoud, inR.begin() + firstLoud + keepLen);
            sourceLabel_ = label;
        }
        armed_.store(false, std::memory_order_release);
        capturing_.store(false, std::memory_order_release);
        hasSource_.store(true, std::memory_order_release);
        needsRebuild_.store(true, std::memory_order_release);
    }

    /**
     * Loads any WAV/MP3/AIFF/FLAC/OGG file as the AtmosRiser source vocal.
     */
    bool loadSourceFile(const juce::File& file, double bpm, juce::String& errorOut)
    {
        if (!file.existsAsFile())
        {
            errorOut = "File does not exist.";
            return false;
        }
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
        if (!reader || reader->lengthInSamples <= 0 || reader->numChannels == 0)
        {
            errorOut = "Unsupported or empty audio file.";
            return false;
        }

        const int readLen = static_cast<int>(juce::jmin<int64_t>(
            reader->lengthInSamples, static_cast<int64_t>(reader->sampleRate * 2.5)));
        const int numCh = juce::jmin(2, static_cast<int>(reader->numChannels));
        juce::AudioBuffer<float> tmp(numCh, readLen);
        if (!reader->read(&tmp, 0, readLen, 0, true, numCh > 1))
        {
            errorOut = "Failed to decode audio.";
            return false;
        }

        const double ratio = reader->sampleRate / juce::jmax(8000.0, sampleRate_);
        const int outLen = juce::jmax(64, static_cast<int>(std::llround(readLen / juce::jmax(0.01, ratio))));
        std::vector<float> l(static_cast<size_t>(outLen)), r(static_cast<size_t>(outLen));
        const float* sL = tmp.getReadPointer(0);
        const float* sR = numCh > 1 ? tmp.getReadPointer(1) : sL;

        if (std::abs(ratio - 1.0) < 1.0e-4)
        {
            std::copy_n(sL, juce::jmin(outLen, readLen), l.data());
            std::copy_n(sR, juce::jmin(outLen, readLen), r.data());
        }
        else
        {
            juce::LagrangeInterpolator iL, iR;
            iL.process(ratio, sL, l.data(), outLen, readLen, 0);
            iR.process(ratio, sR, r.data(), outLen, readLen, 0);
        }

        setSourceSamples(l, r, file.getFileName());
        rebuildRiser(bpm);
        return true;
    }

    /**
     * Synthesizes the full tempo-synced reverse-reverb riser + FX chain off the audio thread.
     * Also commits any newly finished live capture snippet automatically.
     */
    bool rebuildRiser(double bpm)
    {
        // Commit finished live capture snippet if present
        const int capLen = capturedLen_.load(std::memory_order_acquire);
        if (!hasSource_.load(std::memory_order_acquire) && capLen >= 256 && !capturing_.load(std::memory_order_acquire))
        {
            std::vector<float> l(captureL_.begin(), captureL_.begin() + capLen);
            std::vector<float> r(captureR_.begin(), captureR_.begin() + capLen);
            setSourceSamples(l, r, "Live Vocal");
        }

        needsRebuild_.store(false, std::memory_order_release);

        std::vector<float> srcL, srcR;
        {
            const juce::SpinLock::ScopedLockType lock(dataLock_);
            srcL = sourceL_;
            srcR = sourceR_;
        }
        if (srcL.size() < 64)
            return false;

        const AtmosRiserSettings s = getSettings();
        const double safeBpm = juce::jmax(20.0, bpm);
        const double beats = getAtmosRiserBars(s.lengthIdx) * 4.0;
        const int targetLen = juce::jlimit(1024, maxRiserSamples_,
                                           static_cast<int>(std::llround(beats * (60.0 / safeBpm) * sampleRate_)));

        // Window a crisp syllable slice (up to 0.85s) from the source
        const int sliceLen = juce::jmin(static_cast<int>(srcL.size()),
                                        juce::jmin(targetLen, static_cast<int>(sampleRate_ * 0.85)));

        StereoReverb rev;
        rev.prepare(sampleRate_);
        SimpleBiquad hpL, hpR;
        hpL.setParams(SimpleBiquad::Type::HighPass, sampleRate_, 150.0f, 0.707f);
        hpR.setParams(SimpleBiquad::Type::HighPass, sampleRate_, 150.0f, 0.707f);

        // Scale reverb decay smoothly to bar length so long risers stay lush and full
        const float decay = juce::jlimit(0.84f, 0.965f, 0.84f + 0.03f * static_cast<float>(s.lengthIdx));

        std::vector<float> revWetL(static_cast<size_t>(targetLen), 0.0f);
        std::vector<float> revWetR(static_cast<size_t>(targetLen), 0.0f);

        for (int i = 0; i < targetLen; ++i)
        {
            float inL = 0.0f, inR = 0.0f;
            if (i < sliceLen)
            {
                const int rIdx = sliceLen - 1 - i;
                const float frac = static_cast<float>(i) / static_cast<float>(juce::jmax(1, sliceLen - 1));
                const float win = 0.5f - 0.5f * std::cos(static_cast<float>(kTwoPi) * frac);
                inL = srcL[static_cast<size_t>(rIdx)] * win;
                inR = srcR[static_cast<size_t>(rIdx)] * win;
            }
            float oL = 0.0f, oR = 0.0f;
            rev.process(inL, inR, decay, 0.28f, 1.0f, oL, oR, false);
            revWetL[static_cast<size_t>(i)] = hpL.process(oL + inL * 0.30f);
            revWetR[static_cast<size_t>(i)] = hpR.process(oR + inR * 0.30f);
        }

        // Reverse back so the wash swells into a massive peak at the right edge
        std::vector<float> rawL(static_cast<size_t>(targetLen), 0.0f);
        std::vector<float> rawR(static_cast<size_t>(targetLen), 0.0f);
        const int endFade = juce::jmin(192, targetLen / 16);
        float maxPeak = 1.0e-5f;

        for (int i = 0; i < targetLen; ++i)
        {
            const int srcIdx = targetLen - 1 - i;
            const float t = static_cast<float>(i) / static_cast<float>(juce::jmax(1, targetLen - 1));
            float env = 0.14f + 0.86f * std::pow(t, 1.35f);
            if (i < 192)
                env *= static_cast<float>(i) / 192.0f;
            if (i > targetLen - endFade)
                env *= static_cast<float>(targetLen - i) / static_cast<float>(endFade);

            const float l = sanitize(revWetL[static_cast<size_t>(srcIdx)] * env);
            const float r = sanitize(revWetR[static_cast<size_t>(srcIdx)] * env);
            rawL[static_cast<size_t>(i)] = l;
            rawR[static_cast<size_t>(i)] = r;
            maxPeak = juce::jmax(maxPeak, juce::jmax(std::abs(l), std::abs(r)));
        }

        const float normGain = juce::jmin(6.0f, 0.88f / maxPeak);
        for (int i = 0; i < targetLen; ++i)
        {
            rawL[static_cast<size_t>(i)] *= normGain;
            rawR[static_cast<size_t>(i)] *= normGain;
        }

        // Apply FX chain (PHONE -> CHORUS -> TREMOLO) into fxL/fxR
        std::vector<float> fxL = rawL;
        std::vector<float> fxR = rawR;

        if (s.phoneEnabled && s.phoneMix > 0.005f)
        {
            SimpleBiquad phHpL, phHpR, phLpL, phLpR;
            phHpL.setParams(SimpleBiquad::Type::HighPass, sampleRate_, 480.0f, 0.9f);
            phHpR.setParams(SimpleBiquad::Type::HighPass, sampleRate_, 480.0f, 0.9f);
            phLpL.setParams(SimpleBiquad::Type::LowPass, sampleRate_, 2650.0f, 0.9f);
            phLpR.setParams(SimpleBiquad::Type::LowPass, sampleRate_, 2650.0f, 0.9f);

            for (int i = 0; i < targetLen; ++i)
            {
                const float dryL = fxL[static_cast<size_t>(i)];
                const float dryR = fxR[static_cast<size_t>(i)];
                const float pL = softClipDrive(phLpL.process(phHpL.process(dryL)), s.phoneDrive) * 1.15f;
                const float pR = softClipDrive(phLpR.process(phHpR.process(dryR)), s.phoneDrive) * 1.15f;
                fxL[static_cast<size_t>(i)] = softLimit(dryL * (1.0f - s.phoneMix) + pL * s.phoneMix);
                fxR[static_cast<size_t>(i)] = softLimit(dryR * (1.0f - s.phoneMix) + pR * s.phoneMix);
            }
        }

        if (s.chorusEnabled && s.chorusMix > 0.005f)
        {
            HermiteDelayLine chL, chR;
            chL.prepare(static_cast<int>(sampleRate_ * 0.06) + 32);
            chR.prepare(static_cast<int>(sampleRate_ * 0.06) + 32);
            const float rateHz = 0.85f + s.chorusDepth * 0.95f;
            float lfo = 0.0f;

            for (int i = 0; i < targetLen; ++i)
            {
                const float dryL = fxL[static_cast<size_t>(i)];
                const float dryR = fxR[static_cast<size_t>(i)];
                chL.write(dryL);
                chR.write(dryR);

                lfo += static_cast<float>(kTwoPi * rateHz / sampleRate_);
                if (lfo >= static_cast<float>(kTwoPi)) lfo -= static_cast<float>(kTwoPi);
                const float modMs = std::sin(lfo) * (2.0f + s.chorusDepth * 4.5f);
                const float wL = chL.read(static_cast<float>((13.0f + modMs) * 0.001 * sampleRate_));
                const float wR = chR.read(static_cast<float>((19.0f - modMs) * 0.001 * sampleRate_));

                fxL[static_cast<size_t>(i)] = softLimit(dryL * (1.0f - s.chorusMix * 0.45f) + wL * s.chorusMix * 0.72f);
                fxR[static_cast<size_t>(i)] = softLimit(dryR * (1.0f - s.chorusMix * 0.45f) + wR * s.chorusMix * 0.72f);
            }
        }

        if (s.tremoloEnabled && s.tremoloMix > 0.005f)
        {
            const double pulseBeats = getTremoloTimingBeats(s.tremoloTimingIdx);
            const double pulseSec = pulseBeats * (60.0 / safeBpm);
            const double rateHz = 1.0 / juce::jmax(0.02, pulseSec);

            for (int i = 0; i < targetLen; ++i)
            {
                const double tSec = static_cast<double>(i) / sampleRate_;
                const float lfo = 0.5f * (1.0f + static_cast<float>(std::cos(kTwoPi * rateHz * tSec)));
                const float gain = (1.0f - s.tremoloMix) + s.tremoloMix * (0.08f + 0.92f * lfo);
                fxL[static_cast<size_t>(i)] *= gain;
                fxR[static_cast<size_t>(i)] *= gain;
            }
        }

        // Compute visual waveform peak bars for the active mode
        const auto& visL = s.fxEnabled ? fxL : rawL;
        const auto& visR = s.fxEnabled ? fxR : rawR;
        std::array<float, kNumWaveformBars> peaks{};
        for (int b = 0; b < kNumWaveformBars; ++b)
        {
            const int i0 = (b * targetLen) / kNumWaveformBars;
            const int i1 = juce::jmax(i0 + 1, ((b + 1) * targetLen) / kNumWaveformBars);
            float pk = 0.0f;
            for (int i = i0; i < i1 && i < targetLen; ++i)
                pk = juce::jmax(pk, juce::jmax(std::abs(visL[static_cast<size_t>(i)]),
                                               std::abs(visR[static_cast<size_t>(i)])));
            peaks[static_cast<size_t>(b)] = juce::jlimit(0.0f, 1.0f, pk);
        }

        // Swap into inactive double-buffer slot for lock-free audition playback
        const int nextSlot = 1 - activePlayBuf_.load(std::memory_order_acquire);
        std::copy_n(visL.data(), targetLen, playBufL_[nextSlot].data());
        std::copy_n(visR.data(), targetLen, playBufR_[nextSlot].data());
        playBufLen_[nextSlot] = targetLen;
        activePlayBuf_.store(nextSlot, std::memory_order_release);

        {
            const juce::SpinLock::ScopedLockType lock(dataLock_);
            rawL_ = std::move(rawL);
            rawR_ = std::move(rawR);
            fxL_ = std::move(fxL);
            fxR_ = std::move(fxR);
            waveformPeaks_ = peaks;
        }

        hasRiser_.store(true, std::memory_order_release);
        renderVersion_.fetch_add(1, std::memory_order_release);
        return true;
    }

    juce::String buildSuggestedFilename(double bpm) const
    {
        const auto s = getSettings();
        juce::String name = "EffectizRiser_";
        name += s.fxEnabled ? "FX" : "RAW";
        if (s.fxEnabled)
        {
            if (s.phoneEnabled)   name += "_Phone";
            if (s.chorusEnabled)  name += "_Chorus";
            if (s.tremoloEnabled) name += "_Tremolo";
        }
        name += "_" + juce::String(getAtmosRiserFileTag(s.lengthIdx));
        name += "_" + juce::String(juce::roundToInt(bpm)) + "bpm.wav";
        return name;
    }

    bool exportRiserWav(const juce::File& outFile, double bpm, juce::String& errorOut)
    {
        if (!hasRiser_.load(std::memory_order_acquire))
            rebuildRiser(bpm);

        std::vector<float> outL, outR;
        {
            const juce::SpinLock::ScopedLockType lock(dataLock_);
            const auto s = getSettings();
            outL = s.fxEnabled ? fxL_ : rawL_;
            outR = s.fxEnabled ? fxR_ : rawR_;
        }
        if (outL.empty())
        {
            errorOut = "No riser audio captured yet. Play vocal in DAW or drop a file.";
            return false;
        }

        juce::WavAudioFormat wav;
        if (outFile.existsAsFile())
            outFile.deleteFile();
        std::unique_ptr<juce::FileOutputStream> stream(outFile.createOutputStream());
        if (!stream || !stream->openedOk())
        {
            errorOut = "Failed to create WAV file.";
            return false;
        }

        std::unique_ptr<juce::AudioFormatWriter> writer(
            wav.createWriterFor(stream.get(), sampleRate_, 2, 24, {}, 0));
        if (!writer)
        {
            errorOut = "Failed to initialize WAV writer.";
            return false;
        }
        stream.release();

        const int len = static_cast<int>(juce::jmin(outL.size(), outR.size()));
        juce::AudioBuffer<float> buf(2, len);
        buf.copyFrom(0, 0, outL.data(), len);
        buf.copyFrom(1, 0, outR.data(), len);
        writer->writeFromAudioSampleBuffer(buf, 0, len);
        writer.reset();

        return outFile.existsAsFile() && outFile.getSize() > 44;
    }

private:
    double sampleRate_ = 44100.0;
    int captureCap_ = 0;
    int targetCaptureLen_ = 0;
    std::vector<float> captureL_, captureR_;

    int maxRiserSamples_ = 0;
    std::array<std::vector<float>, 2> playBufL_, playBufR_;
    std::array<int, 2> playBufLen_{ 0, 0 };
    std::atomic<int> activePlayBuf_{ 0 };
    int playPos_ = 0;

    mutable juce::SpinLock settingsLock_;
    AtmosRiserSettings settings_{};

    mutable juce::SpinLock dataLock_;
    std::vector<float> sourceL_, sourceR_;
    std::vector<float> rawL_, rawR_;
    std::vector<float> fxL_, fxR_;
    std::array<float, kNumWaveformBars> waveformPeaks_{};
    juce::String sourceLabel_;

    std::atomic<bool> armed_{ true };
    std::atomic<bool> capturing_{ false };
    std::atomic<int> capturedLen_{ 0 };
    std::atomic<bool> hasSource_{ false };
    std::atomic<bool> hasRiser_{ false };
    std::atomic<bool> needsRebuild_{ false };
    std::atomic<bool> listening_{ false };
    std::atomic<bool> looping_{ true };
    std::atomic<float> playheadFrac_{ 0.0f };
    std::atomic<uint32_t> renderVersion_{ 0 };
};

} // namespace effectiz::dsp
