#pragma once

#include <JuceHeader.h>
#include "../model/FxTypes.h"

namespace effectiz::ui
{

namespace Palette
{
    inline const juce::Colour bgRoot       { 0xFF0E1015 };
    inline const juce::Colour bgHeader     { 0xFF14161D };
    inline const juce::Colour bgPanel      { 0xFF171A22 };
    inline const juce::Colour bgCanvas     { 0xFF0C0E13 };
    inline const juce::Colour bgCard       { 0xFF1B1E28 };
    inline const juce::Colour bgCardHover  { 0xFF232734 };
    inline const juce::Colour bgPill       { 0xFF222633 };
    inline const juce::Colour borderSubtle { 0xFF292D3B };
    inline const juce::Colour borderBright { 0xFF3E4458 };
    inline const juce::Colour textPrimary  { 0xFFF2F4F8 };
    inline const juce::Colour textMuted    { 0xFF8C93A8 };
    inline const juce::Colour textDim      { 0xFF5D6478 };
    inline const juce::Colour waveBar      { 0xFF9EA5B8 };
    inline const juce::Colour gridBar      { 0xFF272B38 };
    inline const juce::Colour gridBeat     { 0xFF1A1D27 };
    inline const juce::Colour playhead     { 0xFFFFFFFF };
}

inline juce::Font makeFont(float size, bool bold = false)
{
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
}

class EffectizLookAndFeel : public juce::LookAndFeel_V4
{
public:
    EffectizLookAndFeel()
    {
        setColour(juce::ResizableWindow::backgroundColourId, Palette::bgRoot);
        setColour(juce::PopupMenu::backgroundColourId, Palette::bgCard);
        setColour(juce::PopupMenu::textColourId, Palette::textPrimary);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, Palette::bgCardHover);
        setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour(juce::TextButton::buttonColourId, Palette::bgPill);
        setColour(juce::TextButton::textColourOffId, Palette::textPrimary);
        setColour(juce::ComboBox::backgroundColourId, Palette::bgPill);
        setColour(juce::ComboBox::outlineColourId, Palette::borderSubtle);
        setColour(juce::ComboBox::textColourId, Palette::textPrimary);
        setColour(juce::ScrollBar::thumbColourId, Palette::borderBright);
        setColour(juce::AlertWindow::backgroundColourId, Palette::bgPanel);
        setColour(juce::AlertWindow::textColourId, Palette::textPrimary);
        setColour(juce::AlertWindow::outlineColourId, Palette::borderBright);
        setColour(juce::TextEditor::backgroundColourId, Palette::bgCanvas);
        setColour(juce::TextEditor::textColourId, Palette::textPrimary);
        setColour(juce::TextEditor::outlineColourId, Palette::borderBright);
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                          juce::Slider& slider) override
    {
        const auto accent = slider.findColour(juce::Slider::rotarySliderFillColourId);
        const float radius = juce::jmin(width, height) * 0.5f - 3.0f;
        const float cx = x + width * 0.5f;
        const float cy = y + height * 0.5f;
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const float arcThickness = juce::jmax(3.0f, radius * 0.22f);

        // Background track
        juce::Path track;
        track.addCentredArc(cx, cy, radius, radius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(juce::Colour(0xFF2B3040));
        g.strokePath(track, juce::PathStrokeType(arcThickness, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));

        // Subtle inner dial cap
        const float capR = radius - arcThickness * 0.95f;
        if (capR > 4.0f)
        {
            g.setColour(Palette::bgHeader);
            g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
            g.setColour(Palette::borderSubtle);
            g.drawEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 1.0f);
        }

        // Colored value arc + glow
        if (sliderPos > 0.002f)
        {
            juce::Path valArc;
            valArc.addCentredArc(cx, cy, radius, radius, 0.0f, rotaryStartAngle, angle, true);
            g.setColour(accent.withAlpha(0.28f));
            g.strokePath(valArc, juce::PathStrokeType(arcThickness + 3.0f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
            g.setColour(accent);
            g.strokePath(valArc, juce::PathStrokeType(arcThickness, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
        }

        // Pointer tick on inner dial
        if (capR > 6.0f)
        {
            const float px = cx + std::sin(angle) * (capR - 3.5f);
            const float py = cy - std::cos(angle) * (capR - 3.5f);
            g.setColour(juce::Colours::white.withAlpha(0.92f));
            g.fillEllipse(px - 1.8f, py - 1.8f, 3.6f, 3.6f);
        }
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float /*minSliderPos*/, float /*maxSliderPos*/,
                          const juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearHorizontal)
            return;

        const float cy = y + height * 0.5f;
        const float trackH = 4.0f;
        const float left = static_cast<float>(x);
        const float right = static_cast<float>(x + width);

        g.setColour(Palette::borderSubtle);
        g.fillRoundedRectangle(left, cy - trackH * 0.5f, right - left, trackH, 2.0f);

        const float fillW = juce::jlimit(0.0f, right - left, sliderPos - left);
        auto fillCol = slider.findColour(juce::Slider::trackColourId);
        if (fillCol.isTransparent())
            fillCol = juce::Colour(0xFF4CA8FF);
        g.setColour(fillCol);
        g.fillRoundedRectangle(left, cy - trackH * 0.5f, fillW, trackH, 2.0f);

        g.setColour(juce::Colours::white);
        g.fillEllipse(sliderPos - 5.5f, cy - 5.5f, 11.0f, 11.0f);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown) override
    {
        auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        auto bg = backgroundColour;
        if (shouldDrawButtonAsDown)
            bg = bg.brighter(0.16f);
        else if (shouldDrawButtonAsHighlighted)
            bg = bg.brighter(0.08f);

        g.setColour(bg);
        g.fillRoundedRectangle(bounds, 6.0f);
        g.setColour(button.getToggleState()
                        ? button.findColour(juce::TextButton::buttonOnColourId).brighter(0.25f)
                        : Palette::borderSubtle);
        g.drawRoundedRectangle(bounds, 6.0f, 1.0f);
    }

    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override
    {
        return makeFont(juce::jlimit(10.0f, 12.5f, buttonHeight * 0.44f), true);
    }
};

} // namespace effectiz::ui
