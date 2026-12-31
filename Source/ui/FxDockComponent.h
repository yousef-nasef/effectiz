#pragma once

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "EffectizLookAndFeel.h"
#include <array>

namespace effectiz::ui
{

class FxModuleCard : public juce::Component
{
public:
    FxModuleCard(EffectizAudioProcessor& proc, FxType type)
        : processor_(proc), type_(type)
    {
        const auto accent = getFxColour(type_);

        mixSlider_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        mixSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        mixSlider_.setColour(juce::Slider::rotarySliderFillColourId, accent);
        mixSlider_.setTooltip(juce::String(getFxName(type_)) + " Mix (%)");
        addAndMakeVisible(mixSlider_);

        mixAttachment_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor_.getAPVTS(), getFxParamId(type_), mixSlider_);
    }

    std::function<void(FxType)> onSelected;

    void setSelected(bool selected) noexcept
    {
        if (selected_ != selected)
        {
            selected_ = selected;
            repaint();
        }
    }

    void setAreaCount(int count) noexcept
    {
        if (areaCount_ != count)
        {
            areaCount_ = count;
            repaint();
        }
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        if (onSelected)
            onSelected(type_);
    }

    void mouseEnter(const juce::MouseEvent&) override
    {
        hovered_ = true;
        repaint();
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        hovered_ = false;
        repaint();
    }

    void resized() override
    {
        const int knobSize = juce::jlimit(44, 62, getHeight() - 46);
        mixSlider_.setBounds((getWidth() - knobSize) / 2, getHeight() - knobSize - 10, knobSize, knobSize);
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(1.0f);
        const auto accent = getFxColour(type_);

        // Card fill
        g.setColour(selected_ ? Palette::bgCardHover : (hovered_ ? Palette::bgCard.brighter(0.05f) : Palette::bgCard));
        g.fillRoundedRectangle(bounds, 10.0f);

        // Selected glow & border
        if (selected_)
        {
            g.setColour(accent.withAlpha(0.10f));
            g.fillRoundedRectangle(bounds, 10.0f);
            g.setColour(accent);
            g.drawRoundedRectangle(bounds, 10.0f, 1.8f);
        }
        else
        {
            g.setColour(areaCount_ > 0 ? accent.withAlpha(0.45f) : Palette::borderSubtle);
            g.drawRoundedRectangle(bounds, 10.0f, 1.0f);
        }

        // FX name + area count label
        g.setColour(Palette::textPrimary);
        g.setFont(makeFont(12.0f, true));
        g.drawText(getFxName(type_), 10, 9, getWidth() - 32, 16, juce::Justification::centredLeft);

        // Signature color indicator dot
        const float dotX = static_cast<float>(getWidth() - 18);
        const float dotY = 17.0f;
        if (areaCount_ > 0 || selected_)
        {
            g.setColour(accent.withAlpha(0.32f));
            g.fillEllipse(dotX - 6.5f, dotY - 6.5f, 13.0f, 13.0f);
        }
        g.setColour(accent);
        g.fillEllipse(dotX - 4.0f, dotY - 4.0f, 8.0f, 8.0f);

        const juce::String statusText = (areaCount_ == 0) ? "OFF"
                                      : (areaCount_ == 1) ? "1 AREA"
                                                          : (juce::String(areaCount_) + " AREAS");
        g.setColour(areaCount_ > 0 ? accent : Palette::textDim);
        g.setFont(makeFont(9.5f, true));
        g.drawText(statusText, 10, 24, getWidth() - 20, 14, juce::Justification::centredLeft);

        // Center MIX % readout inside rotary knob
        const auto kb = mixSlider_.getBounds();
        const int pct = juce::roundToInt(mixSlider_.getValue() * 100.0);
        g.setColour(Palette::textDim);
        g.setFont(makeFont(7.8f, true));
        g.drawText("MIX", kb.getX(), kb.getCentreY() - 11, kb.getWidth(), 10, juce::Justification::centred);
        g.setColour(Palette::textPrimary);
        g.setFont(makeFont(11.0f, true));
        g.drawText(juce::String(pct) + "%", kb.getX(), kb.getCentreY() - 1, kb.getWidth(), 13,
                   juce::Justification::centred);
    }

private:
    EffectizAudioProcessor& processor_;
    FxType type_;
    bool selected_ = false;
    bool hovered_ = false;
    int areaCount_ = 0;

    juce::Slider mixSlider_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAttachment_;
};

class FxDockComponent : public juce::Component
{
public:
    explicit FxDockComponent(EffectizAudioProcessor& proc)
        : processor_(proc)
    {
        for (int i = 0; i < kNumFxTypes; ++i)
        {
            const auto fx = static_cast<FxType>(i);
            cards_[static_cast<size_t>(i)] = std::make_unique<FxModuleCard>(processor_, fx);
            cards_[static_cast<size_t>(i)]->onSelected = [this](FxType chosen)
            {
                processor_.setSelectedFx(chosen);
                refreshState();
                if (onFxSelected) onFxSelected(chosen);
            };
            addAndMakeVisible(*cards_[static_cast<size_t>(i)]);
        }
        refreshState();
    }

    std::function<void(FxType)> onFxSelected;

    void refreshState()
    {
        const auto sel = processor_.getSelectedFx();
        for (int i = 0; i < kNumFxTypes; ++i)
        {
            const auto fx = static_cast<FxType>(i);
            auto& card = *cards_[static_cast<size_t>(i)];
            card.setSelected(fx == sel);
            card.setAreaCount(processor_.countRegionsForType(fx));
        }
    }

    void resized() override
    {
        const auto area = getLocalBounds();
        const int gap = 8;
        const int cardW = (area.getWidth() - gap * (kNumFxTypes - 1)) / kNumFxTypes;
        for (int i = 0; i < kNumFxTypes; ++i)
            cards_[static_cast<size_t>(i)]->setBounds(i * (cardW + gap), 0, cardW, area.getHeight());
    }

private:
    EffectizAudioProcessor& processor_;
    std::array<std::unique_ptr<FxModuleCard>, kNumFxTypes> cards_;
};

} // namespace effectiz::ui
