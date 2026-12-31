#pragma once

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "EffectizLookAndFeel.h"
#include <cmath>

namespace effectiz::ui
{

class WaveformCanvas : public juce::Component,
                       public juce::FileDragAndDropTarget
{
public:
    explicit WaveformCanvas(EffectizAudioProcessor& proc)
        : processor_(proc)
    {
        auto initToolBtn = [this](juce::TextButton& b, const char* text, CanvasTool tool, const char* tip)
        {
            b.setButtonText(text);
            b.setTooltip(tip);
            b.onClick = [this, tool]
            {
                processor_.setActiveTool(tool);
                refreshToolbar();
            };
            addAndMakeVisible(b);
        };

        initToolBtn(drawBtn_,   "DRAW",   CanvasTool::Draw,   "Draw FX Regions (1)");
        initToolBtn(selectBtn_, "SEL",    CanvasTool::Select, "Select / Move / Resize (2)");
        initToolBtn(eraseBtn_,  "ERASE",  CanvasTool::Erase,  "Erase FX Regions (3)");
        initToolBtn(handBtn_,   "PAN",    CanvasTool::Hand,   "Pan Timeline (4)");

        clearBtn_.setButtonText("CLEAR");
        clearBtn_.setTooltip("Clear all drawn FX regions");
        clearBtn_.onClick = [this]
        {
            processor_.clearAllRegions();
            selectedRegionId_ = 0;
            if (onRegionsChanged) onRegionsChanged();
            repaint();
        };
        addAndMakeVisible(clearBtn_);

        undoBtn_.setButtonText("UNDO");
        undoBtn_.setTooltip("Undo (Ctrl+Z)");
        undoBtn_.onClick = [this]
        {
            processor_.undo();
            if (onRegionsChanged) onRegionsChanged();
            repaint();
        };
        addAndMakeVisible(undoBtn_);

        redoBtn_.setButtonText("REDO");
        redoBtn_.setTooltip("Redo (Ctrl+Y)");
        redoBtn_.onClick = [this]
        {
            processor_.redo();
            if (onRegionsChanged) onRegionsChanged();
            repaint();
        };
        addAndMakeVisible(redoBtn_);

        playBtn_.setButtonText("PLAY");
        playBtn_.setTooltip("Preview Playback (Space)");
        playBtn_.onClick = [this] { togglePreviewFromView(); };
        addAndMakeVisible(playBtn_);

        loopBtn_.setButtonText("LOOP");
        loopBtn_.setTooltip("Toggle Loop Playback");
        loopBtn_.onClick = [this]
        {
            processor_.setPreviewLooping(!processor_.isPreviewLooping());
            refreshToolbar();
        };
        addAndMakeVisible(loopBtn_);

        // TO DAW: drag out directly into FL Studio OR click to save WAV
        toDawBtn_.setButtonText("TO DAW");
        toDawBtn_.setColour(juce::TextButton::buttonColourId, getFxColour(FxType::Reverse).withAlpha(0.24f));
        toDawBtn_.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
        toDawBtn_.setTooltip("Click to export 24-bit WAV, or drag onto FL Studio Playlist!");
        toDawBtn_.onClick = [this]
        {
            if (onExportWavClicked) onExportWavClicked();
        };
        toDawBtn_.addMouseListener(this, false);
        addAndMakeVisible(toDawBtn_);

        snapBtn_.setButtonText("SNAP");
        snapBtn_.setTooltip("Snap drawing & resizing to grid");
        snapBtn_.onClick = [this]
        {
            processor_.setSnapEnabled(!processor_.isSnapEnabled());
            refreshToolbar();
        };
        addAndMakeVisible(snapBtn_);

        snapBox_.addItem("1/16", 1);
        snapBox_.addItem("1/8",  2);
        snapBox_.addItem("1/4",  3);
        snapBox_.addItem("1/2",  4);
        snapBox_.addItem("1 Bar",5);
        snapBox_.setSelectedId(2, juce::dontSendNotification);
        snapBox_.onChange = [this]
        {
            static constexpr double kDivs[5] = { 0.25, 0.5, 1.0, 2.0, 4.0 };
            const int id = juce::jlimit(1, 5, snapBox_.getSelectedId());
            processor_.setSnapBeats(kDivs[id - 1]);
        };
        addAndMakeVisible(snapBox_);

        shapeBox_.addItem("Smooth",    1);
        shapeBox_.addItem("Sharp",     2);
        shapeBox_.addItem("Ramp Up",   3);
        shapeBox_.addItem("Ramp Down", 4);
        shapeBox_.addItem("Bell",      5);
        shapeBox_.setSelectedId(1, juce::dontSendNotification);
        shapeBox_.setTooltip("Envelope shape for newly drawn FX regions");
        shapeBox_.onChange = [this]
        {
            const int idx = juce::jlimit(0, 4, shapeBox_.getSelectedId() - 1);
            processor_.setActiveShape(static_cast<EnvelopeShape>(idx));
        };
        addAndMakeVisible(shapeBox_);

        refreshToolbar();
    }

    ~WaveformCanvas() override
    {
        toDawBtn_.removeMouseListener(this);
    }

    std::function<void()> onRegionsChanged;
    std::function<void()> onExportWavClicked;
    std::function<void(const juce::File&)> onFileDropped;
    std::function<void()> onStartDragOutToDaw;

    uint32_t getSelectedRegionId() const noexcept { return selectedRegionId_; }
    void clearSelection() noexcept { selectedRegionId_ = 0; repaint(); }

    void togglePreviewFromView()
    {
        if (processor_.isPreviewPlaying())
            processor_.setPreviewPlaying(false);
        else
            processor_.startPreviewSmart(viewStartBeat_, viewStartBeat_ + viewLengthBeats_);
        refreshToolbar();
        repaint();
    }

    void refreshToolbar()
    {
        const auto tool = processor_.getActiveTool();
        const auto accent = getFxColour(processor_.getSelectedFx());

        auto styleTool = [&](juce::TextButton& b, CanvasTool t)
        {
            const bool active = (tool == t);
            b.setToggleState(active, juce::dontSendNotification);
            b.setColour(juce::TextButton::buttonColourId, active ? accent.withAlpha(0.32f) : Palette::bgCard);
            b.setColour(juce::TextButton::buttonOnColourId, accent);
            b.setColour(juce::TextButton::textColourOffId, active ? juce::Colours::white : Palette::textMuted);
        };
        styleTool(drawBtn_,   CanvasTool::Draw);
        styleTool(selectBtn_, CanvasTool::Select);
        styleTool(eraseBtn_,  CanvasTool::Erase);
        styleTool(handBtn_,   CanvasTool::Hand);

        const bool playing = processor_.isPreviewPlaying() || processor_.isDawPlaying();
        playBtn_.setToggleState(playing, juce::dontSendNotification);
        playBtn_.setColour(juce::TextButton::buttonColourId,
                           playing ? getFxColour(FxType::Riser).withAlpha(0.30f) : Palette::bgCard);
        playBtn_.setColour(juce::TextButton::buttonOnColourId, getFxColour(FxType::Riser));
        playBtn_.setButtonText(playing ? "STOP" : "PLAY");

        const bool looping = processor_.isPreviewLooping();
        loopBtn_.setToggleState(looping, juce::dontSendNotification);
        loopBtn_.setColour(juce::TextButton::buttonColourId,
                           looping ? getFxColour(FxType::Reverse).withAlpha(0.28f) : Palette::bgCard);
        loopBtn_.setColour(juce::TextButton::buttonOnColourId, getFxColour(FxType::Reverse));

        const bool snapping = processor_.isSnapEnabled();
        snapBtn_.setToggleState(snapping, juce::dontSendNotification);
        snapBtn_.setColour(juce::TextButton::buttonColourId,
                           snapping ? getFxColour(FxType::Stutter).withAlpha(0.24f) : Palette::bgCard);
        snapBtn_.setColour(juce::TextButton::buttonOnColourId, getFxColour(FxType::Stutter));

        undoBtn_.setEnabled(processor_.canUndo());
        redoBtn_.setEnabled(processor_.canRedo());
    }

    // FileDragAndDropTarget overrides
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
        fileDragHover_ = true;
        repaint();
    }

    void fileDragExit(const juce::StringArray&) override
    {
        fileDragHover_ = false;
        repaint();
    }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        fileDragHover_ = false;
        if (!files.isEmpty() && onFileDropped)
            onFileDropped(juce::File(files[0]));
        repaint();
    }

    void resized() override
    {
        const int w = getWidth();
        const int h = getHeight();

        // Top toolbar
        int x = 10;
        const int ty = 8;
        const int th = 26;

        drawBtn_.setBounds(x, ty, 52, th); x += 56;
        selectBtn_.setBounds(x, ty, 44, th); x += 48;
        eraseBtn_.setBounds(x, ty, 54, th); x += 58;
        handBtn_.setBounds(x, ty, 46, th);

        int rx = w - 10;
        shapeBox_.setBounds(rx - 86, ty, 86, th); rx -= 92;
        snapBox_.setBounds(rx - 62, ty, 62, th); rx -= 66;
        snapBtn_.setBounds(rx - 52, ty, 52, th); rx -= 58;
        toDawBtn_.setBounds(rx - 68, ty, 68, th); rx -= 74;
        loopBtn_.setBounds(rx - 50, ty, 50, th); rx -= 54;
        playBtn_.setBounds(rx - 52, ty, 52, th); rx -= 58;
        redoBtn_.setBounds(rx - 50, ty, 50, th); rx -= 54;
        undoBtn_.setBounds(rx - 50, ty, 50, th); rx -= 54;
        clearBtn_.setBounds(rx - 54, ty, 54, th);

        // Compute inner layout regions
        rulerRect_   = { 10, 40, w - 20, 22 };
        minimapRect_ = { 10, h - 42, w - 20, 34 };
        lanesRect_   = { 10, minimapRect_.getY() - 34, w - 20, 28 };
        waveRect_    = { 10, rulerRect_.getBottom(), w - 20,
                         juce::jmax(80, lanesRect_.getY() - rulerRect_.getBottom() - 6) };
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        g.setColour(Palette::bgPanel);
        g.fillRoundedRectangle(bounds, 10.0f);
        g.setColour(Palette::borderSubtle);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 10.0f, 1.0f);

        // Inner canvas background
        g.setColour(Palette::bgCanvas);
        g.fillRoundedRectangle(waveRect_.toFloat(), 6.0f);

        drawRuler(g);
        drawGrid(g);
        drawWaveform(g);
        drawRegions(g);
        drawPreviewGhost(g);
        drawLanes(g);
        drawMinimap(g);
        drawPlayhead(g);

        // File drag-and-drop overlay
        if (fileDragHover_)
        {
            const auto overlay = waveRect_.toFloat().reduced(4.0f);
            g.setColour(getFxColour(FxType::Reverse).withAlpha(0.18f));
            g.fillRoundedRectangle(overlay, 8.0f);
            g.setColour(getFxColour(FxType::Reverse));
            g.drawRoundedRectangle(overlay, 8.0f, 2.5f);
            g.setColour(juce::Colours::white);
            g.setFont(makeFont(18.0f, true));
            g.drawText("DROP VOCAL AUDIO FILE HERE (WAV / MP3 / FLAC / AIFF)",
                       overlay.toNearestInt(), juce::Justification::centred);
        }
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        if (waveRect_.contains(e.getPosition()))
        {
            const auto hit = hitTestRegion(e.getPosition());
            hoveredRegionId_ = hit.regionId;
            if (processor_.getActiveTool() == CanvasTool::Draw)
                setMouseCursor(juce::MouseCursor::CrosshairCursor);
            else if (processor_.getActiveTool() == CanvasTool::Hand)
                setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            else if (hit.edge == HitEdge::Left || hit.edge == HitEdge::Right)
                setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            else if (hit.regionId != 0)
                setMouseCursor(juce::MouseCursor::PointingHandCursor);
            else
                setMouseCursor(juce::MouseCursor::NormalCursor);
            repaint();
        }
        else
        {
            setMouseCursor(juce::MouseCursor::NormalCursor);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        // External drag initiation from TO DAW button
        if (e.eventComponent == &toDawBtn_)
        {
            dragOutStarted_ = false;
            dragOutStartPos_ = e.getPosition();
            return;
        }

        const auto pos = e.getPosition();

        // Right click deletes region under cursor immediately
        if (e.mods.isPopupMenu() && waveRect_.contains(pos))
        {
            const auto hit = hitTestRegion(pos);
            if (hit.regionId != 0)
            {
                processor_.deleteRegion(hit.regionId);
                if (selectedRegionId_ == hit.regionId) selectedRegionId_ = 0;
                if (onRegionsChanged) onRegionsChanged();
                repaint();
            }
            return;
        }

        // Ruler click seeks playhead
        if (rulerRect_.contains(pos))
        {
            dragMode_ = DragMode::Seek;
            processor_.seekToBeat(xToBeat(pos.x));
            repaint();
            return;
        }

        // Minimap click pans view
        if (minimapRect_.contains(pos))
        {
            dragMode_ = DragMode::Minimap;
            panMinimapTo(pos.x);
            return;
        }

        if (!waveRect_.contains(pos))
            return;

        const auto tool = processor_.getActiveTool();
        const auto hit = hitTestRegion(pos);

        // Quick-delete corner button on hovered region
        if (hit.edge == HitEdge::CloseBtn && hit.regionId != 0)
        {
            processor_.deleteRegion(hit.regionId);
            if (selectedRegionId_ == hit.regionId) selectedRegionId_ = 0;
            if (onRegionsChanged) onRegionsChanged();
            repaint();
            return;
        }

        if (tool == CanvasTool::Hand || e.mods.isMiddleButtonDown())
        {
            dragMode_ = DragMode::Pan;
            panAnchorX_ = pos.x;
            panAnchorStartBeat_ = viewStartBeat_;
            return;
        }

        if (tool == CanvasTool::Erase)
        {
            if (hit.regionId != 0)
            {
                processor_.deleteRegion(hit.regionId);
                if (selectedRegionId_ == hit.regionId) selectedRegionId_ = 0;
                if (onRegionsChanged) onRegionsChanged();
                repaint();
            }
            return;
        }

        if (tool == CanvasTool::Select || (hit.edge == HitEdge::Left || hit.edge == HitEdge::Right))
        {
            if (hit.regionId != 0)
            {
                selectedRegionId_ = hit.regionId;
                dragRegionId_ = hit.regionId;
                dragAnchorBeat_ = snapBeat(xToBeat(pos.x));
                for (const auto& r : processor_.getRegions())
                {
                    if (r.id == hit.regionId)
                    {
                        origStartBeat_ = r.startBeat;
                        origEndBeat_ = r.endBeat;
                        break;
                    }
                }
                if (hit.edge == HitEdge::Left)       dragMode_ = DragMode::ResizeLeft;
                else if (hit.edge == HitEdge::Right) dragMode_ = DragMode::ResizeRight;
                else                                 dragMode_ = DragMode::Move;
                repaint();
                return;
            }
            selectedRegionId_ = 0;
            repaint();
            return;
        }

        // Draw tool: start drawing new FX region
        dragMode_ = DragMode::DrawNew;
        drawAnchorBeat_ = snapBeat(xToBeat(pos.x));
        drawCurrentBeat_ = drawAnchorBeat_ + juce::jmax(0.25, processor_.isSnapEnabled() ? processor_.getSnapBeats() : 0.5);
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (e.eventComponent == &toDawBtn_)
        {
            if (!dragOutStarted_ && e.getDistanceFromDragStart() > 6 && onStartDragOutToDaw)
            {
                dragOutStarted_ = true;
                onStartDragOutToDaw();
            }
            return;
        }

        const auto pos = e.getPosition();

        switch (dragMode_)
        {
            case DragMode::Seek:
                processor_.seekToBeat(xToBeat(pos.x));
                repaint();
                break;

            case DragMode::Minimap:
                panMinimapTo(pos.x);
                break;

            case DragMode::Pan:
            {
                const double dxBeats = static_cast<double>(panAnchorX_ - pos.x)
                                     * (viewLengthBeats_ / juce::jmax(1, waveRect_.getWidth()));
                viewStartBeat_ = juce::jmax(0.0, panAnchorStartBeat_ + dxBeats);
                repaint();
                break;
            }

            case DragMode::DrawNew:
                drawCurrentBeat_ = snapBeat(xToBeat(pos.x));
                repaint();
                break;

            case DragMode::Move:
            {
                const double delta = snapBeat(xToBeat(pos.x)) - dragAnchorBeat_;
                const double len = origEndBeat_ - origStartBeat_;
                const double ns = juce::jmax(0.0, origStartBeat_ + delta);
                processor_.updateRegionBounds(dragRegionId_, ns, ns + len, false);
                repaint();
                break;
            }

            case DragMode::ResizeLeft:
            {
                const double ns = juce::jlimit(0.0, origEndBeat_ - 0.125, snapBeat(xToBeat(pos.x)));
                processor_.updateRegionBounds(dragRegionId_, ns, origEndBeat_, false);
                repaint();
                break;
            }

            case DragMode::ResizeRight:
            {
                const double ne = juce::jmax(origStartBeat_ + 0.125, snapBeat(xToBeat(pos.x)));
                processor_.updateRegionBounds(dragRegionId_, origStartBeat_, ne, false);
                repaint();
                break;
            }

            case DragMode::None:
                break;
        }
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.eventComponent == &toDawBtn_)
        {
            dragOutStarted_ = false;
            return;
        }

        if (dragMode_ == DragMode::DrawNew)
        {
            double s = juce::jmin(drawAnchorBeat_, drawCurrentBeat_);
            double en = juce::jmax(drawAnchorBeat_, drawCurrentBeat_);
            if (en - s < 0.125)
                en = s + (processor_.isSnapEnabled() ? processor_.getSnapBeats() : 0.5);
            selectedRegionId_ = processor_.addRegion(processor_.getSelectedFx(), s, en);
            if (onRegionsChanged) onRegionsChanged();
        }
        else if (dragMode_ == DragMode::Move || dragMode_ == DragMode::ResizeLeft || dragMode_ == DragMode::ResizeRight)
        {
            processor_.pushUndoSnapshot();
            if (onRegionsChanged) onRegionsChanged();
        }

        dragMode_ = DragMode::None;
        refreshToolbar();
        repaint();
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (!waveRect_.contains(e.getPosition()) && !minimapRect_.contains(e.getPosition()))
            return;

        if (e.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY))
        {
            const double pan = (std::abs(wheel.deltaX) > 0.001f ? -wheel.deltaX : -wheel.deltaY) * viewLengthBeats_ * 0.25;
            viewStartBeat_ = juce::jmax(0.0, viewStartBeat_ + pan);
        }
        else
        {
            const double anchorBeat = xToBeat(e.position.x);
            const double anchorFrac = (anchorBeat - viewStartBeat_) / juce::jmax(0.5, viewLengthBeats_);
            const double factor = wheel.deltaY > 0 ? 0.80 : 1.25;
            viewLengthBeats_ = juce::jlimit(2.0, 128.0, viewLengthBeats_ * factor);
            viewStartBeat_ = juce::jmax(0.0, anchorBeat - anchorFrac * viewLengthBeats_);
        }
        repaint();
    }

private:
    enum class DragMode { None, Seek, Minimap, Pan, DrawNew, Move, ResizeLeft, ResizeRight };
    enum class HitEdge  { None, Body, Left, Right, CloseBtn };

    struct HitResult
    {
        uint32_t regionId = 0;
        HitEdge edge = HitEdge::None;
    };

    double totalTimelineBeats() const noexcept
    {
        const double audioBeats = processor_.getAudioStore().getTotalDurationBeats(processor_.getCurrentBpm());
        return juce::jmax(32.0, juce::jmax(audioBeats + 4.0, viewStartBeat_ + viewLengthBeats_));
    }

    double xToBeat(double x) const noexcept
    {
        const double frac = (x - waveRect_.getX()) / juce::jmax(1.0, static_cast<double>(waveRect_.getWidth()));
        return juce::jmax(0.0, viewStartBeat_ + frac * viewLengthBeats_);
    }

    float beatToX(double beat) const noexcept
    {
        const double frac = (beat - viewStartBeat_) / juce::jmax(0.25, viewLengthBeats_);
        return static_cast<float>(waveRect_.getX() + frac * waveRect_.getWidth());
    }

    double snapBeat(double beat) const noexcept
    {
        if (!processor_.isSnapEnabled())
            return juce::jmax(0.0, beat);
        const double step = processor_.getSnapBeats();
        return juce::jmax(0.0, std::round(beat / step) * step);
    }

    void panMinimapTo(int x) noexcept
    {
        const double totalB = totalTimelineBeats();
        const double frac = juce::jlimit(0.0, 1.0,
            static_cast<double>(x - minimapRect_.getX()) / juce::jmax(1, minimapRect_.getWidth()));
        viewStartBeat_ = juce::jlimit(0.0, juce::jmax(0.0, totalB - viewLengthBeats_),
                                      frac * totalB - viewLengthBeats_ * 0.5);
        repaint();
    }

    HitResult hitTestRegion(juce::Point<int> p) const noexcept
    {
        const auto& regions = processor_.getRegions();
        // Search in reverse so topmost drawn region wins
        for (int i = static_cast<int>(regions.size()) - 1; i >= 0; --i)
        {
            const auto& r = regions[static_cast<size_t>(i)];
            const float x1 = beatToX(r.startBeat);
            const float x2 = beatToX(r.endBeat);
            if (x2 < waveRect_.getX() || x1 > waveRect_.getRight())
                continue;

            const auto rect = juce::Rectangle<float>(x1, static_cast<float>(waveRect_.getY() + 6),
                                                     juce::jmax(8.0f, x2 - x1),
                                                     static_cast<float>(waveRect_.getHeight() - 12));
            if (rect.expanded(4.0f, 0.0f).contains(p.toFloat()))
            {
                // Close button in top-right corner when hovered
                const auto closeRect = juce::Rectangle<float>(rect.getRight() - 18.0f, rect.getY() + 3.0f, 15.0f, 15.0f);
                if (rect.getWidth() > 28.0f && closeRect.contains(p.toFloat()))
                    return { r.id, HitEdge::CloseBtn };
                if (std::abs(p.x - rect.getX()) <= 6.0f)
                    return { r.id, HitEdge::Left };
                if (std::abs(p.x - rect.getRight()) <= 6.0f)
                    return { r.id, HitEdge::Right };
                return { r.id, HitEdge::Body };
            }
        }
        return {};
    }

    void drawRuler(juce::Graphics& g) const
    {
        g.setColour(Palette::bgHeader);
        g.fillRoundedRectangle(rulerRect_.toFloat(), 4.0f);

        const int firstBar = static_cast<int>(std::floor(viewStartBeat_ / 4.0));
        const int lastBar = static_cast<int>(std::ceil((viewStartBeat_ + viewLengthBeats_) / 4.0));

        g.setFont(makeFont(10.0f, true));
        for (int bar = firstBar; bar <= lastBar; ++bar)
        {
            const float x = beatToX(bar * 4.0);
            if (x >= rulerRect_.getX() && x <= rulerRect_.getRight())
            {
                g.setColour(Palette::borderBright);
                g.drawVerticalLine(static_cast<int>(x), static_cast<float>(rulerRect_.getY() + 8),
                                   static_cast<float>(rulerRect_.getBottom()));
                g.setColour(Palette::textMuted);
                g.drawText(juce::String(bar + 1), static_cast<int>(x + 4), rulerRect_.getY(),
                           36, rulerRect_.getHeight(), juce::Justification::centredLeft);
            }
        }
        // Active loop range highlight along bottom edge of ruler
        if (processor_.isPreviewLooping() && processor_.getAudioStore().hasAudio())
        {
            const float lx1 = juce::jmax(static_cast<float>(rulerRect_.getX()),
                                         beatToX(processor_.getLoopStartBeat()));
            const float lx2 = juce::jmin(static_cast<float>(rulerRect_.getRight()),
                                         beatToX(processor_.getLoopEndBeat()));
            if (lx2 > lx1 + 1.0f)
            {
                g.setColour(getFxColour(FxType::Reverse).withAlpha(0.55f));
                g.fillRect(lx1, static_cast<float>(rulerRect_.getBottom() - 4), lx2 - lx1, 4.0f);
            }
        }
    }

    void drawGrid(juce::Graphics& g) const
    {
        const int firstBeat = static_cast<int>(std::floor(viewStartBeat_));
        const int lastBeat = static_cast<int>(std::ceil(viewStartBeat_ + viewLengthBeats_));

        for (int b = firstBeat; b <= lastBeat; ++b)
        {
            const float x = beatToX(static_cast<double>(b));
            if (x < waveRect_.getX() || x > waveRect_.getRight())
                continue;
            const bool isBar = (b % 4 == 0);
            g.setColour(isBar ? Palette::gridBar : Palette::gridBeat);
            g.drawVerticalLine(static_cast<int>(x), static_cast<float>(waveRect_.getY()),
                               static_cast<float>(waveRect_.getBottom()));
        }

        // Center zero line
        const float midY = waveRect_.getCentreY();
        g.setColour(Palette::gridBar);
        g.drawHorizontalLine(static_cast<int>(midY), static_cast<float>(waveRect_.getX()),
                             static_cast<float>(waveRect_.getRight()));
    }

    void drawWaveform(juce::Graphics& g) const
    {
        const auto& store = processor_.getAudioStore();
        const double bpm = processor_.getCurrentBpm();

        if (!store.hasAudio())
        {
            g.setColour(Palette::textDim);
            g.setFont(makeFont(14.0f, true));
            g.drawText("Drag & drop WAV / MP3 here  —  or press PLAY in FL Studio to auto-capture vocal",
                       waveRect_, juce::Justification::centred);
            return;
        }

        const int w = waveRect_.getWidth();
        const float midY = waveRect_.getCentreY();
        const float maxAmp = waveRect_.getHeight() * 0.44f;
        const int step = 3;

        for (int px = 0; px < w; px += step)
        {
            const double b0 = xToBeat(waveRect_.getX() + px);
            const double b1 = xToBeat(waveRect_.getX() + px + step);
            const int64_t s0 = store.beatToSample(b0, bpm);
            const int64_t s1 = store.beatToSample(b1, bpm);
            const auto pk = store.getPeakForSampleRange(s0, juce::jmax(s0 + 1, s1));
            const float peak = juce::jlimit(0.0f, 1.0f, juce::jmax(std::abs(pk.minVal), std::abs(pk.maxVal)));
            if (peak < 0.004f)
                continue;

            const float h = juce::jmax(2.0f, peak * maxAmp * 2.0f);
            g.setColour(Palette::waveBar.withAlpha(0.86f));
            g.fillRoundedRectangle(static_cast<float>(waveRect_.getX() + px),
                                   midY - h * 0.5f, 1.9f, h, 0.9f);
        }
    }

    void drawRegions(juce::Graphics& g) const
    {
        g.saveState();
        g.reduceClipRegion(waveRect_);

        for (const auto& r : processor_.getRegions())
        {
            const float x1 = beatToX(r.startBeat);
            const float x2 = beatToX(r.endBeat);
            if (x2 < waveRect_.getX() - 40.0f || x1 > waveRect_.getRight() + 40.0f)
                continue;

            const auto col = getFxColour(r.type);
            const auto rect = juce::Rectangle<float>(x1, static_cast<float>(waveRect_.getY() + 6),
                                                     juce::jmax(6.0f, x2 - x1),
                                                     static_cast<float>(waveRect_.getHeight() - 12));
            const bool isSelected = (r.id == selectedRegionId_);
            const bool isHovered = (r.id == hoveredRegionId_);

            // Fill + glow border
            g.setColour(col.withAlpha(isSelected ? 0.34f : (isHovered ? 0.28f : 0.21f)));
            g.fillRoundedRectangle(rect, 6.0f);

            // Signature FX-specific visual overlays (just like ToneDraw!)
            if (r.type == FxType::Reverse)
            {
                // Pre-swell tail sweeping UP into the region
                juce::Path swell;
                swell.startNewSubPath(rect.getX() - 28.0f, rect.getBottom());
                swell.quadraticTo(rect.getX() - 4.0f, rect.getBottom() - 18.0f,
                                  rect.getX(), rect.getY());
                swell.lineTo(rect.getX(), rect.getBottom());
                swell.closeSubPath();
                g.setColour(col.withAlpha(0.18f));
                g.fillPath(swell);
            }
            else if (r.type == FxType::Stutter)
            {
                // Yellow beat-repeat dots across the top edge
                const int dots = juce::jlimit(3, 12, static_cast<int>(rect.getWidth() / 14.0f));
                for (int d = 0; d < dots; ++d)
                {
                    const float dx = rect.getX() + 6.0f + (rect.getWidth() - 12.0f) * (static_cast<float>(d) / juce::jmax(1, dots - 1));
                    g.setColour(col);
                    g.fillEllipse(dx - 2.3f, rect.getY() + 5.0f, 4.6f, 4.6f);
                }
            }
            else if (r.type == FxType::Tape)
            {
                // Tape speed deceleration curve
                juce::Path curve;
                curve.startNewSubPath(rect.getX() + 2.0f, rect.getY() + 14.0f);
                curve.quadraticTo(rect.getCentreX() + rect.getWidth() * 0.15f, rect.getCentreY(),
                                  rect.getRight() - 2.0f, rect.getBottom() - 10.0f);
                g.setColour(col.withAlpha(0.9f));
                g.strokePath(curve, juce::PathStrokeType(2.2f));
            }
            else if (r.type == FxType::Throw)
            {
                // Echo tail rings fading out to the right
                for (int e = 1; e <= 3; ++e)
                {
                    const float ex = rect.getRight() + e * 12.0f;
                    g.setColour(col.withAlpha(0.40f / e));
                    g.drawVerticalLine(static_cast<int>(ex), rect.getY() + 22.0f + e * 10.0f,
                                       rect.getBottom() - 22.0f - e * 10.0f);
                }
            }
            else if (r.type == FxType::Demon)
            {
                // Deep dark bottom harmonic shading
                g.setColour(col.darker(0.55f).withAlpha(0.38f));
                g.fillRoundedRectangle(rect.withTop(rect.getCentreY() + 12.0f), 4.0f);
            }
            else if (r.type == FxType::Doubler)
            {
                // Dual stereo outline
                g.setColour(col.withAlpha(0.45f));
                g.drawRoundedRectangle(rect.expanded(2.5f, 1.5f), 7.0f, 1.0f);
            }
            else if (r.type == FxType::Riser)
            {
                // Ascending emerald riser ramp + peak shimmer
                juce::Path ramp;
                ramp.startNewSubPath(rect.getX() + 2.0f, rect.getBottom() - 8.0f);
                ramp.quadraticTo(rect.getX() + rect.getWidth() * 0.65f, rect.getBottom() - 22.0f,
                                 rect.getRight() - 2.0f, rect.getY() + 8.0f);
                ramp.lineTo(rect.getRight() - 2.0f, rect.getBottom() - 4.0f);
                ramp.closeSubPath();
                g.setColour(col.withAlpha(0.28f));
                g.fillPath(ramp);
                g.setColour(col);
                g.strokePath(ramp, juce::PathStrokeType(2.0f));
            }

            // Outer border
            g.setColour(isSelected ? juce::Colours::white : col);
            g.drawRoundedRectangle(rect, 6.0f, isSelected ? 2.0f : 1.5f);

            // Region label
            if (rect.getWidth() >= 38.0f)
            {
                g.setColour(juce::Colours::white.withAlpha(0.92f));
                g.setFont(makeFont(9.5f, true));
                g.drawText(getFxName(r.type), rect.toNearestInt().reduced(6, 4),
                           juce::Justification::topLeft, true);
            }

            // Hover close button & edge resize grips
            if (isHovered && rect.getWidth() > 28.0f)
            {
                const auto closeRect = juce::Rectangle<float>(rect.getRight() - 18.0f, rect.getY() + 3.0f, 15.0f, 15.0f);
                g.setColour(Palette::bgHeader.withAlpha(0.9f));
                g.fillEllipse(closeRect);
                g.setColour(juce::Colours::white);
                g.setFont(makeFont(10.0f, true));
                g.drawText("x", closeRect.toNearestInt(), juce::Justification::centred);
            }
        }

        g.restoreState();
    }

    void drawPreviewGhost(juce::Graphics& g) const
    {
        if (dragMode_ != DragMode::DrawNew)
            return;

        const double s = juce::jmin(drawAnchorBeat_, drawCurrentBeat_);
        const double en = juce::jmax(drawAnchorBeat_, drawCurrentBeat_);
        const float x1 = beatToX(s);
        const float x2 = juce::jmax(x1 + 8.0f, beatToX(en));
        const auto col = getFxColour(processor_.getSelectedFx());
        const auto rect = juce::Rectangle<float>(x1, static_cast<float>(waveRect_.getY() + 6),
                                                 x2 - x1, static_cast<float>(waveRect_.getHeight() - 12));
        g.setColour(col.withAlpha(0.28f));
        g.fillRoundedRectangle(rect, 6.0f);
        g.setColour(col);
        g.drawRoundedRectangle(rect, 6.0f, 2.0f);
    }

    void drawLanes(juce::Graphics& g) const
    {
        g.setColour(Palette::bgHeader);
        g.fillRoundedRectangle(lanesRect_.toFloat(), 4.0f);

        const int laneH = juce::jmax(2, (lanesRect_.getHeight() - 4) / kNumFxTypes);
        for (const auto& r : processor_.getRegions())
        {
            const float x1 = beatToX(r.startBeat);
            const float x2 = beatToX(r.endBeat);
            if (x2 < lanesRect_.getX() || x1 > lanesRect_.getRight())
                continue;
            const float cx1 = juce::jmax(static_cast<float>(lanesRect_.getX()), x1);
            const float cx2 = juce::jmin(static_cast<float>(lanesRect_.getRight()), x2);
            const int ly = lanesRect_.getY() + 2 + static_cast<int>(r.type) * laneH;
            g.setColour(getFxColour(r.type));
            g.fillRoundedRectangle(cx1, static_cast<float>(ly), juce::jmax(4.0f, cx2 - cx1),
                                   static_cast<float>(juce::jmax(2, laneH - 1)), 1.5f);
        }
    }

    void drawMinimap(juce::Graphics& g) const
    {
        g.setColour(Palette::bgCanvas);
        g.fillRoundedRectangle(minimapRect_.toFloat(), 5.0f);
        g.setColour(Palette::borderSubtle);
        g.drawRoundedRectangle(minimapRect_.toFloat(), 5.0f, 1.0f);

        const double totalB = totalTimelineBeats();
        const auto& store = processor_.getAudioStore();
        const double bpm = processor_.getCurrentBpm();

        if (store.hasAudio())
        {
            const int w = minimapRect_.getWidth();
            const float midY = minimapRect_.getCentreY();
            const float maxH = minimapRect_.getHeight() * 0.42f;
            for (int px = 0; px < w; px += 3)
            {
                const double b0 = (static_cast<double>(px) / juce::jmax(1, w)) * totalB;
                const double b1 = (static_cast<double>(px + 3) / juce::jmax(1, w)) * totalB;
                const auto pk = store.getPeakForSampleRange(store.beatToSample(b0, bpm),
                                                            store.beatToSample(b1, bpm));
                const float peak = juce::jmax(std::abs(pk.minVal), std::abs(pk.maxVal));
                if (peak < 0.006f) continue;
                const float h = juce::jmax(2.0f, peak * maxH * 2.0f);
                g.setColour(Palette::textDim.withAlpha(0.75f));
                g.fillRect(static_cast<float>(minimapRect_.getX() + px), midY - h * 0.5f, 1.8f, h);
            }
        }

        // Colored markers for regions in minimap
        for (const auto& r : processor_.getRegions())
        {
            const float x1 = static_cast<float>(minimapRect_.getX() + (r.startBeat / totalB) * minimapRect_.getWidth());
            const float x2 = static_cast<float>(minimapRect_.getX() + (r.endBeat / totalB) * minimapRect_.getWidth());
            g.setColour(getFxColour(r.type).withAlpha(0.65f));
            g.fillRect(x1, static_cast<float>(minimapRect_.getY() + 2),
                       juce::jmax(2.0f, x2 - x1), static_cast<float>(minimapRect_.getHeight() - 4));
        }

        // Active viewport box
        const float vx1 = static_cast<float>(minimapRect_.getX() + (viewStartBeat_ / totalB) * minimapRect_.getWidth());
        const float vw  = static_cast<float>((viewLengthBeats_ / totalB) * minimapRect_.getWidth());
        const auto viewBox = juce::Rectangle<float>(vx1, static_cast<float>(minimapRect_.getY() + 1),
                                                    juce::jmax(16.0f, juce::jmin(static_cast<float>(minimapRect_.getWidth()), vw)),
                                                    static_cast<float>(minimapRect_.getHeight() - 2));
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.fillRoundedRectangle(viewBox, 4.0f);
        g.setColour(juce::Colours::white.withAlpha(0.65f));
        g.drawRoundedRectangle(viewBox, 4.0f, 1.4f);
    }

    void drawPlayhead(juce::Graphics& g) const
    {
        const double beat = processor_.getCurrentBeat();
        const float x = beatToX(beat);
        if (x < waveRect_.getX() || x > waveRect_.getRight())
            return;

        g.setColour(Palette::playhead);
        g.drawVerticalLine(static_cast<int>(x), static_cast<float>(rulerRect_.getY()),
                           static_cast<float>(lanesRect_.getBottom()));

        juce::Path head;
        head.addTriangle(x - 5.0f, static_cast<float>(rulerRect_.getY()),
                         x + 5.0f, static_cast<float>(rulerRect_.getY()),
                         x, static_cast<float>(rulerRect_.getY() + 8));
        g.fillPath(head);
    }

    EffectizAudioProcessor& processor_;

    juce::TextButton drawBtn_, selectBtn_, eraseBtn_, handBtn_;
    juce::TextButton clearBtn_, undoBtn_, redoBtn_, playBtn_, loopBtn_, toDawBtn_, snapBtn_;
    juce::ComboBox snapBox_, shapeBox_;

    juce::Rectangle<int> rulerRect_, waveRect_, lanesRect_, minimapRect_;

    double viewStartBeat_ = 0.0;
    double viewLengthBeats_ = 16.0;

    DragMode dragMode_ = DragMode::None;
    uint32_t selectedRegionId_ = 0;
    uint32_t hoveredRegionId_ = 0;
    uint32_t dragRegionId_ = 0;
    double drawAnchorBeat_ = 0.0;
    double drawCurrentBeat_ = 0.0;
    double dragAnchorBeat_ = 0.0;
    double origStartBeat_ = 0.0;
    double origEndBeat_ = 0.0;
    int panAnchorX_ = 0;
    double panAnchorStartBeat_ = 0.0;

    bool fileDragHover_ = false;
    bool dragOutStarted_ = false;
    juce::Point<int> dragOutStartPos_;
};

} // namespace effectiz::ui
