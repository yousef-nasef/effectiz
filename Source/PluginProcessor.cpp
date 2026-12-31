#include "PluginProcessor.h"
#include "PluginEditor.h"

EffectizAudioProcessor::EffectizAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_(*this, nullptr, "EffectizState", createParameterLayout())
{
    for (int i = 0; i < effectiz::kNumFxTypes; ++i)
    {
        const auto fx = static_cast<effectiz::FxType>(i);
        mixParams_[static_cast<size_t>(i)] = apvts_.getRawParameterValue(effectiz::getFxParamId(fx));
        activePresetIdx_[static_cast<size_t>(i)] = 0;
    }
    outputGainDbParam_ = apvts_.getRawParameterValue("output_gain_db");
    throwFeedbackParam_ = apvts_.getRawParameterValue("throw_feedback");

    // Seed initial undo snapshot (empty state)
    pushUndoSnapshot();
    publishRegions();
}

EffectizAudioProcessor::~EffectizAudioProcessor() = default;

juce::AudioProcessorValueTreeState::ParameterLayout EffectizAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    for (int i = 0; i < effectiz::kNumFxTypes; ++i)
    {
        const auto fx = static_cast<effectiz::FxType>(i);
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ effectiz::getFxParamId(fx), 1 },
            juce::String(effectiz::getFxName(fx)) + " Mix",
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f),
            effectiz::getFxDefaultMix(fx),
            juce::AudioParameterFloatAttributes().withLabel("%")));
    }

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "output_gain_db", 1 },
        "Output Gain",
        juce::NormalisableRange<float>(-24.0f, 6.0f, 0.1f),
        0.0f,
        juce::AudioParameterFloatAttributes().withLabel("dB")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{ "throw_feedback", 1 },
        "Throw Feedback",
        juce::NormalisableRange<float>(0.0f, 0.90f, 0.005f),
        0.54f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    return { params.begin(), params.end() };
}

void EffectizAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    sampleRate_ = juce::jmax(8000.0, sampleRate);
    audioStore_.prepare(sampleRate_);
    engine_.prepare(sampleRate_);
    atmosRiser_.prepare(sampleRate_);

    const int scratchSize = juce::jmax(8192, samplesPerBlock * 4);
    scratchL_.assign(static_cast<size_t>(scratchSize), 0.0f);
    scratchR_.assign(static_cast<size_t>(scratchSize), 0.0f);

    reverseCacheDirty_.store(true, std::memory_order_release);
}

void EffectizAudioProcessor::releaseResources()
{
    engine_.reset();
}

bool EffectizAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto outSet = layouts.getMainOutputChannelSet();
    if (outSet != juce::AudioChannelSet::mono() && outSet != juce::AudioChannelSet::stereo())
        return false;
    const auto inSet = layouts.getMainInputChannelSet();
    if (inSet != juce::AudioChannelSet::mono() && inSet != juce::AudioChannelSet::stereo()
        && !inSet.isDisabled())
        return false;
    return true;
}

std::array<float, effectiz::kNumFxTypes> EffectizAudioProcessor::readModuleMixParams() const noexcept
{
    std::array<float, effectiz::kNumFxTypes> mix{};
    for (int i = 0; i < effectiz::kNumFxTypes; ++i)
    {
        auto* p = mixParams_[static_cast<size_t>(i)];
        mix[static_cast<size_t>(i)] = p ? p->load(std::memory_order_relaxed) : effectiz::getFxDefaultMix(static_cast<effectiz::FxType>(i));
    }
    return mix;
}

float EffectizAudioProcessor::readOutputGainLinear() const noexcept
{
    const float db = outputGainDbParam_ ? outputGainDbParam_->load(std::memory_order_relaxed) : 0.0f;
    return juce::Decibels::decibelsToGain(juce::jlimit(-24.0f, 6.0f, db));
}

float EffectizAudioProcessor::readThrowFeedback() const noexcept
{
    const float fb = throwFeedbackParam_ ? throwFeedbackParam_->load(std::memory_order_relaxed) : 0.54f;
    return juce::jlimit(0.0f, 0.90f, fb);
}

void EffectizAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    midiMessages.clear();

    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples <= 0 || numCh <= 0)
        return;

    // Clear any extra output channels beyond input
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear(ch, 0, numSamples);

    const auto& snapshot = snapshotBuffer_.acquireLatest();
    const auto moduleMix = readModuleMixParams();
    const float outGain = readOutputGainLinear();

    // Inspect DAW playhead
    double bpm = currentBpm_.load(std::memory_order_relaxed);
    double dawBeat = 0.0;
    bool dawIsPlaying = false;

    if (auto* ph = getPlayHead())
    {
        if (const auto pos = ph->getPosition())
        {
            if (const auto b = pos->getBpm())
                if (*b > 20.0 && *b < 400.0)
                    bpm = *b;
            if (const auto ppq = pos->getPpqPosition())
                dawBeat = juce::jmax(0.0, *ppq);
            dawIsPlaying = pos->getIsPlaying();
        }
    }

    currentBpm_.store(bpm, std::memory_order_release);
    dawPlaying_.store(dawIsPlaying, std::memory_order_release);

    const bool previewActive = !dawIsPlaying && previewPlaying_.load(std::memory_order_acquire);
    const bool anyTransport = dawIsPlaying || previewActive;

    double startBeat = currentBeat_.load(std::memory_order_relaxed);
    int64_t startTimelineSample = 0;
    bool capturingNow = false;

    if (dawIsPlaying)
    {
        startBeat = dawBeat;
        startTimelineSample = audioStore_.beatToSample(startBeat, bpm);

        // Auto-feed incoming dry vocal into dedicated AtmosRiser capture when armed
        atmosRiser_.feedLiveAudio(buffer, numSamples);

        if (audioStore_.getMode() == effectiz::AudioSourceMode::LiveCapture)
        {
            if (audioStore_.isAutoCaptureEnabled())
            {
                audioStore_.writeLiveBlock(startTimelineSample, buffer, numSamples);
                capturingNow = true;
            }
        }
        else if (audioStore_.hasAudio())
        {
            // Imported file mode synced directly to DAW timeline
            const int n = juce::jmin(numSamples, static_cast<int>(scratchL_.size()));
            audioStore_.readRange(startTimelineSample, scratchL_.data(), scratchR_.data(), n);
            float* outL = buffer.getWritePointer(0);
            float* outR = numCh > 1 ? buffer.getWritePointer(1) : nullptr;
            for (int i = 0; i < n; ++i)
            {
                outL[i] += scratchL_[static_cast<size_t>(i)];
                if (outR) outR[i] += scratchR_[static_cast<size_t>(i)];
            }
        }
    }
    else if (previewActive)
    {
        startBeat = previewBeat_.load(std::memory_order_relaxed);
        startTimelineSample = audioStore_.beatToSample(startBeat, bpm);

        if (audioStore_.hasAudio())
        {
            const int n = juce::jmin(numSamples, static_cast<int>(scratchL_.size()));
            audioStore_.readRange(startTimelineSample, scratchL_.data(), scratchR_.data(), n);
            buffer.copyFrom(0, 0, scratchL_.data(), n);
            if (numCh > 1)
                buffer.copyFrom(1, 0, scratchR_.data(), n);
            if (n < numSamples)
            {
                buffer.clear(0, n, numSamples - n);
                if (numCh > 1)
                    buffer.clear(1, n, numSamples - n);
            }
        }
        else
        {
            buffer.clear();
        }
    }

    isCapturing_.store(capturingNow, std::memory_order_release);

    if (anyTransport)
    {
        if (!wasPlaying_)
            engine_.reset();

        const bool useRevCache = !capturingNow && audioStore_.hasAudio();
        engine_.processBlock(buffer, startBeat, bpm, snapshot, presetLibrary_,
                             moduleMix, outGain, useRevCache, startTimelineSample, readThrowFeedback());

        const double blockBeats = (static_cast<double>(numSamples) / sampleRate_) * (bpm / 60.0);
        double nextBeat = startBeat + blockBeats;

        if (dawIsPlaying)
        {
            previewBeat_.store(nextBeat, std::memory_order_release);
            if (capturingNow && !hasCustomLoopRange_ && audioStore_.getSignalEndSample() > 0)
            {
                const double sigS = std::floor(audioStore_.getSignalStartBeat(bpm));
                const double sigE = juce::jmax(sigS + 4.0, std::ceil(audioStore_.getSignalEndBeat(bpm)));
                loopStartBeat_.store(sigS, std::memory_order_release);
                loopEndBeat_.store(sigE, std::memory_order_release);
            }
        }
        else if (previewActive)
        {
            const double loopS = loopStartBeat_.load(std::memory_order_relaxed);
            const double loopE = juce::jmax(loopS + 1.0, loopEndBeat_.load(std::memory_order_relaxed));
            const double sigStart = audioStore_.getSignalStartBeat(bpm);
            const double sigEnd = juce::jmax(sigStart + 4.0, audioStore_.getSignalEndBeat(bpm) + 1.0);

            if (previewLooping_.load(std::memory_order_relaxed))
            {
                if (nextBeat < loopS || nextBeat >= loopE)
                    nextBeat = loopS;
            }
            else if (nextBeat >= sigEnd)
            {
                nextBeat = sigStart;
                previewPlaying_.store(false, std::memory_order_release);
            }
            previewBeat_.store(nextBeat, std::memory_order_release);
        }

        currentBeat_.store(nextBeat, std::memory_order_release);
    }

    // Dedicated AtmosRiser LISTEN/LOOP audition output (works even while DAW is stopped)
    if (atmosRiser_.isListening())
    {
        if (!anyTransport)
            buffer.clear();
        atmosRiser_.renderAuditionBlock(buffer, numSamples, outGain);
    }

    wasPlaying_ = anyTransport;

    // Update stereo output peak meters (ballistic decay)
    float peakL = 0.0f;
    float peakR = 0.0f;
    const float* oL = buffer.getReadPointer(0);
    const float* oR = numCh > 1 ? buffer.getReadPointer(1) : oL;
    for (int i = 0; i < numSamples; ++i)
    {
        const float al = std::abs(oL[i]);
        const float ar = std::abs(oR[i]);
        if (al > peakL) peakL = al;
        if (ar > peakR) peakR = ar;
    }

    const float prevL = meterL_.load(std::memory_order_relaxed);
    const float prevR = meterR_.load(std::memory_order_relaxed);
    meterL_.store(juce::jmax(peakL, prevL * 0.86f), std::memory_order_release);
    meterR_.store(juce::jmax(peakR, prevR * 0.86f), std::memory_order_release);
}

void EffectizAudioProcessor::setPreviewPlaying(bool playing) noexcept
{
    if (playing && !previewPlaying_.load(std::memory_order_acquire))
    {
        const double bpm = currentBpm_.load(std::memory_order_acquire);
        const double sigStart = audioStore_.getSignalStartBeat(bpm);
        const double sigEnd = juce::jmax(sigStart + 4.0, audioStore_.getSignalEndBeat(bpm));
        double loopS = loopStartBeat_.load(std::memory_order_acquire);
        double loopE = juce::jmax(loopS + 1.0, loopEndBeat_.load(std::memory_order_acquire));

        const bool noOverlap = (loopE <= sigStart || loopS >= sigEnd);
        if (audioStore_.hasAudio() && (!hasCustomLoopRange_ || noOverlap))
        {
            loopS = std::floor(sigStart);
            loopE = juce::jmax(loopS + 4.0, std::ceil(sigEnd));
            loopStartBeat_.store(loopS, std::memory_order_release);
            loopEndBeat_.store(loopE, std::memory_order_release);
        }

        const double curB = previewBeat_.load(std::memory_order_acquire);
        if (curB < loopS || curB >= loopE)
        {
            previewBeat_.store(loopS, std::memory_order_release);
            currentBeat_.store(loopS, std::memory_order_release);
        }
    }
    previewPlaying_.store(playing, std::memory_order_release);
}

void EffectizAudioProcessor::startPreviewSmart(double viewStartBeat, double viewEndBeat) noexcept
{
    const double bpm = currentBpm_.load(std::memory_order_acquire);
    const double sigStart = audioStore_.getSignalStartBeat(bpm);
    const double sigEnd = juce::jmax(sigStart + 4.0, audioStore_.getSignalEndBeat(bpm));

    double loopS = loopStartBeat_.load(std::memory_order_acquire);
    double loopE = juce::jmax(loopS + 1.0, loopEndBeat_.load(std::memory_order_acquire));

    const bool noOverlap = (loopE <= sigStart || loopS >= sigEnd);
    if (audioStore_.hasAudio() && (!hasCustomLoopRange_ || noOverlap))
    {
        const double ovStart = juce::jmax(viewStartBeat, sigStart);
        const double ovEnd = juce::jmin(viewEndBeat, sigEnd);
        if (ovEnd - ovStart >= 1.0)
        {
            loopS = (viewStartBeat <= sigStart && viewEndBeat >= sigEnd) ? std::floor(sigStart) : ovStart;
            loopE = (viewStartBeat <= sigStart && viewEndBeat >= sigEnd) ? std::ceil(sigEnd) : ovEnd;
        }
        else
        {
            loopS = std::floor(sigStart);
            loopE = juce::jmax(loopS + 4.0, std::ceil(sigEnd));
        }
        loopStartBeat_.store(loopS, std::memory_order_release);
        loopEndBeat_.store(loopE, std::memory_order_release);
    }

    const double curB = previewBeat_.load(std::memory_order_acquire);
    if (curB < loopS || curB >= loopE)
    {
        previewBeat_.store(loopS, std::memory_order_release);
        currentBeat_.store(loopS, std::memory_order_release);
    }

    previewPlaying_.store(true, std::memory_order_release);
}

void EffectizAudioProcessor::publishRegions()
{
    effectiz::RegionSnapshot snap;
    for (const auto& r : uiRegions_)
    {
        if (!snap.add(r))
            break;
    }
    snapshotBuffer_.publish(snap);
    reverseCacheDirty_.store(true, std::memory_order_release);
    uiStateVersion_.fetch_add(1, std::memory_order_release);
}

void EffectizAudioProcessor::pushUndoSnapshot()
{
    if (undoIndex_ + 1 < static_cast<int>(undoStack_.size()))
        undoStack_.erase(undoStack_.begin() + undoIndex_ + 1, undoStack_.end());

    undoStack_.push_back(uiRegions_);
    if (undoStack_.size() > 100)
        undoStack_.erase(undoStack_.begin());
    undoIndex_ = static_cast<int>(undoStack_.size()) - 1;
}

void EffectizAudioProcessor::undo()
{
    if (!canUndo())
        return;
    --undoIndex_;
    uiRegions_ = undoStack_[static_cast<size_t>(undoIndex_)];
    publishRegions();
}

void EffectizAudioProcessor::redo()
{
    if (!canRedo())
        return;
    ++undoIndex_;
    uiRegions_ = undoStack_[static_cast<size_t>(undoIndex_)];
    publishRegions();
}

uint32_t EffectizAudioProcessor::addRegion(effectiz::FxType type, double startBeat, double endBeat)
{
    if (static_cast<int>(uiRegions_.size()) >= effectiz::kMaxRegions)
        return 0;

    effectiz::FxRegion r;
    r.id = nextRegionId_++;
    r.type = type;
    r.startBeat = juce::jmax(0.0, juce::jmin(startBeat, endBeat));
    r.endBeat = juce::jmax(r.startBeat + 0.125, juce::jmax(startBeat, endBeat));
    r.presetIndex = activePresetIdx_[static_cast<size_t>(type)];
    r.throwTimeIdx = throwTimeIdx_;
    r.throwStyleIdx = throwStyleIdx_;
    r.shape = activeShape_;

    uiRegions_.push_back(r);
    pushUndoSnapshot();
    publishRegions();
    return r.id;
}

bool EffectizAudioProcessor::updateRegionBounds(uint32_t regionId, double newStartBeat, double newEndBeat, bool pushUndo)
{
    for (auto& r : uiRegions_)
    {
        if (r.id == regionId)
        {
            r.startBeat = juce::jmax(0.0, newStartBeat);
            r.endBeat = juce::jmax(r.startBeat + 0.125, newEndBeat);
            if (pushUndo)
                pushUndoSnapshot();
            publishRegions();
            return true;
        }
    }
    return false;
}

bool EffectizAudioProcessor::deleteRegion(uint32_t regionId)
{
    const auto it = std::remove_if(uiRegions_.begin(), uiRegions_.end(),
                                   [regionId](const effectiz::FxRegion& r) { return r.id == regionId; });
    if (it == uiRegions_.end())
        return false;

    uiRegions_.erase(it, uiRegions_.end());
    pushUndoSnapshot();
    publishRegions();
    return true;
}

void EffectizAudioProcessor::clearAllRegions()
{
    if (uiRegions_.empty())
        return;
    uiRegions_.clear();
    pushUndoSnapshot();
    publishRegions();
}

int EffectizAudioProcessor::countRegionsForType(effectiz::FxType type) const noexcept
{
    int count = 0;
    for (const auto& r : uiRegions_)
        if (r.type == type)
            ++count;
    return count;
}

void EffectizAudioProcessor::updateActiveRegionsPreset(effectiz::FxType type, int presetIdx)
{
    bool changed = false;
    for (auto& r : uiRegions_)
    {
        if (r.type == type)
        {
            r.presetIndex = presetIdx;
            changed = true;
        }
    }
    if (changed)
        publishRegions();
}

void EffectizAudioProcessor::setActivePresetIndex(effectiz::FxType type, int index)
{
    activePresetIdx_[static_cast<size_t>(type)] = juce::jmax(0, index);
    if (type == effectiz::FxType::Throw)
    {
        const int pIdx = (index >= 100) ? (index - 100) : index;
        const float presetFb = presetLibrary_.getPresetOrDefault(effectiz::FxType::Throw, pIdx).throwP.feedback;
        if (auto* param = apvts_.getParameter("throw_feedback"))
            param->setValueNotifyingHost(param->convertTo0to1(juce::jlimit(0.0f, 0.90f, presetFb)));
    }
    updateActiveRegionsPreset(type, activePresetIdx_[static_cast<size_t>(type)]);
    uiStateVersion_.fetch_add(1, std::memory_order_release);
}

void EffectizAudioProcessor::setThrowMatrixSelection(int timeIdx, int styleIdx)
{
    throwTimeIdx_ = juce::jlimit(0, 3, timeIdx);
    throwStyleIdx_ = juce::jlimit(0, 5, styleIdx);
    activePresetIdx_[static_cast<size_t>(effectiz::FxType::Throw)] = 0; // matrix mode

    const float styleFb = effectiz::makeThrowStyleParams(throwStyleIdx_).feedback;
    if (auto* param = apvts_.getParameter("throw_feedback"))
        param->setValueNotifyingHost(param->convertTo0to1(juce::jlimit(0.0f, 0.90f, styleFb)));

    bool changed = false;
    for (auto& r : uiRegions_)
    {
        if (r.type == effectiz::FxType::Throw)
        {
            r.throwTimeIdx = throwTimeIdx_;
            r.throwStyleIdx = throwStyleIdx_;
            r.presetIndex = 0;
            changed = true;
        }
    }
    if (changed)
        publishRegions();
    uiStateVersion_.fetch_add(1, std::memory_order_release);
}

bool EffectizAudioProcessor::loadAudioFile(const juce::File& file, juce::String& errorOut)
{
    const bool ok = audioStore_.loadAudioFile(file, errorOut);
    if (ok)
    {
        const double totalBeats = juce::jmax(4.0, audioStore_.getTotalDurationBeats(currentBpm_.load()));
        hasCustomLoopRange_ = false;
        setLoopRange(0.0, totalBeats, false);
        seekToBeat(0.0);
        reverseCacheDirty_.store(true, std::memory_order_release);
        uiStateVersion_.fetch_add(1, std::memory_order_release);
    }
    return ok;
}

void EffectizAudioProcessor::clearAudio()
{
    setPreviewPlaying(false);
    audioStore_.clearAudio();
    engine_.invalidateReverseCache();
    seekToBeat(0.0);
    hasCustomLoopRange_ = false;
    setLoopRange(0.0, 16.0, false);
    uiStateVersion_.fetch_add(1, std::memory_order_release);
}

bool EffectizAudioProcessor::exportProcessedWav(const juce::File& targetFile, juce::String& errorOut)
{
    effectiz::RegionSnapshot snap;
    for (const auto& r : uiRegions_)
        if (!snap.add(r))
            break;

    return effectiz::dsp::EffectizEngine::renderOfflineToWav(
        audioStore_, snap, presetLibrary_, readModuleMixParams(),
        readOutputGainLinear(), currentBpm_.load(std::memory_order_acquire),
        targetFile, errorOut, readThrowFeedback());
}

void EffectizAudioProcessor::serviceBackgroundTasks()
{
    const double bpm = currentBpm_.load(std::memory_order_acquire);

    // Rebuild true lookahead reverse-reverb & riser caches when audio is not actively capturing
    if (reverseCacheDirty_.exchange(false, std::memory_order_acq_rel))
    {
        if (audioStore_.hasAudio() && !isCapturing_.load(std::memory_order_acquire))
        {
            effectiz::RegionSnapshot snap;
            for (const auto& r : uiRegions_)
                if (!snap.add(r))
                    break;
            engine_.rebuildReverseCache(audioStore_, snap, presetLibrary_, bpm);
        }
    }

    // Rebuild dedicated AtmosRiser buffer whenever live capture completes or FX change
    if (atmosRiser_.needsRebuild())
        atmosRiser_.rebuildRiser(bpm);
}

void EffectizAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    std::unique_ptr<juce::XmlElement> root(new juce::XmlElement("EffectizPluginState"));

    // APVTS parameters
    if (auto apvtsXml = apvts_.copyState().createXml())
        root->addChildElement(apvtsXml.release());

    // Regions
    auto* regionsEl = root->createNewChildElement("Regions");
    regionsEl->setAttribute("nextId", static_cast<int>(nextRegionId_));
    for (const auto& r : uiRegions_)
        regionsEl->addChildElement(r.toXml());

    // Module settings
    auto* uiEl = root->createNewChildElement("UiState");
    uiEl->setAttribute("selectedFx", static_cast<int>(selectedFx_));
    uiEl->setAttribute("throwTimeIdx", throwTimeIdx_);
    uiEl->setAttribute("throwStyleIdx", throwStyleIdx_);
    uiEl->setAttribute("snapEnabled", snapEnabled_);
    uiEl->setAttribute("snapBeats", snapBeats_);
    uiEl->setAttribute("activeShape", static_cast<int>(activeShape_));
    uiEl->setAttribute("loopStart", loopStartBeat_.load());
    uiEl->setAttribute("loopEnd", loopEndBeat_.load());
    for (int i = 0; i < effectiz::kNumFxTypes; ++i)
        uiEl->setAttribute("preset_" + juce::String(i), activePresetIdx_[static_cast<size_t>(i)]);

    // Preset library favorites + custom presets
    if (auto libXml = presetLibrary_.toXml())
        root->addChildElement(libXml.release());

    // Dedicated AtmosRiser settings
    {
        const auto ar = atmosRiser_.getSettings();
        auto* arEl = root->createNewChildElement("AtmosRiserState");
        arEl->setAttribute("lengthIdx", ar.lengthIdx);
        arEl->setAttribute("fxEnabled", ar.fxEnabled);
        arEl->setAttribute("phoneEnabled", ar.phoneEnabled);
        arEl->setAttribute("phoneMix", static_cast<double>(ar.phoneMix));
        arEl->setAttribute("phoneDrive", static_cast<double>(ar.phoneDrive));
        arEl->setAttribute("chorusEnabled", ar.chorusEnabled);
        arEl->setAttribute("chorusMix", static_cast<double>(ar.chorusMix));
        arEl->setAttribute("chorusDepth", static_cast<double>(ar.chorusDepth));
        arEl->setAttribute("tremoloEnabled", ar.tremoloEnabled);
        arEl->setAttribute("tremoloMix", static_cast<double>(ar.tremoloMix));
        arEl->setAttribute("tremoloTimingIdx", ar.tremoloTimingIdx);
    }

    copyXmlToBinary(*root, destData);
}

void EffectizAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> root(getXmlFromBinary(data, sizeInBytes));
    if (!root || !root->hasTagName("EffectizPluginState"))
        return;

    if (auto* apvtsXml = root->getChildByName(apvts_.state.getType()))
        apvts_.replaceState(juce::ValueTree::fromXml(*apvtsXml));

    if (auto* regionsEl = root->getChildByName("Regions"))
    {
        uiRegions_.clear();
        nextRegionId_ = static_cast<uint32_t>(juce::jmax(1, regionsEl->getIntAttribute("nextId", 1)));
        for (auto* child : regionsEl->getChildIterator())
        {
            if (child->hasTagName("Region"))
            {
                auto r = effectiz::FxRegion::fromXml(*child);
                if (r.id >= nextRegionId_)
                    nextRegionId_ = r.id + 1;
                uiRegions_.push_back(r);
            }
        }
    }

    if (auto* uiEl = root->getChildByName("UiState"))
    {
        selectedFx_ = static_cast<effectiz::FxType>(
            juce::jlimit(0, effectiz::kNumFxTypes - 1, uiEl->getIntAttribute("selectedFx", 0)));
        throwTimeIdx_ = juce::jlimit(0, 3, uiEl->getIntAttribute("throwTimeIdx", 1));
        throwStyleIdx_ = juce::jlimit(0, 5, uiEl->getIntAttribute("throwStyleIdx", 0));
        snapEnabled_ = uiEl->getBoolAttribute("snapEnabled", true);
        snapBeats_ = juce::jlimit(0.125, 4.0, uiEl->getDoubleAttribute("snapBeats", 0.5));
        activeShape_ = static_cast<effectiz::EnvelopeShape>(
            juce::jlimit(0, static_cast<int>(effectiz::EnvelopeShape::Count) - 1,
                         uiEl->getIntAttribute("activeShape", 0)));
        setLoopRange(uiEl->getDoubleAttribute("loopStart", 0.0),
                     uiEl->getDoubleAttribute("loopEnd", 16.0));
        for (int i = 0; i < effectiz::kNumFxTypes; ++i)
            activePresetIdx_[static_cast<size_t>(i)] = juce::jmax(0, uiEl->getIntAttribute("preset_" + juce::String(i), 0));
    }

    if (auto* libXml = root->getChildByName("PresetLibrary"))
        presetLibrary_.fromXml(*libXml);

    if (auto* arEl = root->getChildByName("AtmosRiserState"))
    {
        effectiz::dsp::AtmosRiserSettings ar;
        ar.lengthIdx = juce::jlimit(0, 4, arEl->getIntAttribute("lengthIdx", 2));
        ar.fxEnabled = arEl->getBoolAttribute("fxEnabled", true);
        ar.phoneEnabled = arEl->getBoolAttribute("phoneEnabled", false);
        ar.phoneMix = static_cast<float>(arEl->getDoubleAttribute("phoneMix", 0.85));
        ar.phoneDrive = static_cast<float>(arEl->getDoubleAttribute("phoneDrive", 0.45));
        ar.chorusEnabled = arEl->getBoolAttribute("chorusEnabled", false);
        ar.chorusMix = static_cast<float>(arEl->getDoubleAttribute("chorusMix", 0.70));
        ar.chorusDepth = static_cast<float>(arEl->getDoubleAttribute("chorusDepth", 0.60));
        ar.tremoloEnabled = arEl->getBoolAttribute("tremoloEnabled", false);
        ar.tremoloMix = static_cast<float>(arEl->getDoubleAttribute("tremoloMix", 1.00));
        ar.tremoloTimingIdx = juce::jlimit(0, 5, arEl->getIntAttribute("tremoloTimingIdx", 2));
        atmosRiser_.setSettings(ar, true);
    }

    pushUndoSnapshot();
    publishRegions();
}

juce::AudioProcessorEditor* EffectizAudioProcessor::createEditor()
{
    return new EffectizAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new EffectizAudioProcessor();
}
