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

            // Matrix footer hint
            g.setColour(Palette::textDim);
            g.setFont(makeFont(10.0f, false));
            const auto selectedText = juce::String("Active: ")
                + getThrowTimeLabel(processor_.getThrowTimeIdx()) + "  "
                + getThrowStyleLabel(processor_.getThrowStyleIdx());
            g.drawText(selectedText, 14, matrixTop_ + 4 * (matrixCellH_ + matrixGap_) + 8,
                       getWidth() - 28, 18, juce::Justification::centred);
        }
    }

private:
    bool showingThrowMatrix() const noexcept
    {
        return processor_.getSelectedFx() == FxType::Throw && activeCategoryIdx_ == 0;
    }

    void rebuildForSelectedFx()
    {
        // Clear old dynamic buttons
        for (auto* b : categoryButtons_) removeChildComponent(b);
        categoryButtons_.clear();
        for (auto* b : presetButtons_) removeChildComponent(b);
        presetButtons_.clear();
        for (auto* b : favButtons_) removeChildComponent(b);
        favButtons_.clear();
        for (auto* b : matrixButtons_) removeChildComponent(b);
        matrixButtons_.clear();
        presetIndices_.clear();

        const auto fx = processor_.getSelectedFx();
        const auto accent = getFxColour(fx);
        const auto categories = processor_.getPresetLibrary().getCategories(fx);
        if (activeCategoryIdx_ >= static_cast<int>(categories.size()))
            activeCategoryIdx_ = 0;

        // Build category tab buttons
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
            // Interactive 4x6 Throw Matrix (Time x Style)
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
                addAndMakeVisible(btn);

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
                addAndMakeVisible(star);

                presetIndices_.push_back(i);
            }
        }

        layoutChildren();
        repaint();
    }

    void layoutChildren()
    {
        const int w = getWidth();
        const int h = getHeight();

        // Category tabs row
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

        // Save button pinned at bottom
        saveButton_.setBounds(12, h - 40, w - 24, 28);

        if (showingThrowMatrix())
        {
            matrixLeft_ = 48;
            matrixTop_ = 98;
            matrixGap_ = 5;
            matrixCellW_ = juce::jmax(18, (w - matrixLeft_ - 14 - matrixGap_ * 5) / 6);
            matrixCellH_ = juce::jmax(22, juce::jmin(34, (h - matrixTop_ - 90) / 4));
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
            const int startY = 78;
            const int gap = 6;
            const int colW = (w - 24 - gap) / 2;
            const int btnH = 30;
            for (int i = 0; i < presetButtons_.size(); ++i)
            {
                const int row = i / 2;
                const int col = i % 2;
                const int bx = 12 + col * (colW + gap);
                const int by = startY + row * (btnH + gap);
                if (by + btnH > h - 48)
                {
                    presetButtons_[i]->setVisible(false);
                    favButtons_[i]->setVisible(false);
                    continue;
                }
                presetButtons_[i]->setVisible(true);
                favButtons_[i]->setVisible(true);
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

    juce::OwnedArray<juce::TextButton> categoryButtons_;
    juce::OwnedArray<juce::TextButton> presetButtons_;
    juce::OwnedArray<juce::TextButton> favButtons_;
    juce::OwnedArray<juce::TextButton> matrixButtons_;
    std::vector<int> presetIndices_;
    juce::TextButton saveButton_;

    int matrixLeft_ = 48;
    int matrixTop_ = 98;
    int matrixCellW_ = 30;
    int matrixCellH_ = 28;
    int matrixGap_ = 5;
};

} // namespace effectiz::ui
