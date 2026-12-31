#pragma once

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "../dsp/AtmosRiserEngine.h"
#include "EffectizLookAndFeel.h"
#include <cmath>

namespace effectiz::ui
{

/**
 * Interactive glowing purple-indigo AtmosRiser waveform display:
 *  - Shows exact rendered RAW or FX waveform (including visible tremolo ripples!)
 *  - Animated vertical white playhead line during LISTEN
 *  - Hover badge "Drag & Drop into DAW" + external drag-out 24-bit WAV into FL Studio
 *  - FileDragAndDropTarget so dropping any WAV/MP3/AIFF/FLAC builds a riser instantly
 */
class RiserWaveformBox : public juce::Component,
                         public juce::FileDragAndDropTarget
{
public:
    explicit RiserWaveformBox(EffectizAudioProcessor& proc)
        : processor_(proc)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    std::function<void(const juce::File&)> onFileDropped;
    std::function<void()> onStartDragOut;

    void refreshPeaks()
    {
        peaks_ = processor_.getAtmosRiser().getWaveformPeaks();
        repaint();
    }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        for (const auto& f : files)
        {
            const auto ext = juce::File(f).getFileExtension().toLowerCase();
            if (ext == ".wav" || ext == ".mp3" || ext == ".aiff" || ext == ".aif"
                || ext == ".flac" || ext == ".ogg" || ext == ".m4a")
                return true;
        }
        return false;
    }

    void fileDragEnter(const juce::StringArray&, int, int) override
    {
        fileHover_ = true;
        repaint();
    }

    void fileDragExit(const juce::StringArray&) override
    {
        fileHover_ = false;
        repaint();
    }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        fileHover_ = false;
        if (!files.isEmpty() && onFileDropped)
            onFileDropped(juce::File(files[0]));
        repaint();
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

    void mouseDown(const juce::MouseEvent&) override
    {
        dragStarted_ = false;
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!dragStarted_ && e.getDistanceFromDragStart() > 5
            && processor_.getAtmosRiser().hasRenderedRiser() && onStartDragOut)
        {
            dragStarted_ = true;
            onStartDragOut();
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        dragStarted_ = false;
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        auto& riser = processor_.getAtmosRiser();
        const bool hasRiser = riser.hasRenderedRiser();
        const bool isCapturing = riser.isCapturing();

        // Dark recessed waveform background with subtle top/bottom borders
        g.setColour(juce::Colour(0xFF13141A));
        g.fillRoundedRectangle(bounds, 10.0f);
        g.setColour(fileHover_ ? juce::Colour(0xFF7B7EFF) : juce::Colour(0xFF2B2D3A));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 10.0f, fileHover_ ? 2.0f : 1.0f);

        if (!hasRiser)
        {
            g.setColour(Palette::textMuted);
            g.setFont(makeFont(14.0f, true));
            const juce::String msg = isCapturing
                ? "CAPTURING VOCAL..."
                : "Play vocal in DAW, drop WAV/MP3 here, or click GRAB TIMELINE";
            g.drawText(msg, getLocalBounds(), juce::Justification::centred);
            return;
        }

        // Draw subtle ambient glow behind the rising right peak
        juce::ColourGradient glow(juce::Colour(0x386668FF), bounds.getRight() - 40.0f, bounds.getCentreY(),
                                  juce::Colours::transparentBlack, bounds.getX() + 40.0f, bounds.getCentreY(), true);
        g.setGradientFill(glow);
        g.fillRoundedRectangle(bounds.reduced(2.0f), 9.0f);

        // 160 glowing purple-indigo vertical bars
        const float padX = 16.0f;
        const float drawW = bounds.getWidth() - padX * 2.0f;
        const float midY = bounds.getCentreY();
        const float maxH = bounds.getHeight() * 0.41f;
        const int n = static_cast<int>(peaks_.size());
        const float step = drawW / static_cast<float>(n);
        const float barW = juce::jmax(1.6f, step * 0.62f);

        const auto leftCol  = juce::Colour(0xFF4F55E8);
        const auto rightCol = juce::Colour(0xFF9390FF);

        for (int i = 0; i < n; ++i)
        {
            const float frac = static_cast<float>(i) / static_cast<float>(juce::jmax(1, n - 1));
            const float pk = juce::jmax(0.025f, peaks_[static_cast<size_t>(i)]);
            const float h = pk * maxH * 2.0f;
            const float x = bounds.getX() + padX + i * step;
            const auto col = leftCol.interpolatedWith(rightCol, frac);

            g.setColour(col.withAlpha(0.24f));
            g.fillRoundedRectangle(x - 1.0f, midY - h * 0.52f, barW + 2.0f, h * 1.04f, 1.5f);
            g.setColour(col.withAlpha(0.95f));
            g.fillRoundedRectangle(x, midY - h * 0.5f, barW, h, 1.0f);
        }

        // Animated vertical white playhead line during LISTEN
        if (riser.isListening())
        {
            const float phX = bounds.getX() + padX + riser.getPlayheadFraction() * drawW;
            g.setColour(juce::Colours::white.withAlpha(0.26f));
            g.fillRect(phX - 3.0f, bounds.getY() + 6.0f, 6.0f, bounds.getHeight() - 12.0f);
            g.setColour(juce::Colours::white);
            g.drawVerticalLine(static_cast<int>(phX), bounds.getY() + 4.0f, bounds.getBottom() - 4.0f);
        }

        // Hover overlay badge: Drag & Drop into DAW
        if (hovered_ && !fileHover_)
        {
            const auto pill = juce::Rectangle<float>(bounds.getCentreX() - 94.0f,
                                                     bounds.getCentreY() - 16.0f,
                                                     188.0f, 32.0f);
            g.setColour(juce::Colour(0xE014161E));
            g.fillRoundedRectangle(pill, 16.0f);
            g.setColour(juce::Colour(0xFF7B7EFF));
            g.drawRoundedRectangle(pill, 16.0f, 1.4f);
            g.setColour(juce::Colours::white);
            g.setFont(makeFont(12.0f, true));
            g.drawText("Drag & Drop into DAW", pill.toNearestInt(), juce::Justification::centred);
        }

        if (fileHover_)
        {
            g.setColour(juce::Colour(0x306668FF));
            g.fillRoundedRectangle(bounds.reduced(2.0f), 9.0f);
            g.setColour(juce::Colours::white);
            g.setFont(makeFont(15.0f, true));
            g.drawText("DROP VOCAL TO BUILD RISER", getLocalBounds(), juce::Justification::centred);
        }
    }

private:
    EffectizAudioProcessor& processor_;
    std::array<float, dsp::AtmosRiserEngine::kNumWaveformBars> peaks_{};
    bool hovered_ = false;
    bool fileHover_ = false;
    bool dragStarted_ = false;
};

/**
 * Giant matte-dark metallic center knob with 21 radial tick dots around its perimeter.
 * Snaps cleanly across the 5 musical bar lengths (1/4, 1/2, 1, 2, 4 bars).
 */
class AtmosGiantKnob : public juce::Component
{
public:
    std::function<void(int)> onLengthChanged;

    void setLengthIdx(int idx) noexcept
    {
        const int clamped = juce::jlimit(0, 4, idx);
        if (lengthIdx_ != clamped)
        {
            lengthIdx_ = clamped;
            repaint();
        }
    }

    int getLengthIdx() const noexcept { return lengthIdx_; }

    void mouseDown(const juce::MouseEvent& e) override
    {
        dragStartY_ = e.y;
        dragStartIdx_ = lengthIdx_;
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        const int deltaSteps = (dragStartY_ - e.y) / 28;
        const int newIdx = juce::jlimit(0, 4, dragStartIdx_ + deltaSteps);
        if (newIdx != lengthIdx_)
        {
            lengthIdx_ = newIdx;
            repaint();
            if (onLengthChanged)
                onLengthChanged(lengthIdx_);
        }
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (std::abs(wheel.deltaY) < 0.01f)
            return;
        const int dir = wheel.deltaY > 0 ? 1 : -1;
        const int newIdx = juce::jlimit(0, 4, lengthIdx_ + dir);
        if (newIdx != lengthIdx_)
        {
            lengthIdx_ = newIdx;
            repaint();
            if (onLengthChanged)
                onLengthChanged(lengthIdx_);
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        const float cx = bounds.getCentreX();
        const float cy = bounds.getCentreY() - 12.0f;
        const float knobR = juce::jmin(bounds.getWidth(), bounds.getHeight() - 36.0f) * 0.36f;

        constexpr float startAng = -2.3561945f; // -135 deg
        constexpr float endAng   =  2.3561945f; // +135 deg
        const float valFrac = static_cast<float>(lengthIdx_) / 4.0f;
        const float curAng = startAng + valFrac * (endAng - startAng);

        // 21 radial tick dots around perimeter
        const float tickR = knobR + 14.0f;
        for (int i = 0; i < 21; ++i)
        {
            const float f = static_cast<float>(i) / 20.0f;
            const float a = startAng + f * (endAng - startAng);
            const float tx = cx + std::sin(a) * tickR;
            const float ty = cy - std::cos(a) * tickR;
            const bool active = f <= valFrac + 0.001f;
            const bool major = (i % 5 == 0);
            const float dotR = major ? 2.6f : 1.7f;
            g.setColour(active ? juce::Colours::white.withAlpha(0.92f)
                               : juce::Colour(0xFF4B4F60));
            g.fillEllipse(tx - dotR, ty - dotR, dotR * 2.0f, dotR * 2.0f);
        }

        // Subtle soft drop shadow
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillEllipse(cx - knobR - 2.0f, cy - knobR + 6.0f, (knobR + 2.0f) * 2.0f, (knobR + 2.0f) * 2.0f);

        // Matte metallic dial gradient
        juce::ColourGradient bodyGrad(juce::Colour(0xFF343742), cx, cy - knobR,
                                      juce::Colour(0xFF191B21), cx, cy + knobR, false);
        g.setGradientFill(bodyGrad);
        g.fillEllipse(cx - knobR, cy - knobR, knobR * 2.0f, knobR * 2.0f);

        // Bezel ring
        g.setColour(juce::Colour(0xFF4A4E5E).withAlpha(0.75f));
        g.drawEllipse(cx - knobR, cy - knobR, knobR * 2.0f, knobR * 2.0f, 1.5f);

        // Inner recessed face
        const float innerR = knobR * 0.84f;
        g.setColour(juce::Colour(0xFF21232B));
        g.fillEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f);
        g.setColour(juce::Colour(0xFF121318));
        g.drawEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f, 1.0f);

        // Crisp white indicator line
        const float ix1 = cx + std::sin(curAng) * (innerR * 0.48f);
        const float iy1 = cy - std::cos(curAng) * (innerR * 0.48f);
        const float ix2 = cx + std::sin(curAng) * (innerR * 0.92f);
        const float iy2 = cy - std::cos(curAng) * (innerR * 0.92f);
        g.setColour(juce::Colours::white);
        g.drawLine(ix1, iy1, ix2, iy2, 3.0f);

        // Bold label underneath: REVERSE 1/2 BAR
        const juce::String label = juce::String("REVERSE  ") + dsp::getAtmosRiserLengthLabel(lengthIdx_);
        g.setColour(Palette::textPrimary);
        g.setFont(makeFont(13.5f, true));
        g.drawText(label, static_cast<int>(cx - 120.0f), static_cast<int>(cy + knobR + 24.0f),
                   240, 22, juce::Justification::centred);
    }

private:
    int lengthIdx_ = 2;
    int dragStartY_ = 0;
    int dragStartIdx_ = 2;
};

/**
 * Floating FX popover card matching AtmosRiser video (e.g. TREMOLO MIX 100% / TIMING 1/8).
 */
class FxPopoverCard : public juce::Component
{
public:
    FxPopoverCard(const juce::String& title, const juce::Colour& accent, bool isTremoloMode)
        : title_(title), accent_(accent), isTremolo_(isTremoloMode)
    {
        topSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
        topSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        topSlider_.setRange(0.0, 1.0, 0.01);
        topSlider_.setValue(1.0, juce::dontSendNotification);
        topSlider_.onValueChange = [this]
        {
            repaint();
            if (onValuesChanged) onValuesChanged();
        };
        addAndMakeVisible(topSlider_);

        botSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
        botSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        if (isTremolo_)
            botSlider_.setRange(0.0, 5.0, 1.0);
        else
            botSlider_.setRange(0.0, 1.0, 0.01);
        botSlider_.setValue(isTremolo_ ? 2.0 : 0.5, juce::dontSendNotification);
        botSlider_.onValueChange = [this]
        {
            repaint();
            if (onValuesChanged) onValuesChanged();
        };
        addAndMakeVisible(botSlider_);
    }

    std::function<void()> onValuesChanged;

    void setValues(float topVal, float botVal)
    {
        topSlider_.setValue(topVal, juce::dontSendNotification);
        botSlider_.setValue(botVal, juce::dontSendNotification);
        repaint();
    }

    float getTopValue() const noexcept { return static_cast<float>(topSlider_.getValue()); }
    float getBottomValue() const noexcept { return static_cast<float>(botSlider_.getValue()); }

    void resized() override
    {
        topSlider_.setBounds(14, 34, getWidth() - 28, 22);
        botSlider_.setBounds(14, 80, getWidth() - 28, 22);
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(juce::Colour(0xF01C1E26));
        g.fillRoundedRectangle(bounds, 10.0f);
        g.setColour(accent_.withAlpha(0.75f));
        g.drawRoundedRectangle(bounds, 10.0f, 1.3f);

        g.setColour(Palette::textMuted);
        g.setFont(makeFont(10.0f, true));
        const int mixPct = juce::roundToInt(topSlider_.getValue() * 100.0);
        g.drawText("MIX  " + juce::String(mixPct) + "%", 14, 14, getWidth() - 28, 16,
                   juce::Justification::centredLeft);

        juce::String botLabel;
        if (isTremolo_)
            botLabel = "TIMING  " + juce::String(dsp::getTremoloTimingLabel(juce::roundToInt(botSlider_.getValue())));
        else if (title_ == "PHONE")
            botLabel = "DRIVE  " + juce::String(juce::roundToInt(botSlider_.getValue() * 100.0)) + "%";
        else
            botLabel = "DEPTH  " + juce::String(juce::roundToInt(botSlider_.getValue() * 100.0)) + "%";

        g.drawText(botLabel, 14, 60, getWidth() - 28, 16, juce::Justification::centredLeft);
    }

private:
    juce::String title_;
    juce::Colour accent_;
    bool isTremolo_;
    juce::Slider topSlider_, botSlider_;
};

/**
 * Full dedicated AtmosRiser workspace inside Effectiz — matching the video 100%.
 */
class AtmosRiserView : public juce::Component
{
public:
    explicit AtmosRiserView(EffectizAudioProcessor& proc)
        : processor_(proc),
          waveformBox_(proc),
          phonePopover_("PHONE", juce::Colour(0xFF4CA8FF), false),
          chorusPopover_("CHORUS", juce::Colour(0xFF8C52FF), false),
          tremoloPopover_("TREMOLO", juce::Colour(0xFFF59B28), true)
    {
        // Top preset selector (< [Dropdown] >)
        prevPresetBtn_.setButtonText("<");
        prevPresetBtn_.onClick = [this] { stepPreset(-1); };
        addAndMakeVisible(prevPresetBtn_);

        nextPresetBtn_.setButtonText(">");
        nextPresetBtn_.onClick = [this] { stepPreset(1); };
        addAndMakeVisible(nextPresetBtn_);

        const auto& presets = dsp::getAtmosRiserPresets();
        for (int i = 0; i < static_cast<int>(presets.size()); ++i)
            presetBox_.addItem(presets[static_cast<size_t>(i)].name, i + 1);
        presetBox_.setSelectedId(1, juce::dontSendNotification);
        presetBox_.onChange = [this]
        {
            const int idx = juce::jlimit(0, static_cast<int>(dsp::getAtmosRiserPresets().size()) - 1,
                                         presetBox_.getSelectedId() - 1);
            applyPreset(idx);
        };
        addAndMakeVisible(presetBox_);

        grabTimelineBtn_.setButtonText("GRAB TIMELINE");
        grabTimelineBtn_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFF282B3A));
        grabTimelineBtn_.setTooltip("Pull the vocal phrase straight from the Draw FX timeline");
        grabTimelineBtn_.onClick = [this]
        {
            if (processor_.getAtmosRiser().setSourceFromStore(processor_.getAudioStore(),
                                                              processor_.getCurrentBpm(), true))
            {
                syncFromProcessor();
                if (onToast) onToast("Grabbed vocal from timeline!", false);
            }
            else if (onToast)
            {
                onToast("No vocal on timeline yet — play in DAW or drop a file!", true);
            }
        };
        addAndMakeVisible(grabTimelineBtn_);

        resetBtn_.setButtonText("RESET");
        resetBtn_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFF2A262B));
        resetBtn_.setTooltip("Clear captured vocal and re-arm auto live capture");
        resetBtn_.onClick = [this]
        {
            processor_.getAtmosRiser().resetCapture();
            waveformBox_.refreshPeaks();
            syncFromProcessor();
            if (onToast) onToast("AtmosRiser reset — ready to capture vocal.", false);
        };
        addAndMakeVisible(resetBtn_);

        // Interactive waveform box
        waveformBox_.onFileDropped = [this](const juce::File& f)
        {
            juce::String err;
            if (processor_.getAtmosRiser().loadSourceFile(f, processor_.getCurrentBpm(), err))
            {
                syncFromProcessor();
                if (onToast) onToast("Riser built from: " + f.getFileName(), false);
            }
            else if (onToast)
            {
                onToast(err, true);
            }
        };
        waveformBox_.onStartDragOut = [this] { handleDragOut(); };
        addAndMakeVisible(waveformBox_);

        // Transport controls strip
        listenBtn_.setButtonText("LISTEN");
        listenBtn_.onClick = [this]
        {
            auto& r = processor_.getAtmosRiser();
            if (!r.hasRenderedRiser())
            {
                if (!r.setSourceFromStore(processor_.getAudioStore(), processor_.getCurrentBpm(), true))
                {
                    if (onToast) onToast("Capture or drop a vocal first!", true);
                    return;
                }
            }
            r.setListening(!r.isListening());
            refreshButtons();
        };
        addAndMakeVisible(listenBtn_);

        loopBtn_.setButtonText("LOOP");
        loopBtn_.onClick = [this]
        {
            auto& r = processor_.getAtmosRiser();
            r.setLooping(!r.isLooping());
            refreshButtons();
        };
        addAndMakeVisible(loopBtn_);

        rawBtn_.setButtonText("RAW");
        rawBtn_.onClick = [this]
        {
            auto s = processor_.getAtmosRiser().getSettings();
            s.fxEnabled = false;
            processor_.getAtmosRiser().setSettings(s, true);
            processor_.getAtmosRiser().rebuildRiser(processor_.getCurrentBpm());
            syncFromProcessor();
        };
        addAndMakeVisible(rawBtn_);

        fxBtn_.setButtonText("FX");
        fxBtn_.onClick = [this]
        {
            auto s = processor_.getAtmosRiser().getSettings();
            s.fxEnabled = true;
            processor_.getAtmosRiser().setSettings(s, true);
            processor_.getAtmosRiser().rebuildRiser(processor_.getCurrentBpm());
            syncFromProcessor();
        };
        addAndMakeVisible(fxBtn_);

        // Giant center knob
        giantKnob_.onLengthChanged = [this](int newLenIdx)
        {
            auto s = processor_.getAtmosRiser().getSettings();
            s.lengthIdx = newLenIdx;
            processor_.getAtmosRiser().setSettings(s, true);
            processor_.getAtmosRiser().rebuildRiser(processor_.getCurrentBpm());
            syncFromProcessor();
        };
        addAndMakeVisible(giantKnob_);

        // Bottom 3 FX toggle buttons + floating popovers
        phoneBtn_.setButtonText("PHONE");
        phoneBtn_.onClick = [this] { handleFxButtonClick(0); };
        addAndMakeVisible(phoneBtn_);

        chorusBtn_.setButtonText("CHORUS");
        chorusBtn_.onClick = [this] { handleFxButtonClick(1); };
        addAndMakeVisible(chorusBtn_);

        tremoloBtn_.setButtonText("TREMOLO");
        tremoloBtn_.onClick = [this] { handleFxButtonClick(2); };
        addAndMakeVisible(tremoloBtn_);

        phonePopover_.onValuesChanged = [this]
        {
            auto s = processor_.getAtmosRiser().getSettings();
            s.phoneMix = phonePopover_.getTopValue();
            s.phoneDrive = phonePopover_.getBottomValue();
            s.phoneEnabled = true;
            s.fxEnabled = true;
            processor_.getAtmosRiser().setSettings(s, true);
            processor_.getAtmosRiser().rebuildRiser(processor_.getCurrentBpm());
            syncFromProcessor();
        };
        chorusPopover_.onValuesChanged = [this]
        {
            auto s = processor_.getAtmosRiser().getSettings();
            s.chorusMix = chorusPopover_.getTopValue();
            s.chorusDepth = chorusPopover_.getBottomValue();
            s.chorusEnabled = true;
            s.fxEnabled = true;
            processor_.getAtmosRiser().setSettings(s, true);
            processor_.getAtmosRiser().rebuildRiser(processor_.getCurrentBpm());
            syncFromProcessor();
        };
        tremoloPopover_.onValuesChanged = [this]
        {
            auto s = processor_.getAtmosRiser().getSettings();
            s.tremoloMix = tremoloPopover_.getTopValue();
            s.tremoloTimingIdx = juce::roundToInt(tremoloPopover_.getBottomValue());
            s.tremoloEnabled = true;
            s.fxEnabled = true;
            processor_.getAtmosRiser().setSettings(s, true);
            processor_.getAtmosRiser().rebuildRiser(processor_.getCurrentBpm());
            syncFromProcessor();
        };

        addChildComponent(phonePopover_);
        addChildComponent(chorusPopover_);
        addChildComponent(tremoloPopover_);

        syncFromProcessor();
    }

    std::function<void(const juce::String&, bool isError)> onToast;

    void onActivated()
    {
        auto& r = processor_.getAtmosRiser();
        if (!r.hasSourceAudio() && processor_.getAudioStore().hasAudio())
            r.setSourceFromStore(processor_.getAudioStore(), processor_.getCurrentBpm(), true);
        syncFromProcessor();
    }

    void tickUpdate()
    {
        const uint32_t ver = processor_.getAtmosRiser().getRenderVersion();
        if (ver != lastRenderVer_)
        {
            lastRenderVer_ = ver;
            syncFromProcessor();
        }
        if (processor_.getAtmosRiser().isListening() || processor_.getAtmosRiser().isCapturing())
            waveformBox_.repaint();
        refreshButtons();
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        // Clicking empty panel space dismisses open FX popovers
        if (openPopover_ != -1)
        {
            openPopover_ = -1;
            updatePopoverVisibility();
        }
    }

    void resized() override
    {
        const int w = getWidth();
        const int h = getHeight();
        const int centerW = juce::jmin(920, w - 40);
        const int leftX = (w - centerW) / 2;

        // Top toolbar inside AtmosRiser panel
        const int ty = 18;
        presetBox_.setBounds(leftX + 210, ty, 220, 28);
        prevPresetBtn_.setBounds(presetBox_.getX() - 32, ty, 28, 28);
        nextPresetBtn_.setBounds(presetBox_.getRight() + 4, ty, 28, 28);

        resetBtn_.setBounds(leftX + centerW - 76, ty, 76, 28);
        grabTimelineBtn_.setBounds(resetBtn_.getX() - 128, ty, 120, 28);

        // Glowing purple waveform display
        const int waveY = 68;
        const int waveH = juce::jlimit(110, 165, h / 4);
        waveformBox_.setBounds(leftX, waveY, centerW, waveH);

        // Transport strip directly below waveform
        const int ctrlY = waveY + waveH + 16;
        listenBtn_.setBounds(leftX, ctrlY, 96, 30);
        loopBtn_.setBounds(leftX + 104, ctrlY, 76, 30);

        fxBtn_.setBounds(leftX + centerW - 58, ctrlY, 58, 30);
        rawBtn_.setBounds(fxBtn_.getX() - 62, ctrlY, 58, 30);

        // Bottom 3 FX toggle buttons
        const int botY = h - 62;
        const int btnW = 128;
        const int gap = 18;
        const int groupW = btnW * 3 + gap * 2;
        const int gx = (w - groupW) / 2;

        phoneBtn_.setBounds(gx, botY, btnW, 34);
        chorusBtn_.setBounds(gx + btnW + gap, botY, btnW, 34);
        tremoloBtn_.setBounds(gx + (btnW + gap) * 2, botY, btnW, 34);

        // Floating popover cards positioned cleanly above their buttons
        phonePopover_.setBounds(phoneBtn_.getX() - 32, botY - 122, 192, 114);
        chorusPopover_.setBounds(chorusBtn_.getX() - 32, botY - 122, 192, 114);
        tremoloPopover_.setBounds(tremoloBtn_.getX() - 32, botY - 122, 192, 114);

        // Giant center knob occupying middle space
        const int knobTop = ctrlY + 38;
        const int knobH = juce::jmax(180, botY - knobTop - 16);
        giantKnob_.setBounds((w - 300) / 2, knobTop, 300, knobH);
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();

        // Matte-dark brushed studio chassis
        juce::ColourGradient bgGrad(juce::Colour(0xFF1F2128), 0.0f, 0.0f,
                                    juce::Colour(0xFF121318), 0.0f, bounds.getHeight(), false);
        g.setGradientFill(bgGrad);
        g.fillRoundedRectangle(bounds, 12.0f);
        g.setColour(Palette::borderSubtle);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 12.0f, 1.0f);

        // Subtle studio corner rivets
        auto drawRivet = [&](float rx, float ry)
        {
            g.setColour(juce::Colour(0xFF2B2E39));
            g.fillEllipse(rx - 4.0f, ry - 4.0f, 8.0f, 8.0f);
            g.setColour(juce::Colour(0xFF0E0F14));
            g.fillEllipse(rx - 1.8f, ry - 1.8f, 3.6f, 3.6f);
        };
        drawRivet(16.0f, 16.0f);
        drawRivet(bounds.getWidth() - 16.0f, 16.0f);
        drawRivet(16.0f, bounds.getHeight() - 16.0f);
        drawRivet(bounds.getWidth() - 16.0f, bounds.getHeight() - 16.0f);

        // Title wordmark: ATMOSRISER
        const int centerW = juce::jmin(920, getWidth() - 40);
        const int leftX = (getWidth() - centerW) / 2;
        g.setColour(juce::Colour(0xFF7B7EFF));
        g.fillEllipse(static_cast<float>(leftX), 26.0f, 12.0f, 12.0f);
        g.setColour(Palette::textPrimary);
        g.setFont(makeFont(16.0f, true));
        g.drawText("ATMOS", leftX + 18, 18, 68, 28, juce::Justification::centredLeft);
        g.setColour(Palette::textMuted);
        g.drawText("RISER", leftX + 80, 18, 70, 28, juce::Justification::centredLeft);

        // Subtle active source label under waveform right side
        auto srcLabel = processor_.getAtmosRiser().getSourceLabel();
        if (srcLabel.isEmpty())
            srcLabel = "Waiting for vocal input...";
        g.setColour(Palette::textDim);
        g.setFont(makeFont(10.5f, false));
        g.drawText(srcLabel + "  |  " + juce::String(processor_.getCurrentBpm(), 0) + " BPM",
                   leftX + 190, waveformBox_.getBottom() + 18,
                   centerW - 330, 24, juce::Justification::centred);
    }

private:
    void stepPreset(int dir)
    {
        const int total = static_cast<int>(dsp::getAtmosRiserPresets().size());
        int cur = presetBox_.getSelectedId() - 1;
        cur = (cur + dir + total) % total;
        presetBox_.setSelectedId(cur + 1, juce::dontSendNotification);
        applyPreset(cur);
    }

    void applyPreset(int idx)
    {
        const auto& presets = dsp::getAtmosRiserPresets();
        const auto s = presets[static_cast<size_t>(juce::jlimit(0, static_cast<int>(presets.size()) - 1, idx))].settings;
        processor_.getAtmosRiser().setSettings(s, true);
        processor_.getAtmosRiser().rebuildRiser(processor_.getCurrentBpm());
        syncFromProcessor();
    }

    void handleFxButtonClick(int idx)
    {
        auto s = processor_.getAtmosRiser().getSettings();
        if (openPopover_ == idx)
        {
            // Toggle FX on/off when clicking again
            if (idx == 0) s.phoneEnabled = !s.phoneEnabled;
            if (idx == 1) s.chorusEnabled = !s.chorusEnabled;
            if (idx == 2) s.tremoloEnabled = !s.tremoloEnabled;
            openPopover_ = -1;
        }
        else
        {
            if (idx == 0) s.phoneEnabled = true;
            if (idx == 1) s.chorusEnabled = true;
            if (idx == 2) s.tremoloEnabled = true;
            s.fxEnabled = true;
            openPopover_ = idx;
        }
        processor_.getAtmosRiser().setSettings(s, true);
        processor_.getAtmosRiser().rebuildRiser(processor_.getCurrentBpm());
        syncFromProcessor();
        updatePopoverVisibility();
    }

    void updatePopoverVisibility()
    {
        phonePopover_.setVisible(openPopover_ == 0);
        chorusPopover_.setVisible(openPopover_ == 1);
        tremoloPopover_.setVisible(openPopover_ == 2);
        if (openPopover_ == 0) phonePopover_.toFront(false);
        if (openPopover_ == 1) chorusPopover_.toFront(false);
        if (openPopover_ == 2) tremoloPopover_.toFront(false);
    }

    void refreshButtons()
    {
        auto& r = processor_.getAtmosRiser();
        const auto s = r.getSettings();

        const bool listening = r.isListening();
        listenBtn_.setToggleState(listening, juce::dontSendNotification);
        listenBtn_.setButtonText(listening ? "STOP" : "LISTEN");
        listenBtn_.setColour(juce::TextButton::buttonColourId,
                             listening ? juce::Colour(0xFF3E68FF) : Palette::bgCard);
        listenBtn_.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFF5B80FF));

        const bool looping = r.isLooping();
        loopBtn_.setToggleState(looping, juce::dontSendNotification);
        loopBtn_.setColour(juce::TextButton::buttonColourId,
                           looping ? juce::Colour(0xFF285BFF) : Palette::bgCard);
        loopBtn_.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFF4CA8FF));

        rawBtn_.setToggleState(!s.fxEnabled, juce::dontSendNotification);
        rawBtn_.setColour(juce::TextButton::buttonColourId,
                          !s.fxEnabled ? juce::Colour(0xFF4B4F63) : Palette::bgCard);
        rawBtn_.setColour(juce::TextButton::buttonOnColourId, Palette::borderBright);

        fxBtn_.setToggleState(s.fxEnabled, juce::dontSendNotification);
        fxBtn_.setColour(juce::TextButton::buttonColourId,
                         s.fxEnabled ? juce::Colour(0xFF5E60FF) : Palette::bgCard);
        fxBtn_.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFF8B8FFF));

        auto styleFx = [](juce::TextButton& b, bool on, juce::Colour col)
        {
            b.setToggleState(on, juce::dontSendNotification);
            b.setColour(juce::TextButton::buttonColourId, on ? col.withAlpha(0.26f) : Palette::bgCard);
            b.setColour(juce::TextButton::buttonOnColourId, col);
            b.setColour(juce::TextButton::textColourOffId, on ? col.brighter(0.35f) : Palette::textMuted);
        };
        styleFx(phoneBtn_,   s.phoneEnabled,   juce::Colour(0xFF4CA8FF));
        styleFx(chorusBtn_,  s.chorusEnabled,  juce::Colour(0xFF8C52FF));
        styleFx(tremoloBtn_, s.tremoloEnabled, juce::Colour(0xFFF59B28));
    }

    void syncFromProcessor()
    {
        const auto s = processor_.getAtmosRiser().getSettings();
        giantKnob_.setLengthIdx(s.lengthIdx);
        phonePopover_.setValues(s.phoneMix, s.phoneDrive);
        chorusPopover_.setValues(s.chorusMix, s.chorusDepth);
        tremoloPopover_.setValues(s.tremoloMix, static_cast<float>(s.tremoloTimingIdx));
        waveformBox_.refreshPeaks();
        refreshButtons();
        repaint();
    }

    void handleDragOut()
    {
        auto& r = processor_.getAtmosRiser();
        const double bpm = processor_.getCurrentBpm();
        const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                 .getChildFile("EffectizExports");
        tempDir.createDirectory();
        const auto outWav = tempDir.getChildFile(r.buildSuggestedFilename(bpm));

        juce::String err;
        if (!r.exportRiserWav(outWav, bpm, err))
        {
            if (onToast) onToast(err, true);
            return;
        }
        if (onToast) onToast("Dragging riser WAV to DAW...", false);
        juce::DragAndDropContainer::performExternalDragDropOfFiles({ outWav.getFullPathName() }, false);
    }

    EffectizAudioProcessor& processor_;
    uint32_t lastRenderVer_ = 0;
    int openPopover_ = -1; // -1 none, 0 phone, 1 chorus, 2 tremolo

    juce::TextButton prevPresetBtn_, nextPresetBtn_, grabTimelineBtn_, resetBtn_;
    juce::ComboBox presetBox_;
    RiserWaveformBox waveformBox_;
    juce::TextButton listenBtn_, loopBtn_, rawBtn_, fxBtn_;
    AtmosGiantKnob giantKnob_;
    juce::TextButton phoneBtn_, chorusBtn_, tremoloBtn_;
    FxPopoverCard phonePopover_, chorusPopover_, tremoloPopover_;
};

} // namespace effectiz::ui
