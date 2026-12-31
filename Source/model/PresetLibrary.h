#pragma once

#include "FxTypes.h"
#include <array>
#include <string>
#include <vector>

namespace effectiz
{

struct ThrowParams
{
    float feedback = 0.45f;
    float lowCutHz = 280.0f;
    float highCutHz = 5200.0f;
    float drive = 0.15f;
    float reverbSend = 0.18f;
    float pingPong = 0.5f;
    float modulation = 0.08f;
    float beatMultOverride = 0.0f; // > 0 overrides matrix time
};

struct ReverseParams
{
    float lengthBeats = 1.0f;     // Pre-swell length hint
    float decay = 0.65f;          // Reverb decay before reversal
    float brightness = 0.60f;     // Tone control
    float damping = 0.40f;        // HF damping
    float shimmer = 0.0f;         // Slight upward pitch shimmer
    float stereoWidth = 0.85f;
};

struct StutterParams
{
    float divisionBeats = 0.5f;   // 1/8 = 0.5 beats, 1/16 = 0.25 beats
    float gate = 0.90f;           // 0.1..1.0 slice duty cycle
    float pingPong = 0.0f;        // 0..1 alternating stereo pan
    float bitCrush = 0.0f;        // 0..1 retro Nintendo crush
    float reverbSend = 0.0f;      // 0..1 Hall wash
    bool accelerate = false;      // 1/8 -> 1/16 -> 1/32 ramp
    float pitchStep = 0.0f;       // optional semitone lift per repeat
};

struct TapeParams
{
    int mode = 0;                 // 0: Stop, 1: Spin-up, 2: Half-time, 3: Wobble
    float durationBeats = 1.0f;   // Stop / spin-up duration
    float curve = 1.6f;           // Deceleration curve exponent
    float lowPassHz = 1800.0f;    // Tone darkening at low speed
    float flutter = 0.12f;        // Analog pitch wobble
    float saturation = 0.20f;     // Subtle tape warmth
};

struct DemonParams
{
    float semitones = -12.0f;     // Pitch shift down
    float formantLowGainDb = 5.0f;
    float drive = 0.35f;          // Grit / warmth
    float stereoWidth = 0.70f;
    float reverbSend = 0.25f;
    float dryBlend = 0.22f;       // Subtle dry anchor for intelligibility
    bool buildDown = false;       // Sweep 0 -> semitones across region
};

struct DoublerParams
{
    float delayLeftMs = 13.0f;
    float delayRightMs = 21.0f;
    float detuneCents = 11.0f;
    float modDepth = 0.35f;
    float modRateHz = 0.85f;
    float highPassHz = 160.0f;
    float octaveUpMix = 0.0f;     // +12 st air blend
    float toneLowPassHz = 12000.0f;
};

struct RiserParams
{
    float pitchStartSt = 0.0f;
    float pitchEndSt = 12.0f;
    float filterStartHz = 360.0f;
    float filterEndHz = 12000.0f;
    float resonance = 1.4f;
    float reverbDecay = 0.92f;
    float freezeAmount = 0.85f;
    float stereoSpread = 0.95f;
    bool gateBuild = false;
    bool dropImpact = false;
    float reverseLayer = 0.45f;
    float tremoloMix = 0.0f;
    int tremoloTimingIdx = 2; // 0: 1/2, 1: 1/4, 2: 1/8, 3: 1/8T, 4: 1/16, 5: 1/32
    float phoneMix = 0.0f;
    float chorusMix = 0.0f;
};

struct PresetEntry
{
    juce::String name;
    juce::String category;
    FxType fxType = FxType::Throw;
    bool isFavorite = false;
    bool isUserPreset = false;

    ThrowParams throwP{};
    ReverseParams reverseP{};
    StutterParams stutterP{};
    TapeParams tapeP{};
    DemonParams demonP{};
    DoublerParams doublerP{};
    RiserParams riserP{};
};

inline double getThrowMatrixBeats(int timeIdx) noexcept
{
    switch (juce::jlimit(0, 3, timeIdx))
    {
        case 0: return 0.50;   // 1/8
        case 1: return 0.75;   // 1/8.
        case 2: return 1.00;   // 1/4
        case 3: return 2.00;   // 1/2
        default: return 0.75;
    }
}

inline const char* getThrowTimeLabel(int timeIdx) noexcept
{
    static constexpr const char* kLabels[4] = { "1/8", "1/8.", "1/4", "1/2" };
    return kLabels[juce::jlimit(0, 3, timeIdx)];
}

inline const char* getThrowStyleLabel(int styleIdx) noexcept
{
    static constexpr const char* kLabels[6] = { "TAPE", "ANLG", "DIGI", "PHONE", "SPACE", "DARK" };
    return kLabels[juce::jlimit(0, 5, styleIdx)];
}

inline ThrowParams makeThrowStyleParams(int styleIdx) noexcept
{
    ThrowParams p;
    switch (juce::jlimit(0, 5, styleIdx))
    {
        case 0: // TAPE (EchoBoy Studio Tape)
            p.feedback = 0.54f; p.lowCutHz = 280.0f; p.highCutHz = 3400.0f;
            p.drive = 0.34f; p.reverbSend = 0.14f; p.pingPong = 0.40f; p.modulation = 0.18f;
            break;
        case 1: // ANLG (Memory Man BBD Analog)
            p.feedback = 0.50f; p.lowCutHz = 220.0f; p.highCutHz = 2600.0f;
            p.drive = 0.42f; p.reverbSend = 0.10f; p.pingPong = 0.30f; p.modulation = 0.24f;
            break;
        case 2: // DIGI (Crisp Studio Ping-Pong)
            p.feedback = 0.46f; p.lowCutHz = 160.0f; p.highCutHz = 9500.0f;
            p.drive = 0.06f; p.reverbSend = 0.06f; p.pingPong = 1.00f; p.modulation = 0.04f;
            break;
        case 3: // PHONE (Telephone Radio Echo)
            p.feedback = 0.52f; p.lowCutHz = 560.0f; p.highCutHz = 2400.0f;
            p.drive = 0.52f; p.reverbSend = 0.12f; p.pingPong = 0.35f; p.modulation = 0.08f;
            break;
        case 4: // SPACE (RE-201 Space Echo)
            p.feedback = 0.62f; p.lowCutHz = 240.0f; p.highCutHz = 5800.0f;
            p.drive = 0.22f; p.reverbSend = 0.66f; p.pingPong = 0.90f; p.modulation = 0.28f;
            break;
        case 5: // DARK (Dark Velvet Tape)
            p.feedback = 0.58f; p.lowCutHz = 180.0f; p.highCutHz = 1650.0f;
            p.drive = 0.28f; p.reverbSend = 0.36f; p.pingPong = 0.65f; p.modulation = 0.20f;
            break;
        default: break;
    }
    return p;
}

class PresetLibrary
{
public:
    PresetLibrary()
    {
        populateFactoryPresets();
    }

    const std::vector<PresetEntry>& getPresets(FxType type) const noexcept
    {
        return presets_[static_cast<size_t>(juce::jlimit(0, kNumFxTypes - 1, static_cast<int>(type)))];
    }

    std::vector<PresetEntry>& getMutablePresets(FxType type) noexcept
    {
        return presets_[static_cast<size_t>(juce::jlimit(0, kNumFxTypes - 1, static_cast<int>(type)))];
    }

    const PresetEntry& getPresetOrDefault(FxType type, int index) const noexcept
    {
        const auto& list = getPresets(type);
        if (list.empty())
            return fallback_;
        return list[static_cast<size_t>(juce::jlimit(0, static_cast<int>(list.size()) - 1, index))];
    }

    std::vector<juce::String> getCategories(FxType type) const
    {
        switch (type)
        {
            case FxType::Throw:   return { "CLASSIC", "SLAP", "VERB", "SPECIAL", "FAVS" };
            case FxType::Reverse: return { "SHORT", "LONG", "COLOUR", "FAVS" };
            case FxType::Stutter: return { "ALL", "RHYTHM", "FX", "FAVS" };
            case FxType::Tape:    return { "ALL", "STOP", "HALF", "FAVS" };
            case FxType::Demon:   return { "ALL", "FAVS" };
            case FxType::Doubler: return { "ALL", "FAVS" };
            case FxType::Riser:   return { "ALL", "SWELL", "BUILD", "FX", "FAVS" };
            default:              return { "ALL", "FAVS" };
        }
    }

    void toggleFavorite(FxType type, int index)
    {
        auto& list = getMutablePresets(type);
        if (index >= 0 && index < static_cast<int>(list.size()))
            list[static_cast<size_t>(index)].isFavorite = !list[static_cast<size_t>(index)].isFavorite;
    }

    int addUserPreset(FxType type, int sourcePresetIndex, const juce::String& name)
    {
        auto& list = getMutablePresets(type);
        PresetEntry entry = getPresetOrDefault(type, sourcePresetIndex);
        entry.name = name.trim().isNotEmpty() ? name.trim() : (juce::String("User ") + juce::String(list.size() + 1));
        entry.isUserPreset = true;
        entry.isFavorite = true;
        if (type == FxType::Throw && entry.category == "CLASSIC")
            entry.category = "SPECIAL";
        list.push_back(entry);
        return static_cast<int>(list.size()) - 1;
    }

    std::unique_ptr<juce::XmlElement> toXml() const
    {
        auto root = std::make_unique<juce::XmlElement>("PresetLibrary");
        for (int t = 0; t < kNumFxTypes; ++t)
        {
            const auto& list = presets_[static_cast<size_t>(t)];
            for (int i = 0; i < static_cast<int>(list.size()); ++i)
            {
                const auto& p = list[static_cast<size_t>(i)];
                if (p.isFavorite || p.isUserPreset)
                {
                    auto* el = root->createNewChildElement("Entry");
                    el->setAttribute("type", t);
                    el->setAttribute("index", i);
                    el->setAttribute("name", p.name);
                    el->setAttribute("category", p.category);
                    el->setAttribute("fav", p.isFavorite);
                    el->setAttribute("user", p.isUserPreset);
                }
            }
        }
        return root;
    }

    void fromXml(const juce::XmlElement& root)
    {
        for (auto* el : root.getChildIterator())
        {
            if (!el->hasTagName("Entry"))
                continue;
            const int t = juce::jlimit(0, kNumFxTypes - 1, el->getIntAttribute("type", 0));
            const auto fx = static_cast<FxType>(t);
            auto& list = getMutablePresets(fx);
            const bool isUser = el->getBoolAttribute("user", false);
            const bool isFav = el->getBoolAttribute("fav", false);
            const int idx = el->getIntAttribute("index", -1);
            const auto name = el->getStringAttribute("name");

            if (isUser)
            {
                bool exists = false;
                for (auto& existing : list)
                {
                    if (existing.isUserPreset && existing.name == name)
                    {
                        existing.isFavorite = isFav;
                        exists = true;
                        break;
                    }
                }
                if (!exists)
                {
                    PresetEntry copy = getPresetOrDefault(fx, 0);
                    copy.name = name;
                    copy.category = el->getStringAttribute("category", copy.category);
                    copy.isUserPreset = true;
                    copy.isFavorite = isFav;
                    list.push_back(copy);
                }
            }
            else if (idx >= 0 && idx < static_cast<int>(list.size()))
            {
                list[static_cast<size_t>(idx)].isFavorite = isFav;
            }
        }
    }

private:
    void addThrow(const char* name, const char* cat, ThrowParams p)
    {
        PresetEntry e;
        e.name = name; e.category = cat; e.fxType = FxType::Throw; e.throwP = p;
        presets_[static_cast<size_t>(FxType::Throw)].push_back(e);
    }

    void addReverse(const char* name, const char* cat, ReverseParams p)
    {
        PresetEntry e;
        e.name = name; e.category = cat; e.fxType = FxType::Reverse; e.reverseP = p;
        presets_[static_cast<size_t>(FxType::Reverse)].push_back(e);
    }

    void addStutter(const char* name, const char* cat, StutterParams p)
    {
        PresetEntry e;
        e.name = name; e.category = cat; e.fxType = FxType::Stutter; e.stutterP = p;
        presets_[static_cast<size_t>(FxType::Stutter)].push_back(e);
    }

    void addTape(const char* name, const char* cat, TapeParams p)
    {
        PresetEntry e;
        e.name = name; e.category = cat; e.fxType = FxType::Tape; e.tapeP = p;
        presets_[static_cast<size_t>(FxType::Tape)].push_back(e);
    }

    void addDemon(const char* name, const char* cat, DemonParams p)
    {
        PresetEntry e;
        e.name = name; e.category = cat; e.fxType = FxType::Demon; e.demonP = p;
        presets_[static_cast<size_t>(FxType::Demon)].push_back(e);
    }

    void addDoubler(const char* name, const char* cat, DoublerParams p)
    {
        PresetEntry e;
        e.name = name; e.category = cat; e.fxType = FxType::Doubler; e.doublerP = p;
        presets_[static_cast<size_t>(FxType::Doubler)].push_back(e);
    }

    void addRiser(const char* name, const char* cat, RiserParams p)
    {
        PresetEntry e;
        e.name = name; e.category = cat; e.fxType = FxType::Riser; e.riserP = p;
        presets_[static_cast<size_t>(FxType::Riser)].push_back(e);
    }

    void populateFactoryPresets()
    {
        // THROW (20 non-matrix presets + interactive 4x6 CLASSIC matrix = 44 options!)
        addThrow("Tight Slap",     "SLAP",    { 0.22f, 280.0f, 5200.0f, 0.16f, 0.08f, 0.35f, 0.05f, 0.125f });
        addThrow("Wide Slap",      "SLAP",    { 0.30f, 220.0f, 6400.0f, 0.14f, 0.14f, 0.90f, 0.12f, 0.25f });
        addThrow("Vintage Slap",   "SLAP",    { 0.28f, 340.0f, 2900.0f, 0.38f, 0.16f, 0.20f, 0.20f, 0.1875f });
        addThrow("Dirty Slap",     "SLAP",    { 0.35f, 520.0f, 2400.0f, 0.55f, 0.10f, 0.45f, 0.15f, 0.25f });
        addThrow("Crisp 1/16",     "SLAP",    { 0.18f, 320.0f, 8800.0f, 0.06f, 0.06f, 0.55f, 0.04f, 0.25f });
        addThrow("Phone Slap",     "SLAP",    { 0.32f, 620.0f, 2300.0f, 0.50f, 0.12f, 0.35f, 0.08f, 0.25f });

        addThrow("Hall Throw",     "VERB",    { 0.52f, 260.0f, 5800.0f, 0.12f, 0.78f, 0.65f, 0.16f, 1.00f });
        addThrow("Plate Throw",    "VERB",    { 0.46f, 340.0f, 7600.0f, 0.12f, 0.68f, 0.75f, 0.12f, 0.75f });
        addThrow("Shimmer Throw",  "VERB",    { 0.58f, 300.0f, 8800.0f, 0.08f, 0.85f, 0.85f, 0.28f, 1.00f });
        addThrow("Cathedral",      "VERB",    { 0.68f, 200.0f, 4200.0f, 0.10f, 0.92f, 0.80f, 0.24f, 2.00f });
        addThrow("Dark Cave",      "VERB",    { 0.62f, 180.0f, 2200.0f, 0.22f, 0.88f, 0.72f, 0.20f, 1.50f });
        addThrow("Airy Cloud",     "VERB",    { 0.54f, 420.0f, 9800.0f, 0.06f, 0.90f, 0.95f, 0.30f, 1.00f });

        addThrow("Ping Pong 1/8",  "SPECIAL", { 0.54f, 240.0f, 5600.0f, 0.18f, 0.18f, 1.00f, 0.10f, 0.50f });
        addThrow("Ping Pong 1/4",  "SPECIAL", { 0.56f, 240.0f, 5200.0f, 0.20f, 0.26f, 1.00f, 0.12f, 1.00f });
        addThrow("Dotted Space",   "SPECIAL", { 0.60f, 220.0f, 5800.0f, 0.16f, 0.58f, 0.92f, 0.26f, 0.75f });
        addThrow("Reverse Echo",   "SPECIAL", { 0.55f, 320.0f, 4000.0f, 0.22f, 0.48f, 0.75f, 0.28f, 1.50f });
        addThrow("Dub Wash",       "SPECIAL", { 0.76f, 300.0f, 2100.0f, 0.44f, 0.45f, 0.82f, 0.34f, 1.00f });
        addThrow("Triplet Bounce", "SPECIAL", { 0.52f, 280.0f, 5800.0f, 0.16f, 0.24f, 0.95f, 0.10f, 1.0f / 3.0f });
        addThrow("Cassette Tail",  "SPECIAL", { 0.64f, 360.0f, 3000.0f, 0.40f, 0.32f, 0.60f, 0.38f, 0.75f });
        addThrow("Mega Tail 1/2",  "SPECIAL", { 0.72f, 220.0f, 4600.0f, 0.16f, 0.64f, 0.88f, 0.20f, 2.00f });

        // REVERSE (14 presets)
        addReverse("Starting Point",  "SHORT",  { 1.0f, 0.62f, 0.58f, 0.42f, 0.00f, 0.82f });
        addReverse("Quick Flutter",   "SHORT",  { 0.5f, 0.44f, 0.72f, 0.35f, 0.05f, 0.78f });
        addReverse("Quick Rush",      "SHORT",  { 0.75f,0.52f, 0.80f, 0.28f, 0.00f, 0.90f });
        addReverse("Snappy Pull",     "SHORT",  { 0.5f, 0.38f, 0.68f, 0.40f, 0.00f, 0.70f });
        addReverse("Tight Ghost",     "SHORT",  { 0.75f,0.56f, 0.50f, 0.48f, 0.00f, 0.85f });
        addReverse("Half Bar Smooth", "LONG",   { 2.0f, 0.78f, 0.50f, 0.52f, 0.00f, 0.88f });
        addReverse("Half Bar Bright", "LONG",   { 2.0f, 0.76f, 0.88f, 0.20f, 0.10f, 0.95f });
        addReverse("One Bar Smooth",  "LONG",   { 4.0f, 0.88f, 0.48f, 0.56f, 0.00f, 0.92f });
        addReverse("Two Bar Epic",    "LONG",   { 8.0f, 0.94f, 0.62f, 0.40f, 0.12f, 1.00f });
        addReverse("One Bar Bright",  "COLOUR", { 4.0f, 0.86f, 0.92f, 0.18f, 0.18f, 1.00f });
        addReverse("Dark Swell",      "COLOUR", { 2.0f, 0.84f, 0.28f, 0.75f, 0.00f, 0.85f });
        addReverse("Shimmer Pull",    "COLOUR", { 2.0f, 0.82f, 0.95f, 0.14f, 0.32f, 1.00f });
        addReverse("Dreamy Mist",     "COLOUR", { 4.0f, 0.90f, 0.60f, 0.38f, 0.15f, 1.00f });
        addReverse("Haunted Bloom",   "COLOUR", { 3.0f, 0.88f, 0.34f, 0.68f, 0.08f, 0.96f });

        // STUTTER (14 presets)
        addStutter("1/8",           "RHYTHM", { 0.50f,     0.92f, 0.00f, 0.00f, 0.00f, false, 0.0f });
        addStutter("1/16",          "RHYTHM", { 0.25f,     0.88f, 0.00f, 0.00f, 0.00f, false, 0.0f });
        addStutter("1/32 Roll",     "RHYTHM", { 0.125f,    0.86f, 0.00f, 0.00f, 0.00f, false, 0.0f });
        addStutter("1/4 Chop",      "RHYTHM", { 1.00f,     0.90f, 0.00f, 0.00f, 0.00f, false, 0.0f });
        addStutter("Dry Stutter",   "RHYTHM", { 0.50f,     0.62f, 0.00f, 0.00f, 0.00f, false, 0.0f });
        addStutter("Triplets",      "RHYTHM", { 1.0f/3.0f, 0.85f, 0.15f, 0.00f, 0.00f, false, 0.0f });
        addStutter("Trap Gate",     "RHYTHM", { 0.25f,     0.48f, 0.00f, 0.00f, 0.00f, false, 0.0f });
        addStutter("Ping Pong",     "FX",     { 0.25f,     0.85f, 1.00f, 0.00f, 0.08f, false, 0.0f });
        addStutter("Ping Pong 1/8", "FX",     { 0.50f,     0.88f, 1.00f, 0.00f, 0.14f, false, 0.0f });
        addStutter("Nintendo",      "FX",     { 0.25f,     0.78f, 0.25f, 0.78f, 0.00f, false, 0.0f });
        addStutter("8-Bit Glitch",  "FX",     { 0.125f,    0.70f, 0.65f, 0.92f, 0.05f, false, 0.0f });
        addStutter("Hall",          "FX",     { 0.50f,     0.82f, 0.45f, 0.00f, 0.62f, false, 0.0f });
        addStutter("Accelerate",    "FX",     { 0.50f,     0.88f, 0.35f, 0.00f, 0.12f, true,  0.0f });
        addStutter("Riser Roll",    "FX",     { 0.50f,     0.84f, 0.55f, 0.00f, 0.52f, true,  0.0f });

        // TAPE (14 presets)
        addTape("Stop 1/4",        "STOP", { 0, 1.0f, 1.55f, 1400.0f, 0.08f, 0.18f });
        addTape("Stop 1/2",        "STOP", { 0, 2.0f, 1.85f, 1100.0f, 0.10f, 0.22f });
        addTape("Stop 1 Bar",      "STOP", { 0, 4.0f, 2.10f,  950.0f, 0.12f, 0.25f });
        addTape("Hard Brake",      "STOP", { 0, 0.5f, 2.60f,  680.0f, 0.06f, 0.28f });
        addTape("Slow Brake",      "STOP", { 0, 3.0f, 2.40f,  720.0f, 0.16f, 0.30f });
        addTape("Vinyl Power Off", "STOP", { 0, 2.0f, 1.25f, 1200.0f, 0.14f, 0.26f });
        addTape("Spin-up 1/4",     "STOP", { 1, 1.0f, 1.65f, 1600.0f, 0.10f, 0.20f });
        addTape("Spin-up 1/2",     "STOP", { 1, 2.0f, 1.90f, 1800.0f, 0.12f, 0.22f });
        addTape("Half 1 Bar",      "HALF", { 2, 4.0f, 1.00f, 3400.0f, 0.10f, 0.18f });
        addTape("Half 2 Bars",     "HALF", { 2, 8.0f, 1.00f, 2900.0f, 0.14f, 0.22f });
        addTape("Dark Half-Time",  "HALF", { 2, 4.0f, 1.00f, 1650.0f, 0.16f, 0.30f });
        addTape("Cassette Wobble", "HALF", { 3, 2.0f, 1.00f, 2600.0f, 0.55f, 0.36f });
        addTape("VHS Drift",       "HALF", { 3, 4.0f, 1.00f, 1950.0f, 0.78f, 0.44f });
        addTape("Lo-Fi Flutter",   "HALF", { 3, 2.0f, 1.00f, 3600.0f, 0.42f, 0.25f });

        // DEMON (12 presets)
        addDemon("Full",           "ALL", { -12.0f, 5.5f, 0.38f, 0.72f, 0.22f, 0.20f, false });
        addDemon("Light",          "ALL", {  -5.0f, 3.0f, 0.16f, 0.55f, 0.12f, 0.42f, false });
        addDemon("Abyss",          "ALL", { -17.0f, 7.0f, 0.52f, 0.92f, 0.72f, 0.10f, false });
        addDemon("Build",          "ALL", { -12.0f, 5.0f, 0.34f, 0.80f, 0.32f, 0.24f, true  });
        addDemon("Whisper Growl",  "ALL", {  -9.0f, 4.5f, 0.65f, 0.65f, 0.28f, 0.15f, false });
        addDemon("Sub Choir",      "ALL", { -12.0f, 6.0f, 0.24f, 1.00f, 0.64f, 0.35f, false });
        addDemon("Monster 2 Oct",  "ALL", { -24.0f, 8.0f, 0.58f, 0.90f, 0.40f, 0.08f, false });
        addDemon("Dark Adlib",     "ALL", {  -7.0f, 4.0f, 0.30f, 0.75f, 0.36f, 0.30f, false });
        addDemon("Slow Drop",      "ALL", { -15.0f, 6.0f, 0.40f, 0.85f, 0.48f, 0.18f, true  });
        addDemon("Grit Bass",      "ALL", { -12.0f, 7.5f, 0.72f, 0.45f, 0.10f, 0.18f, false });
        addDemon("Ghost Octave",   "ALL", { -12.0f, 3.5f, 0.12f, 0.95f, 0.78f, 0.28f, false });
        addDemon("Warm Double Low","ALL", {  -4.0f, 3.8f, 0.20f, 0.68f, 0.18f, 0.48f, false });

        // DOUBLER (12 presets)
        addDoubler("Wide",         "ALL", { 14.0f, 23.0f, 11.0f, 0.38f, 0.80f, 160.0f, 0.00f, 12500.0f });
        addDoubler("Tight",        "ALL", {  7.0f, 11.5f,  6.5f, 0.20f, 0.65f, 190.0f, 0.00f, 13000.0f });
        addDoubler("Lush",         "ALL", { 18.0f, 29.0f, 15.0f, 0.62f, 1.10f, 140.0f, 0.00f, 10500.0f });
        addDoubler("Octave",       "ALL", { 13.0f, 21.0f,  9.5f, 0.32f, 0.75f, 220.0f, 0.42f, 14000.0f });
        addDoubler("Haas",         "ALL", {  2.5f, 19.0f,  3.5f, 0.12f, 0.40f, 180.0f, 0.00f, 11500.0f });
        addDoubler("Lo-Fi Double", "ALL", { 15.0f, 26.0f, 17.5f, 0.70f, 1.45f, 360.0f, 0.00f,  3400.0f });
        addDoubler("Pop Stack",    "ALL", { 10.0f, 16.0f,  8.0f, 0.30f, 0.90f, 180.0f, 0.12f, 13500.0f });
        addDoubler("Hyper Wide",   "ALL", { 22.0f, 35.0f, 13.0f, 0.55f, 0.70f, 150.0f, 0.08f, 12000.0f });
        addDoubler("Shimmer Air",  "ALL", { 12.0f, 20.0f, 10.0f, 0.42f, 0.85f, 280.0f, 0.65f, 15000.0f });
        addDoubler("Chorus Thick", "ALL", { 16.0f, 25.0f, 19.0f, 0.80f, 1.25f, 160.0f, 0.00f, 10000.0f });
        addDoubler("Subtle Glue",  "ALL", {  6.0f,  9.5f,  4.0f, 0.16f, 0.55f, 200.0f, 0.00f, 12000.0f });
        addDoubler("Vintage Tape", "ALL", { 17.0f, 27.0f, 14.0f, 0.68f, 1.35f, 300.0f, 0.00f,  5200.0f });

        // RISER (12 Vocal Riser presets — SWELL, BUILD, FX)
        addRiser("Classic Swell",   "SWELL", { 0.0f,  7.0f, 380.0f, 11000.0f, 1.2f, 0.92f, 0.85f, 0.95f, false, false, 0.55f, 0.00f, 2, 0.00f, 0.00f });
        addRiser("Reverse Lift",    "SWELL", { 0.0f,  5.0f, 360.0f, 12000.0f, 1.1f, 0.94f, 0.82f, 1.00f, false, false, 0.85f, 0.00f, 2, 0.00f, 0.00f });
        addRiser("Freeze Tension",  "SWELL", { 0.0f,  0.0f, 450.0f, 13000.0f, 1.5f, 0.96f, 0.95f, 1.00f, false, false, 0.45f, 0.00f, 2, 0.00f, 0.00f });
        addRiser("Velvet Bloom",    "SWELL", { 0.0f,  3.0f, 300.0f,  8500.0f, 1.0f, 0.95f, 0.88f, 1.00f, false, false, 0.65f, 0.00f, 2, 0.00f, 0.55f });
        addRiser("Pitch Climb",     "BUILD", { 0.0f, 12.0f, 420.0f, 13500.0f, 1.4f, 0.93f, 0.88f, 0.95f, false, false, 0.50f, 0.00f, 2, 0.00f, 0.00f });
        addRiser("Octave Soar",     "BUILD", { 0.0f, 12.0f, 500.0f, 15000.0f, 1.6f, 0.95f, 0.90f, 1.00f, false, false, 0.60f, 0.00f, 2, 0.00f, 0.40f });
        addRiser("Gate Build",      "BUILD", { 0.0f, 12.0f, 420.0f, 12500.0f, 1.4f, 0.91f, 0.85f, 0.92f, true,  false, 0.40f, 0.00f, 2, 0.00f, 0.00f });
        addRiser("Drop Impact",     "BUILD", { 0.0f, 12.0f, 360.0f, 14500.0f, 1.5f, 0.94f, 0.90f, 1.00f, false, true,  0.60f, 0.00f, 2, 0.00f, 0.00f });
        addRiser("Tremolo 1/8",     "FX",    { 0.0f,  0.0f, 400.0f, 12000.0f, 1.2f, 0.93f, 0.85f, 0.95f, false, false, 0.70f, 1.00f, 2, 0.00f, 0.00f });
        addRiser("Tremolo 1/16",    "FX",    { 0.0f,  7.0f, 420.0f, 13000.0f, 1.3f, 0.92f, 0.85f, 0.95f, false, false, 0.65f, 0.95f, 4, 0.00f, 0.00f });
        addRiser("Telephone Swell", "FX",    { 0.0f,  5.0f, 500.0f,  6000.0f, 1.6f, 0.92f, 0.80f, 0.85f, false, false, 0.60f, 0.00f, 2, 0.90f, 0.00f });
        addRiser("Atmos Full FX",   "FX",    { 0.0f,  7.0f, 420.0f, 12000.0f, 1.4f, 0.94f, 0.88f, 1.00f, false, false, 0.75f, 0.90f, 2, 0.65f, 0.70f });
    }

    std::array<std::vector<PresetEntry>, kNumFxTypes> presets_{};
    PresetEntry fallback_{};
};

} // namespace effectiz
