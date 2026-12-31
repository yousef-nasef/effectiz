#pragma once

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "EffectizLookAndFeel.h"

namespace effectiz::ui
{

class HeaderBar : public juce::Component
{
public:
    explicit HeaderBar(EffectizAudioProcessor& proc)
        : processor_(proc)
    {
        outGainSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
        outGainSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        outGainSlider_.setTooltip("Master Output Gain (dB)");
        addAndMakeVisible(outGainSlider_);

        outAttachment_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor_.getAPVTS(), "output_gain_db", outGainSlider_);

        importButton_.setButtonText("IMPORT");
        importButton_.setColour(juce::TextButton::buttonColourId, Palette::bgPill);
        importButton_.setTooltip("Load WAV, MP3, AIFF, FLAC, or OGG vocal track");
        importButton_.onClick = [this]
        {
            if (onImportClicked) onImportClicked();
        };
        addAndMakeVisible(importButton_);

        menuButton_.setButtonText("...");
        menuButton_.setColour(juce::TextButton::buttonColourId, Palette::bgPill);
        menuButton_.setTooltip("Audio & Settings Menu");
        menuButton_.onClick = [this] { showSettingsMenu(); };
        addAndMakeVisible(menuButton_);

        drawTabBtn_.setButtonText("DRAW FX");
        drawTabBtn_.onClick = [this] { setActiveTab(0); };
        addAndMakeVisible(drawTabBtn_);

        riserTabBtn_.setButtonText("ATMOS RISER");
        riserTabBtn_.onClick = [this] { setActiveTab(1); };
        addAndMakeVisible(riserTabBtn_);

        refreshTabStyles();
    }

    std::function<void()> onImportClicked;
    std::function<void()> onClearAudioClicked;
    std::function<void(int)> onTabChanged;

    void setActiveTab(int tabIdx)
    {
        activeTab_ = juce::jlimit(0, 1, tabIdx);
        refreshTabStyles();
        if (onTabChanged)
            onTabChanged(activeTab_);
    }

    int getActiveTab() const noexcept { return activeTab_; }

    void setMeterLevels(float l, float r) noexcept
    {
        meterL_ = l;
        meterR_ = r;
        repaint();
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(14, 0);
        menuButton_.setBounds(area.removeFromRight(32).withSizeKeepingCentre(32, 26));
        area.removeFromRight(10);
        outGainSlider_.setBounds(area.removeFromRight(105).withSizeKeepingCentre(105, 22));
        area.removeFromRight(110); // space for meter + dB readout
        importButton_.setBounds(area.removeFromRight(72).withSizeKeepingCentre(72, 26));

        // Segmented tab switcher centered-left in header
        const int tabY = (getHeight() - 26) / 2;
        drawTabBtn_.setBounds(160, tabY, 82, 26);
        riserTabBtn_.setBounds(246, tabY, 108, 26);
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds();
        g.setColour(Palette::bgHeader);
        g.fillRect(bounds);
        g.setColour(Palette::borderSubtle);
        g.fillRect(0, bounds.getHeight() - 1, bounds.getWidth(), 1);

        // Brand logo bars (inspired by waveform bars icon)
        const int lx = 16;
        const int ly = bounds.getHeight() / 2;
        const int barH[5] = { 8, 16, 22, 14, 9 };
        const juce::Colour barCols[5] = {
            getFxColour(FxType::Throw),
            getFxColour(FxType::Stutter),
            getFxColour(FxType::Reverse),
            getFxColour(FxType::Riser),
            getFxColour(FxType::Demon)
        };
        for (int i = 0; i < 5; ++i)
        {
            g.setColour(barCols[i]);
            g.fillRoundedRectangle(static_cast<float>(lx + i * 5),
                                   static_cast<float>(ly - barH[i] / 2),
                                   3.2f, static_cast<float>(barH[i]), 1.6f);
        }

        // Brand wordmark: effectiz
        g.setColour(Palette::textPrimary);
        g.setFont(makeFont(21.0f, true));
        g.drawText("effectiz", lx + 34, 0, 120, bounds.getHeight(), juce::Justification::centredLeft);

        // Subtle status pill showing DAW sync / live capture / loaded file
        const bool dawPlaying = processor_.isDawPlaying();
        const bool capturing = processor_.isCapturing();
        const auto mode = processor_.getAudioStore().getMode();
        const auto bpm = processor_.getCurrentBpm();

        juce::String statusText;
        juce::Colour dotCol = Palette::textDim;
        if (mode == AudioSourceMode::ImportedFile && processor_.getAudioStore().hasAudio())
        {
            auto name = processor_.getAudioStore().getImportedFileName();
            if (name.length() > 26)
                name = name.substring(0, 23) + "...";
            statusText = "FILE: " + name + "   " + juce::String(bpm, 0) + " BPM";
            dotCol = getFxColour(FxType::Riser);
        }
        else if (capturing)
        {
            statusText = "CAPTURING LIVE   " + juce::String(bpm, 1) + " BPM";
            dotCol = getFxColour(FxType::Throw);
        }
        else if (dawPlaying)
        {
            statusText = "DAW SYNC   " + juce::String(bpm, 1) + " BPM";
            dotCol = getFxColour(FxType::Reverse);
        }
        else if (processor_.getAudioStore().hasAudio())
        {
            statusText = "CAPTURED   " + juce::String(bpm, 1) + " BPM";
            dotCol = getFxColour(FxType::Reverse);
        }
        else
        {
            statusText = "DROP AUDIO OR HIT PLAY IN DAW   " + juce::String(bpm, 0) + " BPM";
            dotCol = Palette::textMuted;
        }

        const int pillX = 368;
        const int pillW = juce::jlimit(160, 290, static_cast<int>(statusText.length() * 6.4f) + 28);
        const auto pillRect = juce::Rectangle<float>(static_cast<float>(pillX),
                                                     static_cast<float>(ly - 12),
                                                     static_cast<float>(pillW), 24.0f);
        g.setColour(Palette::bgCard);
        g.fillRoundedRectangle(pillRect, 12.0f);
        g.setColour(Palette::borderSubtle);
        g.drawRoundedRectangle(pillRect, 12.0f, 1.0f);

        g.setColour(dotCol);
        g.fillEllipse(pillRect.getX() + 10.0f, pillRect.getCentreY() - 3.5f, 7.0f, 7.0f);

        g.setColour(Palette::textMuted);
        g.setFont(makeFont(10.5f, true));
        g.drawText(statusText,
                   static_cast<int>(pillRect.getX() + 23), 0,
                   static_cast<int>(pillRect.getWidth() - 28), bounds.getHeight(),
                   juce::Justification::centredLeft, true);

        // OUT label + stereo peak meter + dB readout
        const int meterRight = bounds.getWidth() - 160;
        const int dbTextX = meterRight - 44;
        const int meterX = dbTextX - 78;

        g.setColour(Palette::textMuted);
        g.setFont(makeFont(10.5f, true));
        g.drawText("OUT", meterX - 34, 0, 30, bounds.getHeight(), juce::Justification::centredRight);

        const float lvlL = juce::jlimit(0.0f, 1.0f, meterL_);
        const float lvlR = juce::jlimit(0.0f, 1.0f, meterR_);
        const auto mRectL = juce::Rectangle<float>(static_cast<float>(meterX), static_cast<float>(ly - 5), 72.0f, 4.0f);
        const auto mRectR = juce::Rectangle<float>(static_cast<float>(meterX), static_cast<float>(ly + 1), 72.0f, 4.0f);

        g.setColour(Palette::bgCanvas);
        g.fillRoundedRectangle(mRectL, 2.0f);
        g.fillRoundedRectangle(mRectR, 2.0f);

        auto drawBar = [&](const juce::Rectangle<float>& r, float lvl)
        {
            if (lvl <= 0.005f) return;
            const auto col = lvl > 0.92f ? getFxColour(FxType::Throw)
                           : lvl > 0.72f ? getFxColour(FxType::Stutter)
                                         : getFxColour(FxType::Riser);
            g.setColour(col);
            g.fillRoundedRectangle(r.withWidth(r.getWidth() * lvl), 2.0f);
        };
        drawBar(mRectL, lvlL);
        drawBar(mRectR, lvlR);

        const float dbVal = static_cast<float>(outGainSlider_.getValue());
        g.setColour(Palette::textPrimary);
        g.setFont(makeFont(11.0f, true));
        g.drawText(juce::String(dbVal, 1) + " dB", dbTextX, 0, 44, bounds.getHeight(),
                   juce::Justification::centredRight);
    }

private:
    void showSettingsMenu()
    {
        juce::PopupMenu menu;
        menu.addItem(1, "Import Vocal Audio (WAV/MP3/AIFF/FLAC)...");
        menu.addItem(2, "Clear Audio Buffer & Switch to Live Capture");
        menu.addSeparator();
        menu.addItem(3, "Auto-Capture From DAW", true, processor_.getAudioStore().isAutoCaptureEnabled());
        menu.addSeparator();
        menu.addItem(4, "Reset Loop Range To Audio Length");

        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&menuButton_),
                           [this](int result)
                           {
                               if (result == 1 && onImportClicked)
                                   onImportClicked();
                               else if (result == 2 && onClearAudioClicked)
                                   onClearAudioClicked();
                               else if (result == 3)
                                   processor_.getAudioStore().setAutoCaptureEnabled(
                                       !processor_.getAudioStore().isAutoCaptureEnabled());
                               else if (result == 4)
                               {
                                   const double dur = juce::jmax(4.0, processor_.getAudioStore().getTotalDurationBeats(
                                                                          processor_.getCurrentBpm()));
                                   processor_.setLoopRange(0.0, dur);
                               }
                           });
    }

    void refreshTabStyles()
    {
        const bool drawOn = (activeTab_ == 0);
        drawTabBtn_.setToggleState(drawOn, juce::dontSendNotification);
        drawTabBtn_.setColour(juce::TextButton::buttonColourId,
                              drawOn ? getFxColour(FxType::Reverse).withAlpha(0.28f) : Palette::bgCard);
        drawTabBtn_.setColour(juce::TextButton::buttonOnColourId, getFxColour(FxType::Reverse));
        drawTabBtn_.setColour(juce::TextButton::textColourOffId, drawOn ? juce::Colours::white : Palette::textMuted);

        riserTabBtn_.setToggleState(!drawOn, juce::dontSendNotification);
        riserTabBtn_.setColour(juce::TextButton::buttonColourId,
                               !drawOn ? juce::Colour(0xFF6366FF).withAlpha(0.32f) : Palette::bgCard);
        riserTabBtn_.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFF7B7EFF));
        riserTabBtn_.setColour(juce::TextButton::textColourOffId, !drawOn ? juce::Colours::white : Palette::textMuted);
    }

    EffectizAudioProcessor& processor_;
    juce::Slider outGainSlider_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outAttachment_;
    juce::TextButton importButton_;
    juce::TextButton menuButton_;
    juce::TextButton drawTabBtn_;
    juce::TextButton riserTabBtn_;
    int activeTab_ = 0;
    float meterL_ = 0.0f;
    float meterR_ = 0.0f;
};

} // namespace effectiz::ui
