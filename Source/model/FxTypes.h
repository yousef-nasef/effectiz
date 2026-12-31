#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace effectiz
{

enum class FxType : int
{
    Throw = 0,
    Reverse,
    Stutter,
    Tape,
    Demon,
    Doubler,
    Riser,
    Count
};

constexpr int kNumFxTypes = static_cast<int>(FxType::Count);
constexpr int kMaxRegions = 256;

inline const char* getFxName(FxType type) noexcept
{
    switch (type)
    {
        case FxType::Throw:   return "THROW";
        case FxType::Reverse: return "REVERSE";
        case FxType::Stutter: return "STUTTER";
        case FxType::Tape:    return "TAPE";
        case FxType::Demon:   return "DEMON";
        case FxType::Doubler: return "DOUBLER";
        case FxType::Riser:   return "RISER";
        default:              return "FX";
    }
}

inline const char* getFxParamId(FxType type) noexcept
{
    switch (type)
    {
        case FxType::Throw:   return "mix_throw";
        case FxType::Reverse: return "mix_reverse";
        case FxType::Stutter: return "mix_stutter";
        case FxType::Tape:    return "mix_tape";
        case FxType::Demon:   return "mix_demon";
        case FxType::Doubler: return "mix_doubler";
        case FxType::Riser:   return "mix_riser";
        default:              return "mix_throw";
    }
}

inline juce::Colour getFxColour(FxType type) noexcept
{
    switch (type)
    {
        case FxType::Throw:   return juce::Colour(0xFFF25430); // Red-Orange
        case FxType::Reverse: return juce::Colour(0xFF2EA8FF); // Sky Blue
        case FxType::Stutter: return juce::Colour(0xFFF5C428); // Golden Yellow
        case FxType::Tape:    return juce::Colour(0xFFE8549D); // Hot Pink
        case FxType::Demon:   return juce::Colour(0xFF8C52FF); // Electric Violet
        case FxType::Doubler: return juce::Colour(0xFF5A6BFF); // Indigo Blue
        case FxType::Riser:   return juce::Colour(0xFF1CD69D); // Emerald Mint
        default:              return juce::Colour(0xFFFFFFFF);
    }
}

inline float getFxDefaultMix(FxType type) noexcept
{
    switch (type)
    {
        case FxType::Throw:   return 1.00f;
        case FxType::Reverse: return 0.80f;
        case FxType::Stutter: return 1.00f;
        case FxType::Tape:    return 1.00f;
        case FxType::Demon:   return 1.00f;
        case FxType::Doubler: return 0.50f;
        case FxType::Riser:   return 0.85f;
        default:              return 1.00f;
    }
}

enum class EnvelopeShape : int
{
    Smooth = 0,
    Sharp,
    RampUp,
    RampDown,
    Bell,
    Count
};

inline const char* getEnvelopeShapeName(EnvelopeShape shape) noexcept
{
    switch (shape)
    {
        case EnvelopeShape::Smooth:   return "Smooth";
        case EnvelopeShape::Sharp:    return "Sharp";
        case EnvelopeShape::RampUp:   return "Ramp Up";
        case EnvelopeShape::RampDown: return "Ramp Down";
        case EnvelopeShape::Bell:     return "Bell";
        default:                      return "Smooth";
    }
}

enum class CanvasTool : int
{
    Draw = 0,
    Select,
    Erase,
    Hand
};

enum class AudioSourceMode : int
{
    LiveCapture = 0,
    ImportedFile
};

struct FxRegion
{
    uint32_t id = 0;
    FxType type = FxType::Throw;
    double startBeat = 0.0;
    double endBeat = 1.0;
    int presetIndex = 0;
    int throwTimeIdx = 1;    // 0: 1/8, 1: 1/8., 2: 1/4, 3: 1/2
    int throwStyleIdx = 0;   // 0: TAPE, 1: ANLG, 2: DIGI, 3: PHONE, 4: SPACE, 5: DARK
    float mixOverride = -1.0f; // < 0 means use global module Mix knob
    EnvelopeShape shape = EnvelopeShape::Smooth;

    double lengthBeats() const noexcept { return juce::jmax(0.0, endBeat - startBeat); }

    bool containsBeat(double beat) const noexcept
    {
        return beat >= startBeat && beat < endBeat;
    }

    juce::XmlElement* toXml() const
    {
        auto* xml = new juce::XmlElement("Region");
        xml->setAttribute("id", static_cast<int>(id));
        xml->setAttribute("type", static_cast<int>(type));
        xml->setAttribute("startBeat", startBeat);
        xml->setAttribute("endBeat", endBeat);
        xml->setAttribute("presetIndex", presetIndex);
        xml->setAttribute("throwTimeIdx", throwTimeIdx);
        xml->setAttribute("throwStyleIdx", throwStyleIdx);
        xml->setAttribute("mixOverride", static_cast<double>(mixOverride));
        xml->setAttribute("shape", static_cast<int>(shape));
        return xml;
    }

    static FxRegion fromXml(const juce::XmlElement& xml)
    {
        FxRegion r;
        r.id = static_cast<uint32_t>(xml.getIntAttribute("id", 0));
        const int typeIdx = juce::jlimit(0, kNumFxTypes - 1, xml.getIntAttribute("type", 0));
        r.type = static_cast<FxType>(typeIdx);
        r.startBeat = juce::jmax(0.0, xml.getDoubleAttribute("startBeat", 0.0));
        r.endBeat = juce::jmax(r.startBeat + 0.0625, xml.getDoubleAttribute("endBeat", r.startBeat + 1.0));
        r.presetIndex = juce::jmax(0, xml.getIntAttribute("presetIndex", 0));
        r.throwTimeIdx = juce::jlimit(0, 3, xml.getIntAttribute("throwTimeIdx", 1));
        r.throwStyleIdx = juce::jlimit(0, 5, xml.getIntAttribute("throwStyleIdx", 0));
        r.mixOverride = static_cast<float>(xml.getDoubleAttribute("mixOverride", -1.0));
        const int shapeIdx = juce::jlimit(0, static_cast<int>(EnvelopeShape::Count) - 1,
                                          xml.getIntAttribute("shape", 0));
        r.shape = static_cast<EnvelopeShape>(shapeIdx);
        return r;
    }
};

struct RegionSnapshot
{
    std::array<FxRegion, kMaxRegions> regions{};
    int count = 0;
    uint32_t version = 0;

    void clear() noexcept
    {
        count = 0;
    }

    bool add(const FxRegion& r) noexcept
    {
        if (count >= kMaxRegions)
            return false;
        regions[static_cast<size_t>(count++)] = r;
        return true;
    }
};

/**
 * Lock-free triple-buffered snapshot queue (single producer UI -> single consumer Audio).
 * Guarantees zero allocations and zero mutex locks on the audio thread.
 */
class RegionSnapshotBuffer
{
public:
    RegionSnapshotBuffer() noexcept
    {
        for (auto& s : buffers_)
            s.clear();
    }

    void publish(const RegionSnapshot& snapshot) noexcept
    {
        auto& dst = buffers_[static_cast<size_t>(writeIdx_)];
        dst = snapshot;
        dst.version = ++versionCounter_;

        const int prevShared = sharedIdx_.exchange(writeIdx_ | kDirtyFlag, std::memory_order_acq_rel);
        writeIdx_ = prevShared & kIndexMask;
    }

    const RegionSnapshot& acquireLatest() noexcept
    {
        const int cur = sharedIdx_.load(std::memory_order_acquire);
        if ((cur & kDirtyFlag) != 0)
        {
            const int prevShared = sharedIdx_.exchange(readIdx_, std::memory_order_acq_rel);
            readIdx_ = prevShared & kIndexMask;
        }
        return buffers_[static_cast<size_t>(readIdx_)];
    }

    uint32_t getLatestVersion() const noexcept
    {
        return versionCounter_;
    }

private:
    static constexpr int kIndexMask = 0x03;
    static constexpr int kDirtyFlag = 0x04;

    std::array<RegionSnapshot, 3> buffers_{};
    int writeIdx_ = 0;
    int readIdx_ = 1;
    std::atomic<int> sharedIdx_{ 2 };
    std::atomic<uint32_t> versionCounter_{ 0 };
};

} // namespace effectiz
