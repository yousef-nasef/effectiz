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
    float filterEndHz = 7800.0f;
    float resonance = 1.8f;
    float reverbDecay = 0.92f;
    float freezeAmount = 0.85f;
    float stereoSpread = 0.95f;
    bool gateBuild = false;
    bool dropImpact = false;
    float reverseLayer = 0.35f;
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
        case 0: // TAPE
            p.feedback = 0.52f; p.lowCutHz = 260.0f; p.highCutHz = 3600.0f;
            p.drive = 0.30f; p.reverbSend = 0.16f; p.pingPong = 0.35f; p.modulation = 0.22f;
            break;
        case 1: // ANLG
            p.feedback = 0.48f; p.lowCutHz = 200.0f; p.highCutHz = 2800.0f;
            p.drive = 0.38f; p.reverbSend = 0.10f; p.pingPong = 0.25f; p.modulation = 0.14f;
            break;
        case 2: // DIGI
            p.feedback = 0.44f; p.lowCutHz = 120.0f; p.highCutHz = 11500.0f;
            p.drive = 0.04f; p.reverbSend = 0.05f; p.pingPong = 0.65f; p.modulation = 0.02f;
            break;
        case 3: // PHONE
            p.feedback = 0.50f; p.lowCutHz = 560.0f; p.highCutHz = 2500.0f;
            p.drive = 0.46f; p.reverbSend = 0.12f; p.pingPong = 0.20f; p.modulation = 0.08f;
            break;
        case 4: // SPACE
            p.feedback = 0.62f; p.lowCutHz = 240.0f; p.highCutHz = 6800.0f;
            p.drive = 0.10f; p.reverbSend = 0.68f; p.pingPong = 0.85f; p.modulation = 0.28f;
            break;
        case 5: // DARK
            p.feedback = 0.56f; p.lowCutHz = 160.0f; p.highCutHz = 1550.0f;
            p.drive = 0.22f; p.reverbSend = 0.42f; p.pingPong = 0.55f; p.modulation = 0.18f;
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
            case FxType::Riser:   return { "ALL", "SWELL", "BUILD", "FAVS" };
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
            const auto fx = static_cast<FxType>(t);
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
        // THROW (non-matrix categories; CLASSIC uses interactive 4x6 matrix directly)
        addThrow("Tight Slap",     "SLAP",    { 0.22f, 280.0f, 5200.0f, 0.14f, 0.08f, 0.35f, 0.05f, 0.25f });
        addThrow("Wide Slap",      "SLAP",    { 0.30f, 220.0f, 6800.0f, 0.12f, 0.14f, 0.90f, 0.12f, 0.33f });
        addThrow("Vintage Slap",   "SLAP",    { 0.28f, 340.0f, 2900.0f, 0.36f, 0.16f, 0.20f, 0.20f, 0.28f });
        addThrow("Dirty Slap",     "SLAP",    { 0.35f, 520.0f, 2400.0f, 0.55f, 0.10f, 0.45f, 0.15f, 0.25f });
        addThrow("Hall Throw",     "VERB",    { 0.52f, 260.0f, 6200.0f, 0.08f, 0.78f, 0.65f, 0.16f, 1.00f });
        addThrow("Plate Throw",    "VERB",    { 0.46f, 340.0f, 8200.0f, 0.10f, 0.68f, 0.75f, 0.12f, 0.75f });
        addThrow("Shimmer Throw",  "VERB",    { 0.58f, 300.0f, 9500.0f, 0.05f, 0.85f, 0.85f, 0.28f, 1.00f });
        addThrow("Cathedral",      "VERB",    { 0.68f, 200.0f, 4400.0f, 0.08f, 0.92f, 0.80f, 0.24f, 2.00f });
        addThrow("Ping Pong 1/8",  "SPECIAL", { 0.54f, 240.0f, 6000.0f, 0.14f, 0.18f, 1.00f, 0.10f, 0.50f });
        addThrow("Dotted Space",   "SPECIAL", { 0.60f, 220.0f, 6500.0f, 0.12f, 0.58f, 0.92f, 0.26f, 0.75f });
        addThrow("Reverse Echo",   "SPECIAL", { 0.55f, 320.0f, 4200.0f, 0.20f, 0.48f, 0.75f, 0.30f, 1.50f });
        addThrow("Dub Wash",       "SPECIAL", { 0.76f, 300.0f, 2100.0f, 0.42f, 0.45f, 0.82f, 0.34f, 1.00f });

        // REVERSE
        addReverse("Starting Point",  "SHORT",  { 1.0f, 0.62f, 0.58f, 0.42f, 0.00f, 0.82f });
        addReverse("Quick Flutter",   "SHORT",  { 0.5f, 0.44f, 0.72f, 0.35f, 0.05f, 0.78f });
        addReverse("Quick Rush",      "SHORT",  { 0.75f, 0.52f, 0.80f, 0.28f, 0.00f, 0.90f });
        addReverse("Half Bar Smooth", "LONG",   { 2.0f, 0.78f, 0.50f, 0.52f, 0.00f, 0.88f });
        addReverse("Half Bar Bright", "LONG",   { 2.0f, 0.76f, 0.88f, 0.20f, 0.10f, 0.95f });
        addReverse("One Bar Smooth",  "LONG",   { 4.0f, 0.88f, 0.48f, 0.56f, 0.00f, 0.92f });
        addReverse("One Bar Bright",  "COLOUR", { 4.0f, 0.86f, 0.92f, 0.18f, 0.18f, 1.00f });
        addReverse("Dark Swell",      "COLOUR", { 2.0f, 0.84f, 0.28f, 0.75f, 0.00f, 0.85f });

        // STUTTER
        addStutter("1/8",        "RHYTHM", { 0.50f,    0.92f, 0.00f, 0.00f, 0.00f, false, 0.0f });
        addStutter("1/16",       "RHYTHM", { 0.25f,    0.88f, 0.00f, 0.00f, 0.00f, false, 0.0f });
        addStutter("Dry Stutter","RHYTHM", { 0.50f,    0.65f, 0.00f, 0.00f, 0.00f, false, 0.0f });
        addStutter("Triplets",   "RHYTHM", { 1.0f/3.0f,0.85f, 0.15f, 0.00f, 0.00f, false, 0.0f });
        addStutter("Ping Pong",  "FX",     { 0.25f,    0.85f, 1.00f, 0.00f, 0.08f, false, 0.0f });
        addStutter("Nintendo",   "FX",     { 0.25f,    0.78f, 0.25f, 0.78f, 0.00f, false, 0.0f });
        addStutter("Hall",       "FX",     { 0.50f,    0.82f, 0.45f, 0.00f, 0.62f, false, 0.0f });
        addStutter("Accelerate", "FX",     { 0.50f,    0.88f, 0.35f, 0.00f, 0.12f, true,  0.0f });

        // TAPE
        addTape("Stop 1/4",        "STOP", { 0, 1.0f, 1.55f, 1400.0f, 0.08f, 0.18f });
        addTape("Stop 1/2",        "STOP", { 0, 2.0f, 1.85f, 1100.0f, 0.10f, 0.22f });
        addTape("Stop 1 Bar",      "STOP", { 0, 4.0f, 2.10f,  950.0f, 0.12f, 0.25f });
        addTape("Spin-up 1/4",     "STOP", { 1, 1.0f, 1.65f, 1600.0f, 0.10f, 0.20f });
        addTape("Slow Brake",      "STOP", { 0, 3.0f, 2.40f,  720.0f, 0.16f, 0.30f });
        addTape("Half 1 Bar",      "HALF", { 2, 4.0f, 1.00f, 3400.0f, 0.10f, 0.18f });
        addTape("Half 2 Bars",     "HALF", { 2, 8.0f, 1.00f, 2900.0f, 0.14f, 0.22f });
        addTape("Cassette Wobble", "HALF", { 3, 2.0f, 1.00f, 2600.0f, 0.55f, 0.36f });

        // DEMON
        addDemon("Full",          "ALL", { -12.0f, 5.5f, 0.38f, 0.72f, 0.22f, 0.20f, false });
        addDemon("Light",         "ALL", {  -5.0f, 3.0f, 0.16f, 0.55f, 0.12f, 0.42f, false });
        addDemon("Abyss",         "ALL", { -17.0f, 7.0f, 0.52f, 0.92f, 0.72f, 0.10f, false });
        addDemon("Build",         "ALL", { -12.0f, 5.0f, 0.34f, 0.80f, 0.32f, 0.24f, true  });
        addDemon("Whisper Growl", "ALL", {  -9.0f, 4.5f, 0.65f, 0.65f, 0.28f, 0.15f, false });
        addDemon("Sub Choir",     "ALL", { -12.0f, 6.0f, 0.24f, 1.00f, 0.64f, 0.35f, false });

        // DOUBLER
        addDoubler("Wide",        "ALL", { 14.0f, 23.0f, 11.0f, 0.38f, 0.80f, 160.0f, 0.00f, 12500.0f });
        addDoubler("Tight",       "ALL", {  7.0f, 11.5f,  6.5f, 0.20f, 0.65f, 190.0f, 0.00f, 13000.0f });
        addDoubler("Lush",        "ALL", { 18.0f, 29.0f, 15.0f, 0.62f, 1.10f, 140.0f, 0.00f, 10500.0f });
        addDoubler("Octave",      "ALL", { 13.0f, 21.0f,  9.5f, 0.32f, 0.75f, 220.0f, 0.42f, 14000.0f });
        addDoubler("Haas",        "ALL", {  2.5f, 19.0f,  3.5f, 0.12f, 0.40f, 180.0f, 0.00f, 11500.0f });
        addDoubler("Lo-Fi Double","ALL", { 15.0f, 26.0f, 17.5f, 0.70f, 1.45f, 360.0f, 0.00f,  3400.0f });

        // RISER (Vocal Riser)
        addRiser("Classic Swell",  "SWELL", { 0.0f,  7.0f, 350.0f,  6800.0f, 1.7f, 0.90f, 0.82f, 0.90f, false, false, 0.38f });
        addRiser("Pitch Climb",    "BUILD", { 0.0f, 12.0f, 420.0f,  8600.0f, 2.2f, 0.93f, 0.88f, 0.95f, false, false, 0.44f });
        addRiser("Reverse Lift",   "SWELL", { 0.0f,  5.0f, 300.0f,  6200.0f, 1.4f, 0.92f, 0.76f, 0.98f, false, false, 0.78f });
        addRiser("Freeze Tension", "SWELL", { 0.0f,  0.0f, 480.0f,  9200.0f, 2.8f, 0.97f, 0.96f, 1.00f, false, false, 0.25f });
        addRiser("Gate Build",     "BUILD", { 0.0f, 12.0f, 400.0f,  8000.0f, 2.0f, 0.90f, 0.85f, 0.92f, true,  false, 0.30f });
        addRiser("Drop Impact",    "BUILD", { 0.0f, 12.0f, 320.0f, 10500.0f, 2.6f, 0.94f, 0.90f, 1.00f, false, true,  0.52f });
    }

    std::array<std::vector<PresetEntry>, kNumFxTypes> presets_{};
    PresetEntry fallback_{};
};

} // namespace effectiz
