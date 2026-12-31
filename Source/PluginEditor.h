#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "ui/AtmosRiserView.h"
#include "ui/EffectizLookAndFeel.h"
#include "ui/FxDockComponent.h"
#include "ui/HeaderBar.h"
#include "ui/PresetsPanel.h"
#include "ui/WaveformCanvas.h"

class EffectizAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     public juce::DragAndDropContainer,
                                     private juce::Timer
{
public:
    explicit EffectizAudioProcessorEditor(EffectizAudioProcessor&);
    ~EffectizAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    void timerCallback() override;
    void openImportAudioDialog();
    void openExportWavDialog();
    void handleDragOutToDaw();
    void showToast(const juce::String& message, bool isError = false);

    EffectizAudioProcessor& audioProcessor_;
    effectiz::ui::EffectizLookAndFeel lookAndFeel_;

    effectiz::ui::HeaderBar headerBar_;
    effectiz::ui::WaveformCanvas waveformCanvas_;
    effectiz::ui::PresetsPanel presetsPanel_;
    effectiz::ui::FxDockComponent fxDock_;
    effectiz::ui::AtmosRiserView atmosRiserView_;
    int activeTab_ = 0;

    std::unique_ptr<juce::FileChooser> fileChooser_;

    uint32_t lastWaveVersion_ = 0;
    uint32_t lastUiStateVersion_ = 0;
    bool lastPlayingState_ = false;
    juce::String toastMessage_;
    bool toastError_ = false;
    int toastFramesLeft_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectizAudioProcessorEditor)
};
