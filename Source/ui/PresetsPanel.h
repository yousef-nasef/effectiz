#pragma once

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "EffectizLookAndFeel.h"
#include <vector>

namespace effectiz::ui
{

class PresetsPanel : public juce::Component
{
public:
    explicit PresetsPanel(EffectizAudioProcessor& proc)
        : processor_(proc)
    {
        viewport_.setViewedComponent(&listContent_, false);
        viewport_.setScrollBarsShown(true, false);
        viewport_.getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, Palette::borderBright);
        addAndMakeVisible(viewport_);

        throwFeedbackSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
        throwFeedbackSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        throwFeedbackSlider_.setColour(juce::Slider::trackColourId, getFxColour(FxType::Throw));
        throwFeedbackSlider_.setTooltip("Throw Delay Feedback (0% - 90%) — DAW automatable!");
        throwFeedbackSlider_.onValueChange = [this] { repaint(); };
        addAndMakeVisible(throwFeedbackSlider_);

        throwFeedbackAttachment_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor_.getAPVTS(), "throw_feedback", throwFeedbackSlider_);

        saveButton_.setButtonText("+ SAVE CURRENT");
        saveButton_.setColour(juce::TextButton::buttonColourId, Palette::bgCard);
        saveButton_.setTooltip("Save current settings as a custom favorite preset");
        saveButton_.onClick = [this] { promptSaveUserPreset(); };
        addAndMakeVisible(saveButton_);

        rebuildForSelectedFx();
    }

    std::function<void()> onPresetChanged;

    void refreshForFxChange()
    {
        const auto fx = processor_.getSelectedFx();
        if (fx != lastFx_)
        {
            lastFx_ = fx;
            activeCategoryIdx_ = 0;
        }
        rebuildForSelectedFx();
    }

    void resized() override
    {
        layoutChildren();
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        g.setColour(Palette::bgPanel);
        g.fillRoundedRectangle(bounds, 10.0f);
        g.setColour(Palette::borderSubtle);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 10.0f, 1.0f);

        const auto fx = processor_.getSelectedFx();
        const auto accent = getFxColour(fx);

        // Header: PRESETS + colored badge
        g.setColour(Palette::textPrimary);
        g.setFont(makeFont(12.5f, true));
        g.drawText("PRESETS", 14, 12, 72, 22, juce::Justification::centredLeft);

        const juce::String badgeText = getFxName(fx);
        const auto badgeRect = juce::Rectangle<float>(84.0f, 13.0f, 76.0f, 20.0f);
        g.setColour(accent.withAlpha(0.18f));
        g.fillRoundedRectangle(badgeRect, 10.0f);
        g.setColour(accent.withAlpha(0.65f));
        g.drawRoundedRectangle(badgeRect, 10.0f, 1.0f);
        g.setColour(accent);
        g.setFont(makeFont(9.5f, true));
        g.drawText(badgeText, badgeRect.toNearestInt(), juce::Justification::centred);

        // Count tag on top right
        const int count = static_cast<int>(processor_.getPresetLibrary().getPresets(fx).size());
        g.setColour(Palette::textDim);
        g.setFont(makeFont(9.5f, true));
        g.drawText(juce::String(count), getWidth() - 38, 12, 26, 22, juce::Justification::centredRight);

        // If Throw CLASSIC matrix is active, draw row/column labels
        if (showingThrowMatrix())
        {
            g.setColour(Palette::textMuted);
            g.setFont(makeFont(8.5f, true));
            for (int c = 0; c < 6; ++c)
            {
                const int cx = matrixLeft_ + c * (matrixCellW_ + matrixGap_);
                g.drawText(getThrowStyleLabel(c), cx, matrixTop_ - 17, matrixCellW_, 14,
                           juce::Justification::centred);
            }
            for (int r = 0; r < 4; ++r)
            {
                const int ry = matrixTop_ + r * (matrixCellH_ + matrixGap_);
                g.drawText(getThrowTimeLabel(r), 10, ry, 34, matrixCellH_,
                           juce::Justification::centredRight);
            }

            g.setColour(Palette::textDim);
            g.setFont(makeFont(10.0f, false));
            const auto selectedText = juce::String("Active: ")
                + getThrowTimeLabel(processor_.getThrowTimeIdx()) + "  "
                + getThrowStyleLabel(processor_.getThrowStyleIdx());
            g.drawText(selectedText, 14, matrixTop_ + 4 * (matrixCellH_ + matrixGap_) + 6,
                       getWidth() - 28, 18, juce::Justification::centred);
        }

        // Sleek Throw FEEDBACK control card directly above + SAVE CURRENT
        if (fx == FxType::Throw)
        {
            const auto cardRect = throwFeedbackCardRect_.toFloat();
            g.setColour(Palette::bgCard);
            g.fillRoundedRectangle(cardRect, 8.0f);
            g.setColour(getFxColour(FxType::Throw).withAlpha(0.55f));
            g.drawRoundedRectangle(cardRect.reduced(0.5f), 8.0f, 1.0f);

            g.setColour(getFxColour(FxType::Throw));
            g.setFont(makeFont(10.0f, true));
            g.drawText("FEEDBACK", throwFeedbackCardRect_.getX() + 10, throwFeedbackCardRect_.getY() + 6,
                       90, 14, juce::Justification::centredLeft);

            const int fbPct = juce::roundToInt(throwFeedbackSlider_.getValue() * 100.0);
            g.setColour(Palette::textPrimary);
            g.setFont(makeFont(10.5f, true));
            g.drawText(juce::String(fbPct) + "%",
                       throwFeedbackCardRect_.getRight() - 50, throwFeedbackCardRect_.getY() + 6,
                       40, 14, juce::Justification::centredRight);
        }
    }

private:
    bool showingThrowMatrix() const noexcept
    {
        return processor_.getSelectedFx() == FxType::Throw && activeCategoryIdx_ == 0;
    }

    void rebuildForSelectedFx()
    {
        for (auto* b : categoryButtons_) removeChildComponent(b);
        categoryButtons_.clear();
        for (auto* b : presetButtons_) listContent_.removeChildComponent(b);
        presetButtons_.clear();
        for (auto* b : favButtons_) listContent_.removeChildComponent(b);
        favButtons_.clear();
        for (auto* b : matrixButtons_) removeChildComponent(b);
        matrixButtons_.clear();

        const auto fx = processor_.getSelectedFx();
        const auto accent = getFxColour(fx);
        const auto categories = processor_.getPresetLibrary().getCategories(fx);
        if (activeCategoryIdx_ >= static_cast<int>(categories.size()))
            activeCategoryIdx_ = 0;

        for (int i = 0; i < static_cast<int>(categories.size()); ++i)
        {
            auto* tab = categoryButtons_.add(new juce::TextButton(categories[static_cast<size_t>(i)]));
            const bool isSel = (i == activeCategoryIdx_);
            tab->setToggleState(isSel, juce::dontSendNotification);
            tab->setColour(juce::TextButton::buttonColourId,
                           isSel ? accent.withAlpha(0.24f) : Palette::bgCard);
            tab->setColour(juce::TextButton::buttonOnColourId, accent);
            tab->setColour(juce::TextButton::textColourOffId,
                           isSel ? accent : Palette::textMuted);
            tab->onClick = [this, i]
            {
                activeCategoryIdx_ = i;
                rebuildForSelectedFx();
            };
            addAndMakeVisible(tab);
        }

        if (showingThrowMatrix())
        {
            viewport_.setVisible(false);
            const int selT = processor_.getThrowTimeIdx();
            const int selS = processor_.getThrowStyleIdx();
            for (int r = 0; r < 4; ++r)
            {
                for (int c = 0; c < 6; ++c)
                {
                    auto* cell = matrixButtons_.add(new juce::TextButton(""));
                    const bool isSel = (r == selT && c == selS && processor_.getActivePresetIndex(FxType::Throw) < 100);
                    cell->setToggleState(isSel, juce::dontSendNotification);
                    cell->setColour(juce::TextButton::buttonColourId,
                                    isSel ? accent : Palette::bgCardHover);
                    cell->setColour(juce::TextButton::buttonOnColourId, accent);
                    cell->setTooltip(juce::String(getThrowTimeLabel(r)) + " " + getThrowStyleLabel(c));
                    cell->onClick = [this, r, c]
                    {
                        processor_.setThrowMatrixSelection(r, c);
                        rebuildForSelectedFx();
                        if (onPresetChanged) onPresetChanged();
                    };
                    addAndMakeVisible(cell);
                }
            }
        }
        else
        {
            viewport_.setVisible(true);
            const auto& all = processor_.getPresetLibrary().getPresets(fx);
            const juce::String curCat = categories[static_cast<size_t>(activeCategoryIdx_)];
            const int activeIdx = processor_.getActivePresetIndex(fx);

            for (int i = 0; i < static_cast<int>(all.size()); ++i)
            {
                const auto& entry = all[static_cast<size_t>(i)];
                const bool match = (curCat == "ALL")
                                || (curCat == "FAVS" && entry.isFavorite)
                                || (entry.category == curCat);
                if (!match)
                    continue;

                const int encodedIdx = (fx == FxType::Throw) ? (100 + i) : i;
                const bool isSel = (activeIdx == encodedIdx);

                auto* btn = presetButtons_.add(new juce::TextButton(entry.name));
                btn->setToggleState(isSel, juce::dontSendNotification);
                btn->setColour(juce::TextButton::buttonColourId,
                               isSel ? accent.withAlpha(0.24f) : Palette::bgCard);
                btn->setColour(juce::TextButton::buttonOnColourId, accent);
                btn->setColour(juce::TextButton::textColourOffId,
                               isSel ? juce::Colours::white : Palette::textPrimary);
                btn->onClick = [this, fx, encodedIdx]
                {
                    processor_.setActivePresetIndex(fx, encodedIdx);
                    rebuildForSelectedFx();
                    if (onPresetChanged) onPresetChanged();
                };
                listContent_.addAndMakeVisible(btn);

                auto* star = favButtons_.add(new juce::TextButton(entry.isFavorite ? "*" : "+"));
                star->setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
                star->setColour(juce::TextButton::textColourOffId,
                                entry.isFavorite ? getFxColour(FxType::Stutter) : Palette::textDim);
                star->setTooltip(entry.isFavorite ? "Remove from Favorites" : "Add to Favorites");
                star->onClick = [this, fx, i]
                {
                    processor_.getPresetLibrary().toggleFavorite(fx, i);
                    rebuildForSelectedFx();
                };
                listContent_.addAndMakeVisible(star);
            }
        }

        layoutChildren();
        repaint();
    }

    void layoutChildren()
    {
        const int w = getWidth();
        const int h = getHeight();

        const int tabY = 44;
        const int tabH = 22;
        const int numTabs = categoryButtons_.size();
        if (numTabs > 0)
        {
            const int availW = w - 24;
            const int gap = 4;
            const int tabW = (availW - gap * (numTabs - 1)) / numTabs;
            for (int i = 0; i < numTabs; ++i)
                categoryButtons_[i]->setBounds(12 + i * (tabW + gap), tabY, tabW, tabH);
        }

        saveButton_.setBounds(12, h - 40, w - 24, 28);

        const bool isThrow = (processor_.getSelectedFx() == FxType::Throw);
        throwFeedbackSlider_.setVisible(isThrow);
        int bottomReserve = 48;
        if (isThrow)
        {
            throwFeedbackCardRect_ = { 12, h - 98, w - 24, 50 };
            throwFeedbackSlider_.setBounds(throwFeedbackCardRect_.getX() + 10,
                                           throwFeedbackCardRect_.getY() + 24,
                                           throwFeedbackCardRect_.getWidth() - 20, 20);
            bottomReserve = 106;
        }

        if (showingThrowMatrix())
        {
            matrixLeft_ = 48;
            matrixTop_ = 98;
            matrixGap_ = 5;
            matrixCellW_ = juce::jmax(18, (w - matrixLeft_ - 14 - matrixGap_ * 5) / 6);
            matrixCellH_ = juce::jmax(22, juce::jmin(34, (h - matrixTop_ - bottomReserve - 26) / 4));
            for (int r = 0; r < 4; ++r)
            {
                for (int c = 0; c < 6; ++c)
                {
                    const int idx = r * 6 + c;
                    if (idx < matrixButtons_.size())
                    {
                        matrixButtons_[idx]->setBounds(
                            matrixLeft_ + c * (matrixCellW_ + matrixGap_),
                            matrixTop_ + r * (matrixCellH_ + matrixGap_),
                            matrixCellW_, matrixCellH_);
                    }
                }
            }
        }
        else
        {
            const int vpX = 10;
            const int vpY = 74;
            const int vpW = w - 20;
            const int vpH = juce::jmax(40, h - vpY - bottomReserve);
            viewport_.setBounds(vpX, vpY, vpW, vpH);

            const int contentW = juce::jmax(120, vpW - 10);
            const int gap = 6;
            const int colW = (contentW - gap) / 2;
            const int btnH = 30;
            const int rows = (presetButtons_.size() + 1) / 2;
            const int totalH = juce::jmax(vpH, rows * (btnH + gap) + 4);

            listContent_.setSize(contentW, totalH);
            for (int i = 0; i < presetButtons_.size(); ++i)
            {
                const int row = i / 2;
                const int col = i % 2;
                const int bx = col * (colW + gap);
                const int by = row * (btnH + gap);
                presetButtons_[i]->setBounds(bx, by, colW, btnH);
                favButtons_[i]->setBounds(bx + colW - 22, by + 4, 20, btnH - 8);
            }
        }
    }

    void promptSaveUserPreset()
    {
        const auto fx = processor_.getSelectedFx();
        auto* aw = new juce::AlertWindow("Save Custom Preset",
                                         juce::String("Enter a name for your ") + getFxName(fx) + " preset:",
                                         juce::MessageBoxIconType::NoIcon);
        aw->addTextEditor("name", juce::String(getFxName(fx)) + " Custom");
        aw->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
        aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        aw->enterModalState(true, juce::ModalCallbackFunction::create(
            [this, aw, fx](int result)
            {
                if (result == 1)
                {
                    auto name = aw->getTextEditorContents("name");
                    int srcIdx = processor_.getActivePresetIndex(fx);
                    if (fx == FxType::Throw && srcIdx >= 100) srcIdx -= 100;
                    const int newIdx = processor_.getPresetLibrary().addUserPreset(fx, srcIdx, name);
                    processor_.setActivePresetIndex(fx, fx == FxType::Throw ? (100 + newIdx) : newIdx);
                    rebuildForSelectedFx();
                }
            }), true);
    }

    EffectizAudioProcessor& processor_;
    FxType lastFx_ = FxType::Throw;
    int activeCategoryIdx_ = 0;

    juce::Viewport viewport_;
    juce::Component listContent_;
    juce::OwnedArray<juce::TextButton> categoryButtons_;
    juce::OwnedArray<juce::TextButton> presetButtons_;
    juce::OwnedArray<juce::TextButton> favButtons_;
    juce::OwnedArray<juce::TextButton> matrixButtons_;
    juce::Slider throwFeedbackSlider_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> throwFeedbackAttachment_;
    juce::Rectangle<int> throwFeedbackCardRect_;
    juce::TextButton saveButton_;

    int matrixLeft_ = 48;
    int matrixTop_ = 98;
    int matrixCellW_ = 30;
    int matrixCellH_ = 28;
    int matrixGap_ = 5;
};

} // namespace effectiz::ui
