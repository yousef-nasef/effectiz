#pragma once

#include <JuceHeader.h>
#include "dsp/AtmosRiserEngine.h"
#include "dsp/EffectizEngine.h"
#include "model/FxTypes.h"
#include "model/PresetLibrary.h"
#include "model/TimelineAudioStore.h"
#include <array>
#include <atomic>
#include <limits>
#include <vector>

class EffectizAudioProcessor : public juce::AudioProcessor
{
public:
    EffectizAudioProcessor();
    ~EffectizAudioProcessor() override;

    // AudioProcessor overrides
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return std::numeric_limits<double>::infinity(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // Parameter layout
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts_; }

    // Audio store & preset library
    effectiz::TimelineAudioStore& getAudioStore() noexcept { return audioStore_; }
    const effectiz::TimelineAudioStore& getAudioStore() const noexcept { return audioStore_; }
    effectiz::PresetLibrary& getPresetLibrary() noexcept { return presetLibrary_; }
    const effectiz::PresetLibrary& getPresetLibrary() const noexcept { return presetLibrary_; }
    effectiz::dsp::AtmosRiserEngine& getAtmosRiser() noexcept { return atmosRiser_; }
    const effectiz::dsp::AtmosRiserEngine& getAtmosRiser() const noexcept { return atmosRiser_; }

    // Region editing API (UI / Message thread)
    const std::vector<effectiz::FxRegion>& getRegions() const noexcept { return uiRegions_; }
    uint32_t addRegion(effectiz::FxType type, double startBeat, double endBeat);
    bool updateRegionBounds(uint32_t regionId, double newStartBeat, double newEndBeat, bool pushUndo = true);
    bool deleteRegion(uint32_t regionId);
    void clearAllRegions();
    int countRegionsForType(effectiz::FxType type) const noexcept;
    void pushUndoSnapshot();
    bool canUndo() const noexcept { return undoIndex_ > 0; }
    bool canRedo() const noexcept { return undoIndex_ + 1 < static_cast<int>(undoStack_.size()); }
    void undo();
    void redo();

    // Active FX module & preset state
    effectiz::FxType getSelectedFx() const noexcept { return selectedFx_; }
    void setSelectedFx(effectiz::FxType type) noexcept { selectedFx_ = type; }

    int getActivePresetIndex(effectiz::FxType type) const noexcept
    {
        return activePresetIdx_[static_cast<size_t>(type)];
    }
    void setActivePresetIndex(effectiz::FxType type, int index);

    int getThrowTimeIdx() const noexcept { return throwTimeIdx_; }
    int getThrowStyleIdx() const noexcept { return throwStyleIdx_; }
    void setThrowMatrixSelection(int timeIdx, int styleIdx);

    bool isSnapEnabled() const noexcept { return snapEnabled_; }
    void setSnapEnabled(bool enabled) noexcept { snapEnabled_ = enabled; }
    double getSnapBeats() const noexcept { return snapBeats_; }
    void setSnapBeats(double beats) noexcept { snapBeats_ = juce::jlimit(0.125, 4.0, beats); }

    effectiz::EnvelopeShape getActiveShape() const noexcept { return activeShape_; }
    void setActiveShape(effectiz::EnvelopeShape shape) noexcept { activeShape_ = shape; }

    effectiz::CanvasTool getActiveTool() const noexcept { return activeTool_; }
    void setActiveTool(effectiz::CanvasTool tool) noexcept { activeTool_ = tool; }

    // Internal preview transport (used when DAW stopped or in Standalone)
    bool isPreviewPlaying() const noexcept { return previewPlaying_.load(std::memory_order_acquire); }
    void setPreviewPlaying(bool playing) noexcept;
    void startPreviewSmart(double viewStartBeat, double viewEndBeat) noexcept;
    void togglePreviewPlaying() noexcept { setPreviewPlaying(!isPreviewPlaying()); }

    bool isPreviewLooping() const noexcept { return previewLooping_.load(std::memory_order_acquire); }
    void setPreviewLooping(bool loop) noexcept { previewLooping_.store(loop, std::memory_order_release); }

    double getLoopStartBeat() const noexcept { return loopStartBeat_.load(std::memory_order_acquire); }
    double getLoopEndBeat() const noexcept { return loopEndBeat_.load(std::memory_order_acquire); }
    void setLoopRange(double startBeat, double endBeat, bool markCustom = false) noexcept
    {
        const double s = juce::jmax(0.0, startBeat);
        const double e = juce::jmax(s + 1.0, endBeat);
        loopStartBeat_.store(s, std::memory_order_release);
        loopEndBeat_.store(e, std::memory_order_release);
        if (markCustom)
            hasCustomLoopRange_ = true;
    }

    void seekToBeat(double beat) noexcept
    {
        const double b = juce::jmax(0.0, beat);
        previewBeat_.store(b, std::memory_order_release);
        currentBeat_.store(b, std::memory_order_release);
    }

    // Telemetry for UI
    double getCurrentBeat() const noexcept { return currentBeat_.load(std::memory_order_acquire); }
    double getCurrentBpm() const noexcept { return currentBpm_.load(std::memory_order_acquire); }
    bool isDawPlaying() const noexcept { return dawPlaying_.load(std::memory_order_acquire); }
    bool isCapturing() const noexcept { return isCapturing_.load(std::memory_order_acquire); }
    float getMeterL() const noexcept { return meterL_.load(std::memory_order_acquire); }
    float getMeterR() const noexcept { return meterR_.load(std::memory_order_acquire); }
    uint32_t getUiStateVersion() const noexcept { return uiStateVersion_.load(std::memory_order_acquire); }

    // File import / export helpers
    bool loadAudioFile(const juce::File& file, juce::String& errorOut);
    void clearAudio();
    bool exportProcessedWav(const juce::File& targetFile, juce::String& errorOut);
    void serviceBackgroundTasks();

private:
    void publishRegions();
    void updateActiveRegionsPreset(effectiz::FxType type, int presetIdx);
    std::array<float, effectiz::kNumFxTypes> readModuleMixParams() const noexcept;
    float readOutputGainLinear() const noexcept;
    float readThrowFeedback() const noexcept;

    juce::AudioProcessorValueTreeState apvts_;
    std::array<std::atomic<float>*, effectiz::kNumFxTypes> mixParams_{};
    std::atomic<float>* outputGainDbParam_ = nullptr;
    std::atomic<float>* throwFeedbackParam_ = nullptr;

    effectiz::TimelineAudioStore audioStore_;
    effectiz::PresetLibrary presetLibrary_;
    effectiz::RegionSnapshotBuffer snapshotBuffer_;
    effectiz::dsp::EffectizEngine engine_;
    effectiz::dsp::AtmosRiserEngine atmosRiser_;

    // UI-thread region model & undo/redo history
    std::vector<effectiz::FxRegion> uiRegions_;
    uint32_t nextRegionId_ = 1;
    std::vector<std::vector<effectiz::FxRegion>> undoStack_;
    int undoIndex_ = -1;

    // Active UI state
    effectiz::FxType selectedFx_ = effectiz::FxType::Throw;
    std::array<int, effectiz::kNumFxTypes> activePresetIdx_{};
    int throwTimeIdx_ = 2;  // 1/4 quarter note default (locks right on the beat!)
    int throwStyleIdx_ = 0; // TAPE
    bool snapEnabled_ = true;
    double snapBeats_ = 0.5; // 1/8
    effectiz::EnvelopeShape activeShape_ = effectiz::EnvelopeShape::Smooth;
    effectiz::CanvasTool activeTool_ = effectiz::CanvasTool::Draw;

    // Transport & telemetry atomics
    std::atomic<bool> previewPlaying_{ false };
    std::atomic<bool> previewLooping_{ true };
    std::atomic<double> previewBeat_{ 0.0 };
    std::atomic<double> loopStartBeat_{ 0.0 };
    std::atomic<double> loopEndBeat_{ 16.0 };
    bool hasCustomLoopRange_ = false;

    std::atomic<double> currentBeat_{ 0.0 };
    std::atomic<double> currentBpm_{ 120.0 };
    std::atomic<bool> dawPlaying_{ false };
    std::atomic<bool> isCapturing_{ false };
    std::atomic<float> meterL_{ 0.0f };
    std::atomic<float> meterR_{ 0.0f };
    std::atomic<uint32_t> uiStateVersion_{ 0 };

    std::atomic<bool> reverseCacheDirty_{ false };
    double sampleRate_ = 44100.0;
    bool wasPlaying_ = false;
    std::vector<float> scratchL_, scratchR_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectizAudioProcessor)
};
