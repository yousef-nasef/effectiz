#include "PluginEditor.h"

EffectizAudioProcessorEditor::EffectizAudioProcessorEditor(EffectizAudioProcessor& p)
    : AudioProcessorEditor(&p),
      audioProcessor_(p),
      headerBar_(p),
      waveformCanvas_(p),
      presetsPanel_(p),
      fxDock_(p),
      atmosRiserView_(p)
{
    setLookAndFeel(&lookAndFeel_);

    headerBar_.onImportClicked = [this] { openImportAudioDialog(); };
    headerBar_.onClearAudioClicked = [this]
    {
        audioProcessor_.clearAudio();
        showToast("Audio cleared — ready for live DAW capture.");
    };
    headerBar_.onTabChanged = [this](int tabIdx)
    {
        activeTab_ = tabIdx;
        const bool showDraw = (activeTab_ == 0);
        waveformCanvas_.setVisible(showDraw);
        presetsPanel_.setVisible(showDraw);
        fxDock_.setVisible(showDraw);
        atmosRiserView_.setVisible(!showDraw);
        if (!showDraw)
            atmosRiserView_.onActivated();
        resized();
    };

    atmosRiserView_.onToast = [this](const juce::String& msg, bool err)
    {
        showToast(msg, err);
    };

    waveformCanvas_.onRegionsChanged = [this]
    {
        fxDock_.refreshState();
        waveformCanvas_.refreshToolbar();
    };
    waveformCanvas_.onExportWavClicked = [this] { openExportWavDialog(); };
    waveformCanvas_.onStartDragOutToDaw = [this] { handleDragOutToDaw(); };
    waveformCanvas_.onFileDropped = [this](const juce::File& f)
    {
        juce::String err;
        if (audioProcessor_.loadAudioFile(f, err))
            showToast("Loaded: " + f.getFileName());
        else
            showToast(err, true);
    };

    fxDock_.onFxSelected = [this](effectiz::FxType)
    {
        presetsPanel_.refreshForFxChange();
        waveformCanvas_.refreshToolbar();
        waveformCanvas_.repaint();
    };

    presetsPanel_.onPresetChanged = [this]
    {
        waveformCanvas_.repaint();
    };

    addAndMakeVisible(headerBar_);
    addAndMakeVisible(waveformCanvas_);
    addAndMakeVisible(presetsPanel_);
    addAndMakeVisible(fxDock_);
    addChildComponent(atmosRiserView_);

    setWantsKeyboardFocus(true);
    setResizable(true, true);
    setResizeLimits(980, 600, 1920, 1080);
    setSize(1180, 700);

    startTimerHz(60);
}

EffectizAudioProcessorEditor::~EffectizAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void EffectizAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(effectiz::ui::Palette::bgRoot);

    if (toastFramesLeft_ > 0 && toastMessage_.isNotEmpty())
    {
        const int tw = juce::jmin(getWidth() - 40, static_cast<int>(toastMessage_.length() * 7.2f) + 34);
        const auto rect = juce::Rectangle<float>((getWidth() - tw) * 0.5f, 56.0f, static_cast<float>(tw), 30.0f);
        const auto accent = toastError_ ? effectiz::getFxColour(effectiz::FxType::Throw)
                                        : effectiz::getFxColour(effectiz::FxType::Riser);
        g.setColour(effectiz::ui::Palette::bgCard.withAlpha(0.95f));
        g.fillRoundedRectangle(rect, 15.0f);
        g.setColour(accent);
        g.drawRoundedRectangle(rect, 15.0f, 1.4f);
        g.setColour(effectiz::ui::Palette::textPrimary);
        g.setFont(effectiz::ui::makeFont(11.5f, true));
        g.drawText(toastMessage_, rect.toNearestInt(), juce::Justification::centred, true);
    }
}

void EffectizAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();
    headerBar_.setBounds(area.removeFromTop(48));

    area.reduce(10, 10);
    atmosRiserView_.setBounds(area);

    fxDock_.setBounds(area.removeFromBottom(116));
    area.removeFromBottom(10);

    const int presetsW = juce::jlimit(250, 320, static_cast<int>(area.getWidth() * 0.24f));
    presetsPanel_.setBounds(area.removeFromRight(presetsW));
    area.removeFromRight(10);

    waveformCanvas_.setBounds(area);
}

bool EffectizAudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey)
    {
        if (activeTab_ == 1)
        {
            auto& r = audioProcessor_.getAtmosRiser();
            if (!r.hasRenderedRiser())
                r.setSourceFromStore(audioProcessor_.getAudioStore(), audioProcessor_.getCurrentBpm(), true);
            r.setListening(!r.isListening());
            atmosRiserView_.tickUpdate();
        }
        else
        {
            waveformCanvas_.togglePreviewFromView();
        }
        return true;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        const uint32_t selId = waveformCanvas_.getSelectedRegionId();
        if (selId != 0 && audioProcessor_.deleteRegion(selId))
        {
            waveformCanvas_.clearSelection();
            fxDock_.refreshState();
            waveformCanvas_.refreshToolbar();
            return true;
        }
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'Z')
    {
        if (key.getModifiers().isShiftDown())
            audioProcessor_.redo();
        else
            audioProcessor_.undo();
        fxDock_.refreshState();
        waveformCanvas_.refreshToolbar();
        waveformCanvas_.repaint();
        return true;
    }
    if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'Y')
    {
        audioProcessor_.redo();
        fxDock_.refreshState();
        waveformCanvas_.refreshToolbar();
        waveformCanvas_.repaint();
        return true;
    }
    if (key.getTextCharacter() == '1') { audioProcessor_.setActiveTool(effectiz::CanvasTool::Draw);   waveformCanvas_.refreshToolbar(); return true; }
    if (key.getTextCharacter() == '2') { audioProcessor_.setActiveTool(effectiz::CanvasTool::Select); waveformCanvas_.refreshToolbar(); return true; }
    if (key.getTextCharacter() == '3') { audioProcessor_.setActiveTool(effectiz::CanvasTool::Erase);  waveformCanvas_.refreshToolbar(); return true; }
    if (key.getTextCharacter() == '4') { audioProcessor_.setActiveTool(effectiz::CanvasTool::Hand);   waveformCanvas_.refreshToolbar(); return true; }

    return false;
}

void EffectizAudioProcessorEditor::timerCallback()
{
    // Rebuild true lookahead reverse-reverb cache safely off audio thread
    audioProcessor_.serviceBackgroundTasks();

    headerBar_.setMeterLevels(audioProcessor_.getMeterL(), audioProcessor_.getMeterR());

    const uint32_t wv = audioProcessor_.getAudioStore().getWaveformVersion();
    const uint32_t uv = audioProcessor_.getUiStateVersion();
    if (wv != lastWaveVersion_ || uv != lastUiStateVersion_)
    {
        lastWaveVersion_ = wv;
        lastUiStateVersion_ = uv;
        fxDock_.refreshState();
        waveformCanvas_.refreshToolbar();
    }

    const bool nowPlaying = audioProcessor_.isDawPlaying() || audioProcessor_.isPreviewPlaying();
    if (nowPlaying != lastPlayingState_)
    {
        lastPlayingState_ = nowPlaying;
        waveformCanvas_.refreshToolbar();
    }

    if (nowPlaying || toastFramesLeft_ > 0)
        waveformCanvas_.repaint();

    if (activeTab_ == 1 || audioProcessor_.getAtmosRiser().isListening())
        atmosRiserView_.tickUpdate();

    if (toastFramesLeft_ > 0)
    {
        if (--toastFramesLeft_ == 0)
            repaint();
    }
}

void EffectizAudioProcessorEditor::openImportAudioDialog()
{
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Import Vocal Audio",
        juce::File::getSpecialLocation(juce::File::userMusicDirectory),
        "*.wav;*.mp3;*.aiff;*.aif;*.flac;*.ogg;*.m4a");

    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode
                                  | juce::FileBrowserComponent::canSelectFiles,
                              [this](const juce::FileChooser& fc)
                              {
                                  const auto file = fc.getResult();
                                  if (file.existsAsFile())
                                  {
                                      juce::String err;
                                      if (audioProcessor_.loadAudioFile(file, err))
                                          showToast("Loaded: " + file.getFileName());
                                      else
                                          showToast(err, true);
                                  }
                              });
}

void EffectizAudioProcessorEditor::openExportWavDialog()
{
    if (!audioProcessor_.getAudioStore().hasAudio())
    {
        showToast("Load audio or play through DAW first before exporting.", true);
        return;
    }

    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Export Processed Vocal (24-bit WAV)",
        juce::File::getSpecialLocation(juce::File::userDesktopDirectory)
            .getChildFile("Effectiz_Render.wav"),
        "*.wav");

    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this](const juce::FileChooser& fc)
                              {
                                  auto file = fc.getResult();
                                  if (file != juce::File{})
                                  {
                                      if (!file.hasFileExtension(".wav"))
                                          file = file.withFileExtension(".wav");
                                      juce::String err;
                                      if (audioProcessor_.exportProcessedWav(file, err))
                                          showToast("Exported: " + file.getFileName());
                                      else
                                          showToast(err, true);
                                  }
                              });
}

void EffectizAudioProcessorEditor::handleDragOutToDaw()
{
    if (!audioProcessor_.getAudioStore().hasAudio())
    {
        showToast("Load audio or capture from DAW first!", true);
        return;
    }

    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("EffectizExports");
    tempDir.createDirectory();
    const auto tempWav = tempDir.getChildFile("Effectiz_" + juce::String(juce::Time::currentTimeMillis()) + ".wav");

    juce::String err;
    if (!audioProcessor_.exportProcessedWav(tempWav, err))
    {
        showToast(err, true);
        return;
    }

    showToast("Dragging rendered WAV to DAW...");
    juce::DragAndDropContainer::performExternalDragDropOfFiles({ tempWav.getFullPathName() }, false);
}

void EffectizAudioProcessorEditor::showToast(const juce::String& message, bool isError)
{
    toastMessage_ = message;
    toastError_ = isError;
    toastFramesLeft_ = 160; // ~2.6s at 60Hz
    repaint();
}
