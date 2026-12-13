// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <numeric>

struct PaganAudioProcessor::SynthEngine {
    fluid_settings_t* settings = nullptr;
    fluid_synth_t* synth = nullptr;
    int soundFontId = FLUID_FAILED;
    std::vector<PaganPreset> presets;

    ~SynthEngine() {
        if (synth != nullptr)
            delete_fluid_synth(synth);
        if (settings != nullptr)
            delete_fluid_settings(settings);
    }
};

PaganAudioProcessor::PaganAudioProcessor()
    : AudioProcessor(BusesProperties().withOutput(
          "Output",
          juce::AudioChannelSet::stereo(),
          true)),
      parameters(*this, nullptr, juce::Identifier("PaganState"), createParameterLayout()) {
    defaultTuning = heretic::tuning::makeEqualTemperament();
    currentTuningTable.store(&defaultTuning, std::memory_order_release);
    for (auto& clip : arrangementClips)
        clip.store(false);
    for (auto& clipStart : arrangementClipStartTicks)
        clipStart.store(0);
    for (auto& duration : beatDurations)
        duration.store(ticksPerBeat);

    const auto baseCellTicks = ticksPerBar / sequencerStepCount;
    for (int track = 0; track < sequencerTrackCount; ++track) {
        for (int beat = 0; beat < 4; ++beat)
            setSubdivisionForCell(track, beat * ticksPerBeat, ticksPerBeat, 4);
    }

    const auto addDefaultNote = [this, baseCellTicks](
        int track,
        int row,
        int step,
        int length
    ) {
        NoteEventState note;
        note.active = true;
        note.row = row;
        note.startTick = static_cast<std::int64_t>(step) * baseCellTicks;
        note.durationTicks = static_cast<std::int64_t>(length) * baseCellTicks;
        note.anchorCellTicks = baseCellTicks;
        addNoteEvent(track, note);
    };
    for (const int step : {0, 4, 8, 12})
        addDefaultNote(0, 127 - 48, step, 4);
    for (const int step : {4, 12})
        addDefaultNote(0, 127 - 52, step, 2);
    for (const int step : {2, 6, 10, 14})
        addDefaultNote(1, 127 - 59, step, 2);
    for (const int step : {0, 8})
        addDefaultNote(2, 127 - 52, step, 4);

    for (const int bar : {0, 2, 4, 6})
        setArrangementClipActive(0, bar, true);
    for (const int bar : {1, 3, 5, 7})
        setArrangementClipActive(1, bar, true);
    for (const int bar : {0, 4})
        setArrangementClipActive(2, bar, true);
    sequencerActiveNotes.fill(-1);
    sequencerNoteOffPpq.fill(0.0);
}

PaganAudioProcessor::~PaganAudioProcessor() = default;

juce::AudioProcessorValueTreeState::ParameterLayout PaganAudioProcessor::createParameterLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"outputGain", 1},
        "Output",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f),
        0.75f
    ));
    return layout;
}

const juce::String PaganAudioProcessor::getName() const { return "Heretic"; }
bool PaganAudioProcessor::acceptsMidi() const { return true; }
bool PaganAudioProcessor::producesMidi() const { return true; }
bool PaganAudioProcessor::isMidiEffect() const { return false; }
double PaganAudioProcessor::getTailLengthSeconds() const { return 8.0; }
bool PaganAudioProcessor::hasEditor() const { return true; }

int PaganAudioProcessor::getNumPrograms() {
    const juce::ScopedLock lock(engineLock);
    return static_cast<int>(engine ? engine->presets.size() : 0);
}

int PaganAudioProcessor::getCurrentProgram() {
    const juce::ScopedLock lock(engineLock);
    return selectedPreset;
}

void PaganAudioProcessor::setCurrentProgram(int index) { selectPreset(index); }

const juce::String PaganAudioProcessor::getProgramName(int index) {
    const auto presets = getPresets();
    if (index < 0 || index >= static_cast<int>(presets.size()))
        return {};
    return presets[static_cast<size_t>(index)].name;
}

void PaganAudioProcessor::changeProgramName(int, const juce::String&) {}

bool PaganAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto output = layouts.getMainOutputChannelSet();
    return output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo();
}

void PaganAudioProcessor::processWavBlock(
    juce::AudioBuffer<float>& buffer,
    const juce::MidiBuffer& liveMidiMessages,
    const juce::MidiBuffer& sequencerEvents
) {
    int renderedThrough = 0;
    auto liveEvent = liveMidiMessages.begin();
    auto sequencerEvent = sequencerEvents.begin();
    const auto liveEnd = liveMidiMessages.end();
    const auto sequencerEnd = sequencerEvents.end();
    while (liveEvent != liveEnd || sequencerEvent != sequencerEnd) {
        const bool takeLiveEvent = sequencerEvent == sequencerEnd ||
            (liveEvent != liveEnd &&
                (*liveEvent).samplePosition <= (*sequencerEvent).samplePosition);
        const auto metadata = takeLiveEvent ? *liveEvent : *sequencerEvent;
        if (takeLiveEvent)
            ++liveEvent;
        else
            ++sequencerEvent;

        const int eventFrame = juce::jlimit(
            0,
            buffer.getNumSamples(),
            metadata.samplePosition
        );
        if (eventFrame > renderedThrough)
            renderWavVoices(buffer, renderedThrough, eventFrame - renderedThrough);

        const auto message = metadata.getMessage();
        if (message.isNoteOn())
            startWavVoice(message);
        else if (message.isNoteOff())
            releaseWavVoices(message.getChannel(), message.getNoteNumber());
        renderedThrough = eventFrame;
    }

    if (renderedThrough < buffer.getNumSamples())
        renderWavVoices(
            buffer,
            renderedThrough,
            buffer.getNumSamples() - renderedThrough
        );
}

void PaganAudioProcessor::renderWavVoices(
    juce::AudioBuffer<float>& buffer,
    int startFrame,
    int frameCount
) {
    if (frameCount <= 0 || buffer.getNumChannels() == 0)
        return;

    for (auto& voice : wavSampleVoices) {
        if (!voice.active || voice.zone == nullptr || voice.zone->audio == nullptr)
            continue;

        const auto deactivateVoice = [&voice] {
            const auto* oldLibrary = voice.library;
            voice.active = false;
            voice.library = nullptr;
            voice.zone = nullptr;
            voice.releaseSamplesRemaining = 0;
            voice.releaseLengthSamples = 0;
            if (oldLibrary != nullptr)
                oldLibrary->activeVoices.fetch_sub(1, std::memory_order_acq_rel);
        };

        const auto& sample = *voice.zone->audio;
        const int sampleLength = sample.getNumSamples();
        if (sampleLength <= 0) {
            deactivateVoice();
            continue;
        }

        for (int frame = startFrame; frame < startFrame + frameCount; ++frame) {
            const int sampleIndex = static_cast<int>(voice.position);
            if (sampleIndex >= sampleLength) {
                deactivateVoice();
                break;
            }
            const int nextSampleIndex = juce::jmin(sampleIndex + 1, sampleLength - 1);
            const float fraction = static_cast<float>(
                voice.position - static_cast<double>(sampleIndex)
            );
            const float releaseGain = voice.releaseSamplesRemaining > 0
                ? static_cast<float>(voice.releaseSamplesRemaining) /
                    static_cast<float>(voice.releaseLengthSamples)
                : 1.0f;
            const float voiceGain = voice.gain * releaseGain;
            const float left = sample.getSample(0, sampleIndex) +
                (sample.getSample(0, nextSampleIndex) -
                    sample.getSample(0, sampleIndex)) * fraction;
            const float right = sample.getNumChannels() > 1
                ? sample.getSample(1, sampleIndex) +
                    (sample.getSample(1, nextSampleIndex) -
                        sample.getSample(1, sampleIndex)) * fraction
                : left;

            if (buffer.getNumChannels() == 1) {
                buffer.addSample(0, frame, 0.5f * (left + right) * voiceGain);
            } else {
                buffer.addSample(0, frame, left * voiceGain);
                buffer.addSample(1, frame, right * voiceGain);
                for (int channel = 2; channel < buffer.getNumChannels(); ++channel)
                    buffer.addSample(channel, frame, 0.5f * (left + right) * voiceGain);
            }
            voice.position += voice.playbackRate;
            if (voice.releaseSamplesRemaining > 0) {
                --voice.releaseSamplesRemaining;
                if (voice.releaseSamplesRemaining == 0) {
                    deactivateVoice();
                    break;
                }
            }
        }
    }
}

void PaganAudioProcessor::startWavVoice(const juce::MidiMessage& message) {
    const auto* library = currentWavSampleLibrary.load(std::memory_order_acquire);
    if (library == nullptr || library->zones.empty())
        return;

    const auto mode = getWavPlaybackMode();
    const int midiNote = message.getNoteNumber();
    const auto* tuning = currentTuningTable.load(std::memory_order_acquire);
    if (mode != WavPlaybackMode::Unpitched &&
        tuning != nullptr &&
        !tuning->mapped[static_cast<size_t>(midiNote)]) {
        return;
    }
    const WavSampleZone* zone = nullptr;
    if (mode == WavPlaybackMode::KeyMapped) {
        for (const auto& candidate : library->zones) {
            if (midiNote >= candidate.info.lowKey && midiNote <= candidate.info.highKey) {
                zone = &candidate;
                break;
            }
        }
    } else {
        zone = &library->zones.front();
    }
    if (zone == nullptr || zone->audio == nullptr || zone->sampleRate <= 0.0)
        return;

    const int rootKey = mode == WavPlaybackMode::PitchAcrossNotes
        ? getSingleWavRootKey()
        : zone->info.rootKey;
    double playbackRate = zone->sampleRate /
        static_cast<double>(std::max(1, sampleRate.load(std::memory_order_relaxed)));
    if (mode != WavPlaybackMode::Unpitched) {
        playbackRate *= tuning != nullptr
            ? heretic::tuning::playbackRateRatio(*tuning, midiNote, rootKey)
            : std::exp2(static_cast<double>(midiNote - rootKey) / 12.0);
    }

    std::size_t voiceIndex = nextWavSampleVoice;
    for (std::size_t offset = 0; offset < wavSampleVoices.size(); ++offset) {
        const auto candidate = (nextWavSampleVoice + offset) % wavSampleVoices.size();
        if (!wavSampleVoices[candidate].active) {
            voiceIndex = candidate;
            break;
        }
    }
    nextWavSampleVoice = (voiceIndex + 1) % wavSampleVoices.size();

    auto& voice = wavSampleVoices[voiceIndex];
    const auto* previousLibrary = voice.library;
    voice.active = false;
    voice.library = nullptr;
    voice.zone = nullptr;
    if (previousLibrary != nullptr)
        previousLibrary->activeVoices.fetch_sub(1, std::memory_order_acq_rel);

    library->activeVoices.fetch_add(1, std::memory_order_acq_rel);
    voice.library = library;
    voice.zone = zone;
    voice.position = 0.0;
    voice.playbackRate = std::max(0.0625, std::min(16.0, playbackRate));
    voice.gain = message.getFloatVelocity();
    voice.midiChannel = message.getChannel();
    voice.midiNote = midiNote;
    voice.releaseSamplesRemaining = 0;
    voice.releaseLengthSamples = 0;
    voice.active = true;
}

void PaganAudioProcessor::releaseWavVoices(int midiChannel, int midiNote) {
    const int fadeSamples = std::max(
        1,
        juce::roundToInt(static_cast<double>(sampleRate.load()) * 0.005)
    );
    for (auto& voice : wavSampleVoices) {
        if (!voice.active || voice.midiChannel != midiChannel ||
            voice.midiNote != midiNote || voice.releaseSamplesRemaining > 0)
            continue;

        voice.releaseLengthSamples = fadeSamples;
        voice.releaseSamplesRemaining = fadeSamples;
    }
}

void PaganAudioProcessor::prepareToPlay(double newSampleRate, int samplesPerBlock) {
    sampleRate.store(std::max(8000, static_cast<int>(newSampleRate)));
    monoScratch.resize(static_cast<size_t>(std::max(1, samplesPerBlock)));
    sequencerMidiMessages.ensureSize(1024 * 1024);

    juce::String path;
    int bank = 0;
    int program = 0;
    {
        const juce::ScopedLock lock(engineLock);
        path = soundFontPath;
        if (engine != nullptr && selectedPreset >= 0 && selectedPreset < static_cast<int>(engine->presets.size())) {
            const auto& preset = engine->presets[static_cast<size_t>(selectedPreset)];
            bank = preset.bank;
            program = preset.program;
        }
    }

    if (path.isNotEmpty())
        restoreSoundFont(path, bank, program);
}

void PaganAudioProcessor::releaseResources() {}

void PaganAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        buffer.clear(channel, 0, buffer.getNumSamples());

    sequencerMidiMessages.clear();
    addSequencerEvents(sequencerMidiMessages, buffer.getNumSamples());

    if (resetWavSampleVoicesRequested.exchange(false, std::memory_order_acq_rel)) {
        for (auto& voice : wavSampleVoices) {
            const auto* oldLibrary = voice.library;
            voice.active = false;
            voice.library = nullptr;
            voice.zone = nullptr;
            if (oldLibrary != nullptr)
                oldLibrary->activeVoices.fetch_sub(1, std::memory_order_acq_rel);
        }
    }

    if (getAudioSourceMode() == AudioSourceMode::WavSamples) {
        activeWavAudioReaders.fetch_add(1, std::memory_order_seq_cst);
        processWavBlock(buffer, midiMessages, sequencerMidiMessages);
        activeWavAudioReaders.fetch_sub(1, std::memory_order_seq_cst);
    } else {
        const juce::ScopedLock lock(engineLock);
        if (engine != nullptr && engine->synth != nullptr) {
            int renderedThrough = 0;
            auto liveEvent = midiMessages.begin();
            auto sequencerEvent = sequencerMidiMessages.begin();
            const auto liveEnd = midiMessages.end();
            const auto sequencerEnd = sequencerMidiMessages.end();
            while (liveEvent != liveEnd || sequencerEvent != sequencerEnd) {
                const bool takeLiveEvent = sequencerEvent == sequencerEnd ||
                    (liveEvent != liveEnd &&
                        (*liveEvent).samplePosition <= (*sequencerEvent).samplePosition);
                const auto metadata = takeLiveEvent ? *liveEvent : *sequencerEvent;
                if (takeLiveEvent)
                    ++liveEvent;
                else
                    ++sequencerEvent;

                const int eventFrame = juce::jlimit(0, buffer.getNumSamples(), metadata.samplePosition);
                if (eventFrame > renderedThrough)
                    renderFrames(buffer, renderedThrough, eventFrame - renderedThrough);

                dispatchMidi(metadata.getMessage());
                renderedThrough = eventFrame;
            }

            if (renderedThrough < buffer.getNumSamples())
                renderFrames(buffer, renderedThrough, buffer.getNumSamples() - renderedThrough);
        }
    }

    midiMessages.clear();
    const bool midiOutputEnabled = isSequencerMidiOutputEnabled();
    const auto tuningRevisionNow = tuningRevision.load(std::memory_order_acquire);
    const auto appendTuningMessages = [&midiMessages](
        const heretic::tuning::TuningTable& tuning
    ) {
        for (const auto& packet : tuning.mtsMessages) {
            midiMessages.addEvent(
                packet.data(),
                static_cast<int>(packet.size()),
                0
            );
        }
    };
    if (sequencerMidiOutputWasEnabled && !midiOutputEnabled) {
        for (int channel = 0; channel < 16; ++channel) {
            for (int note = 0; note < 128; ++note) {
                auto& activeCount = sequencerMidiOutputActiveNotes[
                    static_cast<size_t>(channel * 128 + note)
                ];
                while (activeCount > 0) {
                    midiMessages.addEvent(juce::MidiMessage::noteOff(channel + 1, note), 0);
                    --activeCount;
                }
            }
        }
    }
    if (midiOutputEnabled) {
        const bool tuningNeedsSending =
            !sequencerMidiOutputWasEnabled ||
            tuningRevisionNow != midiOutputLastTuningRevision;
        if (tuningNeedsSending) {
            if (customTuningActive.load(std::memory_order_acquire)) {
                const auto* tuning = currentTuningTable.load(std::memory_order_acquire);
                if (tuning != nullptr) {
                    appendTuningMessages(*tuning);
                    midiOutputHasSentCustomTuning = true;
                }
            } else if (midiOutputHasSentCustomTuning) {
                appendTuningMessages(defaultTuning);
                midiOutputHasSentCustomTuning = false;
            }
            midiOutputLastTuningRevision = tuningRevisionNow;
        }
    } else if (sequencerMidiOutputWasEnabled && midiOutputHasSentCustomTuning) {
        appendTuningMessages(defaultTuning);
        midiOutputHasSentCustomTuning = false;
        midiOutputLastTuningRevision = tuningRevisionNow;
    }
    if (midiOutputEnabled) {
        const auto* tuning = currentTuningTable.load(std::memory_order_acquire);
        for (const auto metadata : sequencerMidiMessages) {
            const auto message = metadata.getMessage();
            const int channel = message.getChannel();
            const int note = message.getNoteNumber();
            if (!message.isNoteOnOrOff() ||
                channel < 1 || channel > 16 ||
                note < 0 || note > 127) {
                midiMessages.addEvent(message, metadata.samplePosition);
                continue;
            }

            auto& activeCount = sequencerMidiOutputActiveNotes[
                static_cast<size_t>((channel - 1) * 128 + note)
            ];
            if (message.isNoteOn()) {
                if (customTuningActive.load(std::memory_order_acquire) &&
                    tuning != nullptr &&
                    !tuning->mapped[static_cast<size_t>(note)]) {
                    continue;
                }
                midiMessages.addEvent(message, metadata.samplePosition);
                ++activeCount;
            } else if (message.isNoteOff() && activeCount > 0) {
                midiMessages.addEvent(message, metadata.samplePosition);
                --activeCount;
            }
        }
    }
    sequencerMidiOutputWasEnabled = midiOutputEnabled;
    sequencerMidiMessages.clear();
    if (const auto* gain = parameters.getRawParameterValue("outputGain"))
        buffer.applyGain(gain->load());
}

void PaganAudioProcessor::renderFrames(juce::AudioBuffer<float>& buffer, int startFrame, int frameCount) {
    if (frameCount <= 0 || engine == nullptr || engine->synth == nullptr)
        return;

    if (buffer.getNumChannels() >= 2) {
        fluid_synth_write_float(
            engine->synth,
            frameCount,
            buffer.getWritePointer(0, startFrame),
            0,
            1,
            buffer.getWritePointer(1, startFrame),
            0,
            1
        );
        return;
    }

    if (monoScratch.empty())
        return;

    int rendered = 0;
    while (rendered < frameCount) {
        const int chunkSize = std::min(
            frameCount - rendered,
            static_cast<int>(monoScratch.size())
        );
        auto* mono = buffer.getWritePointer(0, startFrame + rendered);
        auto* right = monoScratch.data();
        fluid_synth_write_float(engine->synth, chunkSize, mono, 0, 1, right, 0, 1);
        for (int frame = 0; frame < chunkSize; ++frame)
            mono[frame] = (mono[frame] + right[frame]) * 0.5f;
        rendered += chunkSize;
    }
}

void PaganAudioProcessor::dispatchMidi(const juce::MidiMessage& message) {
    if (message.isNoteOn()) {
        const auto* tuning = currentTuningTable.load(std::memory_order_acquire);
        if (tuning != nullptr &&
            !tuning->mapped[static_cast<size_t>(message.getNoteNumber())]) {
            return;
        }
        fluid_synth_noteon(
            engine->synth,
            message.getChannel() - 1,
            message.getNoteNumber(),
            juce::roundToInt(message.getFloatVelocity() * 127.0f)
        );
    } else if (message.isNoteOff()) {
        fluid_synth_noteoff(engine->synth, message.getChannel() - 1, message.getNoteNumber());
    } else if (message.isController()) {
        fluid_synth_cc(
            engine->synth,
            message.getChannel() - 1,
            message.getControllerNumber(),
            message.getControllerValue()
        );
    } else if (message.isProgramChange()) {
        const int channel = message.getChannel() - 1;
        const auto preset = fluid_synth_get_channel_preset(engine->synth, channel);
        const int bank = preset != nullptr ? fluid_preset_get_banknum(preset) : 0;
        fluid_synth_program_select(engine->synth, channel, engine->soundFontId, bank, message.getProgramChangeNumber());
    } else if (message.isPitchWheel()) {
        fluid_synth_pitch_bend(
            engine->synth,
            message.getChannel() - 1,
            message.getPitchWheelValue()
        );
    } else if (message.isAftertouch()) {
        fluid_synth_key_pressure(
            engine->synth,
            message.getChannel() - 1,
            message.getNoteNumber(),
            message.getAfterTouchValue()
        );
    } else if (message.isChannelPressure()) {
        fluid_synth_channel_pressure(
            engine->synth,
            message.getChannel() - 1,
            message.getChannelPressureValue()
        );
    }
}

std::unique_ptr<PaganAudioProcessor::SynthEngine> PaganAudioProcessor::createEngine(
    const juce::File& file,
    double currentSampleRate,
    juce::String& errorMessage
) {
    auto result = std::make_unique<SynthEngine>();
    result->settings = new_fluid_settings();
    if (result->settings == nullptr) {
        errorMessage = "FluidSynth could not create settings.";
        return nullptr;
    }

    fluid_settings_setnum(result->settings, "synth.sample-rate", currentSampleRate);
    fluid_settings_setnum(result->settings, "synth.gain", 0.7);
    fluid_settings_setint(result->settings, "synth.polyphony", 256);
    fluid_settings_setint(result->settings, "synth.reverb.active", 1);
    fluid_settings_setint(result->settings, "synth.chorus.active", 1);

    result->synth = new_fluid_synth(result->settings);
    if (result->synth == nullptr) {
        errorMessage = "FluidSynth could not start the synthesizer.";
        return nullptr;
    }

    result->soundFontId = fluid_synth_sfload(
        result->synth,
        file.getFullPathName().toRawUTF8(),
        1
    );
    if (result->soundFontId == FLUID_FAILED) {
        errorMessage = "FluidSynth could not load this SF2 file.";
        return nullptr;
    }

    auto* soundFont = fluid_synth_get_sfont_by_id(result->synth, result->soundFontId);
    if (soundFont == nullptr) {
        errorMessage = "The SF2 loaded but its preset list could not be read.";
        return nullptr;
    }

    fluid_sfont_iteration_start(soundFont);
    while (auto* preset = fluid_sfont_iteration_next(soundFont)) {
        result->presets.push_back({
            juce::String(fluid_preset_get_name(preset)),
            fluid_preset_get_banknum(preset),
            fluid_preset_get_num(preset)
        });
    }

    std::sort(result->presets.begin(), result->presets.end(), [](const auto& left, const auto& right) {
        if (left.bank != right.bank)
            return left.bank < right.bank;
        return left.program < right.program;
    });

    if (result->presets.empty()) {
        errorMessage = "This SF2 file contains no playable presets.";
        return nullptr;
    }

    for (int channel = 0; channel < 16; ++channel) {
        const auto& first = result->presets.front();
        fluid_synth_program_select(result->synth, channel, result->soundFontId, first.bank, first.program);
    }

    errorMessage.clear();
    return result;
}

bool PaganAudioProcessor::loadSoundFont(const juce::File& file, juce::String& errorMessage) {
    if (!file.existsAsFile() || !file.hasFileExtension("sf2")) {
        errorMessage = "Choose an existing .sf2 file.";
        return false;
    }

    auto nextEngine = createEngine(file, sampleRate.load(), errorMessage);
    if (nextEngine == nullptr)
        return false;

    std::unique_ptr<SynthEngine> previousEngine;
    {
        const juce::ScopedLock lock(engineLock);
        previousEngine = std::move(engine);
        engine = std::move(nextEngine);
        soundFontPath = file.getFullPathName();
        selectedPreset = 0;
        applyTuningToEngineLocked();
    }
    return true;
}

juce::String PaganAudioProcessor::getSoundFontPath() const {
    const juce::ScopedLock lock(engineLock);
    return soundFontPath;
}

void PaganAudioProcessor::setAudioSourceMode(AudioSourceMode mode) {
    const auto value = mode == AudioSourceMode::WavSamples
        ? AudioSourceMode::WavSamples
        : AudioSourceMode::SoundFont;
    const int newValue = static_cast<int>(value);
    if (audioSourceMode.exchange(newValue, std::memory_order_acq_rel) == newValue)
        return;

    resetWavSampleVoicesRequested.store(true, std::memory_order_release);
    if (value == AudioSourceMode::WavSamples) {
        const juce::ScopedLock lock(engineLock);
        if (engine != nullptr && engine->synth != nullptr) {
            for (int channel = 0; channel < 16; ++channel)
                fluid_synth_all_sounds_off(engine->synth, channel);
        }
    }
}

PaganAudioProcessor::AudioSourceMode PaganAudioProcessor::getAudioSourceMode() const {
    return audioSourceMode.load(std::memory_order_acquire) ==
            static_cast<int>(AudioSourceMode::WavSamples)
        ? AudioSourceMode::WavSamples
        : AudioSourceMode::SoundFont;
}

void PaganAudioProcessor::setWavPlaybackMode(WavPlaybackMode mode) {
    const int value = juce::jlimit(
        static_cast<int>(WavPlaybackMode::PitchAcrossNotes),
        static_cast<int>(WavPlaybackMode::KeyMapped),
        static_cast<int>(mode)
    );
    if (wavPlaybackMode.exchange(value, std::memory_order_acq_rel) != value)
        resetWavSampleVoicesRequested.store(true, std::memory_order_release);
}

PaganAudioProcessor::WavPlaybackMode PaganAudioProcessor::getWavPlaybackMode() const {
    return static_cast<WavPlaybackMode>(juce::jlimit(
        static_cast<int>(WavPlaybackMode::PitchAcrossNotes),
        static_cast<int>(WavPlaybackMode::KeyMapped),
        wavPlaybackMode.load(std::memory_order_acquire)
    ));
}

int PaganAudioProcessor::getSingleWavRootKey() const {
    return juce::jlimit(0, 127, singleWavRootKey.load(std::memory_order_acquire));
}

void PaganAudioProcessor::setSingleWavRootKey(int midiNote) {
    singleWavRootKey.store(juce::jlimit(0, 127, midiNote), std::memory_order_release);
}

bool PaganAudioProcessor::decodeWavSample(
    const juce::File& file,
    WavSampleZone& zone,
    juce::String& errorMessage
) {
    if (!file.existsAsFile() || !file.hasFileExtension("wav")) {
        errorMessage = "Choose an existing WAV file.";
        return false;
    }

    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (reader == nullptr) {
        errorMessage = "Heretic could not read this WAV file.";
        return false;
    }

    if (reader->sampleRate <= 0.0 || reader->numChannels == 0 ||
        reader->lengthInSamples <= 0 ||
        reader->lengthInSamples > std::numeric_limits<int>::max()) {
        errorMessage = "This WAV file has invalid audio dimensions.";
        return false;
    }

    const int channelCount = reader->numChannels > 1 ? 2 : 1;
    const auto estimatedBytes = static_cast<std::uint64_t>(reader->lengthInSamples) *
        static_cast<std::uint64_t>(channelCount) * sizeof(float);
    constexpr std::uint64_t maxSampleBytes = 128ULL * 1024ULL * 1024ULL;
    if (estimatedBytes > maxSampleBytes) {
        errorMessage = "This WAV is over the 128 MB in-memory sample limit.";
        return false;
    }

    std::shared_ptr<juce::AudioBuffer<float>> audio;
    try {
        audio = std::make_shared<juce::AudioBuffer<float>>(
            channelCount,
            static_cast<int>(reader->lengthInSamples)
        );
    } catch (const std::bad_alloc&) {
        errorMessage = "There is not enough memory to load this WAV.";
        return false;
    }
    audio->clear();
    if (!reader->read(
            audio.get(),
            0,
            static_cast<int>(reader->lengthInSamples),
            0,
            true,
            true
        )) {
        errorMessage = "Heretic could not decode the WAV audio.";
        return false;
    }

    zone.info.filePath = file.getFullPathName();
    zone.audio = std::move(audio);
    zone.sampleRate = reader->sampleRate;
    errorMessage.clear();
    return true;
}

void PaganAudioProcessor::publishWavSampleLibrary(
    std::unique_ptr<WavSampleLibrary> library
) {
    if (library == nullptr)
        return;

    const auto* publishedLibrary = library.get();
    {
        const juce::ScopedLock lock(wavSampleLibraryLock);
        wavSampleLibraryVersions.push_back(std::move(library));
        currentWavSampleLibrary.store(publishedLibrary, std::memory_order_release);
    }
    collectRetiredWavSampleLibraries();
}

bool PaganAudioProcessor::loadWavSample(
    const juce::File& file,
    int lowKey,
    int highKey,
    int rootKey,
    bool replaceAll,
    juce::String& errorMessage
) {
    const juce::ScopedLock editLock(wavSampleEditLock);
    if (lowKey < 0 || highKey > 127 || lowKey > highKey ||
        rootKey < 0 || rootKey > 127) {
        errorMessage = "MIDI keys must be from 0 to 127, with the low key no higher than the high key.";
        return false;
    }
    if (!replaceAll && getWavPlaybackMode() != WavPlaybackMode::KeyMapped) {
        errorMessage = "Choose Key/range map mode before adding another WAV.";
        return false;
    }

    const auto* current = currentWavSampleLibrary.load(std::memory_order_acquire);
    if (!replaceAll && current != nullptr) {
        if (static_cast<int>(current->zones.size()) >= maxWavSampleZones) {
            errorMessage = "A key map can contain up to 128 WAV samples.";
            return false;
        }
        for (const auto& zone : current->zones) {
            if (lowKey <= zone.info.highKey && highKey >= zone.info.lowKey) {
                errorMessage = "That MIDI key range overlaps an existing WAV mapping.";
                return false;
            }
        }
    }

    WavSampleZone newZone;
    newZone.info.lowKey = lowKey;
    newZone.info.highKey = highKey;
    newZone.info.rootKey = rootKey;
    if (!decodeWavSample(file, newZone, errorMessage))
        return false;

    auto nextLibrary = std::make_unique<WavSampleLibrary>();
    if (!replaceAll && current != nullptr)
        nextLibrary->zones = current->zones;
    nextLibrary->zones.push_back(std::move(newZone));
    publishWavSampleLibrary(std::move(nextLibrary));
    errorMessage.clear();
    return true;
}

bool PaganAudioProcessor::updateWavSampleZone(
    int zoneIndex,
    int lowKey,
    int highKey,
    int rootKey,
    juce::String& errorMessage
) {
    const juce::ScopedLock editLock(wavSampleEditLock);
    if (lowKey < 0 || highKey > 127 || lowKey > highKey ||
        rootKey < 0 || rootKey > 127) {
        errorMessage = "MIDI keys must be from 0 to 127, with the low key no higher than the high key.";
        return false;
    }

    const auto* current = currentWavSampleLibrary.load(std::memory_order_acquire);
    if (current == nullptr || zoneIndex < 0 ||
        zoneIndex >= static_cast<int>(current->zones.size())) {
        errorMessage = "Select a mapped WAV before editing its range.";
        return false;
    }
    for (int index = 0; index < static_cast<int>(current->zones.size()); ++index) {
        if (index == zoneIndex)
            continue;
        const auto& zone = current->zones[static_cast<size_t>(index)];
        if (lowKey <= zone.info.highKey && highKey >= zone.info.lowKey) {
            errorMessage = "That MIDI key range overlaps an existing WAV mapping.";
            return false;
        }
    }

    auto nextLibrary = std::make_unique<WavSampleLibrary>();
    nextLibrary->zones = current->zones;
    auto& updated = nextLibrary->zones[static_cast<size_t>(zoneIndex)];
    updated.info.lowKey = lowKey;
    updated.info.highKey = highKey;
    updated.info.rootKey = rootKey;
    publishWavSampleLibrary(std::move(nextLibrary));
    errorMessage.clear();
    return true;
}

void PaganAudioProcessor::removeWavSampleZone(int zoneIndex) {
    const juce::ScopedLock editLock(wavSampleEditLock);
    const auto* current = currentWavSampleLibrary.load(std::memory_order_acquire);
    if (current == nullptr || zoneIndex < 0 ||
        zoneIndex >= static_cast<int>(current->zones.size()))
        return;

    auto nextLibrary = std::make_unique<WavSampleLibrary>();
    nextLibrary->zones = current->zones;
    nextLibrary->zones.erase(nextLibrary->zones.begin() + zoneIndex);
    publishWavSampleLibrary(std::move(nextLibrary));
}

void PaganAudioProcessor::restoreWavSampleZones(
    const std::vector<WavSampleZoneInfo>& zones
) {
    const juce::ScopedLock editLock(wavSampleEditLock);
    auto library = std::make_unique<WavSampleLibrary>();
    const int zoneCount = juce::jmin(
        maxWavSampleZones,
        static_cast<int>(zones.size())
    );
    library->zones.reserve(static_cast<size_t>(zoneCount));
    for (int index = 0; index < zoneCount; ++index) {
        auto info = zones[static_cast<size_t>(index)];
        info.lowKey = juce::jlimit(0, 127, info.lowKey);
        info.highKey = juce::jlimit(info.lowKey, 127, info.highKey);
        info.rootKey = juce::jlimit(0, 127, info.rootKey);
        if (info.filePath.isEmpty())
            continue;

        WavSampleZone zone;
        zone.info = info;
        juce::String ignoredError;
        decodeWavSample(juce::File(info.filePath), zone, ignoredError);
        library->zones.push_back(std::move(zone));
    }
    publishWavSampleLibrary(std::move(library));
}

int PaganAudioProcessor::getWavSampleZoneCount() const {
    const juce::ScopedLock lock(wavSampleLibraryLock);
    const auto* library = currentWavSampleLibrary.load(std::memory_order_acquire);
    return library != nullptr ? static_cast<int>(library->zones.size()) : 0;
}

PaganAudioProcessor::WavSampleZoneInfo PaganAudioProcessor::getWavSampleZoneInfo(
    int zoneIndex
) const {
    const juce::ScopedLock lock(wavSampleLibraryLock);
    const auto* library = currentWavSampleLibrary.load(std::memory_order_acquire);
    if (library == nullptr || zoneIndex < 0 ||
        zoneIndex >= static_cast<int>(library->zones.size()))
        return {};
    return library->zones[static_cast<size_t>(zoneIndex)].info;
}

juce::String PaganAudioProcessor::getWavSampleZoneName(int zoneIndex) const {
    const auto info = getWavSampleZoneInfo(zoneIndex);
    if (info.filePath.isEmpty())
        return {};
    const auto fileName = juce::File(info.filePath).getFileName();
    return juce::String(info.lowKey) + "-" + juce::String(info.highKey) +
        "  " + fileName;
}

bool PaganAudioProcessor::hasPlayableSource() const {
    if (getAudioSourceMode() == AudioSourceMode::SoundFont) {
        const juce::ScopedLock lock(engineLock);
        return engine != nullptr && engine->synth != nullptr;
    }

    const juce::ScopedLock lock(wavSampleLibraryLock);
    const auto* library = currentWavSampleLibrary.load(std::memory_order_acquire);
    if (library == nullptr)
        return false;
    if (getWavPlaybackMode() != WavPlaybackMode::KeyMapped)
        return !library->zones.empty() && library->zones.front().audio != nullptr;
    return std::any_of(
        library->zones.begin(),
        library->zones.end(),
        [](const auto& zone) { return zone.audio != nullptr; }
    );
}

void PaganAudioProcessor::collectRetiredWavSampleLibraries() {
    if (activeWavAudioReaders.load(std::memory_order_seq_cst) != 0)
        return;

    const juce::ScopedLock lock(wavSampleLibraryLock);
    if (activeWavAudioReaders.load(std::memory_order_seq_cst) != 0)
        return;
    const auto* current = currentWavSampleLibrary.load(std::memory_order_acquire);
    auto& versions = wavSampleLibraryVersions;
    versions.erase(
        std::remove_if(
            versions.begin(),
            versions.end(),
            [current](const auto& library) {
                return library.get() != current &&
                    library->activeVoices.load(std::memory_order_acquire) == 0;
            }
        ),
        versions.end()
    );
}

bool PaganAudioProcessor::loadScalaTuning(
    const juce::File& scaleFile,
    const juce::File& keyboardMapFile,
    juce::String& errorMessage
) {
    constexpr juce::int64 maximumFileBytes = 1024 * 1024;
    const auto fail = [this, &errorMessage](const juce::String& message) {
        errorMessage = message;
        const juce::ScopedLock lock(engineLock);
        tuningErrorMessage = message;
        return false;
    };

    if (!scaleFile.existsAsFile() || !scaleFile.hasFileExtension("scl"))
        return fail("Choose an existing Scala .scl scale file.");
    if (scaleFile.getSize() <= 0 || scaleFile.getSize() > maximumFileBytes)
        return fail("The .scl file is empty or too large to load.");
    if (keyboardMapFile != juce::File{} &&
        (!keyboardMapFile.existsAsFile() ||
            !keyboardMapFile.hasFileExtension("kbm") ||
            keyboardMapFile.getSize() <= 0 ||
            keyboardMapFile.getSize() > maximumFileBytes)) {
        return fail("Choose an existing .kbm file that is smaller than 1 MB.");
    }

    const auto scaleText = scaleFile.loadFileAsString();
    const auto keyboardMapText = keyboardMapFile == juce::File{}
        ? juce::String{}
        : keyboardMapFile.loadFileAsString();
    heretic::tuning::TuningTable parsed;
    std::string parserError;
    if (!heretic::tuning::parseScala(
            scaleText.toStdString(),
            keyboardMapText.toStdString(),
            parsed,
            parserError)) {
        return fail(juce::String(parserError));
    }

    auto nextTuning = std::make_unique<heretic::tuning::TuningTable>(std::move(parsed));
    const auto* tuningPointer = nextTuning.get();
    const juce::ScopedLock lock(engineLock);
    tuningTableVersions.push_back(std::move(nextTuning));
    currentTuningTable.store(tuningPointer, std::memory_order_release);
    customTuningActive.store(true, std::memory_order_release);
    tuningRevision.fetch_add(1, std::memory_order_acq_rel);
    scalaFilePath = scaleFile.getFullPathName();
    keyboardMapFilePath = keyboardMapFile == juce::File{}
        ? juce::String{}
        : keyboardMapFile.getFullPathName();
    tuningDisplayName = juce::String(tuningPointer->name);
    tuningStatusMessage = keyboardMapFilePath.isEmpty()
        ? "SCL loaded; KBM optional (without KBM, C4 is the root)."
        : "SCL scale and KBM keyboard map loaded.";
    tuningErrorMessage.clear();
    applyTuningToEngineLocked();
    errorMessage.clear();
    return true;
}

bool PaganAudioProcessor::loadScalaKeyboardMap(
    const juce::File& keyboardMapFile,
    juce::String& errorMessage
) {
    juce::String scalePath;
    {
        const juce::ScopedLock lock(engineLock);
        scalePath = scalaFilePath;
    }
    if (scalePath.isEmpty()) {
        errorMessage = "Load a Scala .scl scale before loading a .kbm map.";
        const juce::ScopedLock lock(engineLock);
        tuningErrorMessage = errorMessage;
        return false;
    }
    return loadScalaTuning(juce::File(scalePath), keyboardMapFile, errorMessage);
}

void PaganAudioProcessor::clearScalaTuning() {
    const juce::ScopedLock lock(engineLock);
    currentTuningTable.store(&defaultTuning, std::memory_order_release);
    customTuningActive.store(false, std::memory_order_release);
    tuningRevision.fetch_add(1, std::memory_order_acq_rel);
    scalaFilePath.clear();
    keyboardMapFilePath.clear();
    tuningDisplayName = "12-tone equal temperament";
    tuningStatusMessage = "12-TET is active. Load SCL first to enable KBM.";
    tuningErrorMessage.clear();
    applyTuningToEngineLocked();
}

bool PaganAudioProcessor::hasCustomTuning() const {
    return customTuningActive.load(std::memory_order_acquire);
}

bool PaganAudioProcessor::hasTuningError() const {
    const juce::ScopedLock lock(engineLock);
    return tuningErrorMessage.isNotEmpty();
}

juce::String PaganAudioProcessor::getTuningDisplayName() const {
    const juce::ScopedLock lock(engineLock);
    return tuningDisplayName;
}

juce::String PaganAudioProcessor::getTuningStatusMessage() const {
    const juce::ScopedLock lock(engineLock);
    return tuningErrorMessage.isNotEmpty() ? tuningErrorMessage : tuningStatusMessage;
}

void PaganAudioProcessor::applyTuningToEngineLocked() {
    if (engine == nullptr || engine->synth == nullptr)
        return;

    if (!customTuningActive.load(std::memory_order_acquire)) {
        for (int channel = 0; channel < 16; ++channel)
            fluid_synth_deactivate_tuning(engine->synth, channel, 1);
        return;
    }

    const auto* tuning = currentTuningTable.load(std::memory_order_acquire);
    if (tuning == nullptr)
        return;

    std::array<double, 128> pitchesInCents{};
    constexpr double midiZeroFrequencyHz = 8.175798915643707;
    for (size_t note = 0; note < pitchesInCents.size(); ++note) {
        const double frequency = tuning->frequencyHz[note];
        pitchesInCents[note] = 1200.0 * std::log2(frequency / midiZeroFrequencyHz);
    }
    if (fluid_synth_activate_key_tuning(
            engine->synth,
            0,
            0,
            tuning->name.c_str(),
            pitchesInCents.data(),
            1
        ) == FLUID_FAILED) {
        tuningErrorMessage = "WAV tuning loaded, but FluidSynth could not activate it.";
    } else {
        tuningErrorMessage.clear();
    }
}

std::vector<PaganPreset> PaganAudioProcessor::getPresets() const {
    const juce::ScopedLock lock(engineLock);
    return engine != nullptr ? engine->presets : std::vector<PaganPreset>{};
}

int PaganAudioProcessor::getCurrentPreset() const {
    const juce::ScopedLock lock(engineLock);
    return selectedPreset;
}

void PaganAudioProcessor::selectPresetLocked(int index) {
    if (engine == nullptr || engine->presets.empty() || index < 0 || index >= static_cast<int>(engine->presets.size()))
        return;

    selectedPreset = index;
    const auto& preset = engine->presets[static_cast<size_t>(index)];
    for (int channel = 0; channel < 16; ++channel)
        fluid_synth_program_select(engine->synth, channel, engine->soundFontId, preset.bank, preset.program);
}

void PaganAudioProcessor::selectPreset(int index) {
    const juce::ScopedLock lock(engineLock);
    selectPresetLocked(index);
}

juce::AudioProcessorValueTreeState& PaganAudioProcessor::getParameters() { return parameters; }

bool PaganAudioProcessor::isSequencerPlaying() const {
    return sequencerPlaying.load();
}

void PaganAudioProcessor::setSequencerPlaying(bool shouldPlay) {
    const bool wasPlaying = sequencerPlaying.exchange(shouldPlay);
    if (shouldPlay && !wasPlaying)
        sequencerResetRequested.store(true);
}

PaganAudioProcessor::BeatDurationState PaganAudioProcessor::getBeatDurations() const {
    BeatDurationState durations{};
    for (size_t beat = 0; beat < durations.size(); ++beat)
        durations[beat] = beatDurations[beat].load(std::memory_order_acquire);
    return durations;
}

std::int64_t PaganAudioProcessor::getBarDurationTicks() const {
    const auto durations = getBeatDurations();
    return std::accumulate(durations.begin(), durations.end(), std::int64_t{0});
}

std::int64_t PaganAudioProcessor::patternTickToTimeTick(std::int64_t patternTick) const {
    const auto safeTick = juce::jlimit<std::int64_t>(0, ticksPerBar, patternTick);
    const auto durations = getBeatDurations();
    std::int64_t timeStart = 0;
    for (size_t beat = 0; beat < durations.size(); ++beat) {
        const auto patternStart = static_cast<std::int64_t>(beat) * ticksPerBeat;
        const auto patternEnd = patternStart + ticksPerBeat;
        if (safeTick <= patternEnd) {
            const auto localPatternTick = safeTick - patternStart;
            return timeStart + localPatternTick * durations[beat] / ticksPerBeat;
        }
        timeStart += durations[beat];
    }
    return timeStart;
}

std::int64_t PaganAudioProcessor::timeTickToPatternTick(std::int64_t timeTick) const {
    const auto durations = getBeatDurations();
    const auto safeTick = juce::jlimit<std::int64_t>(
        0,
        std::accumulate(durations.begin(), durations.end(), std::int64_t{0}),
        timeTick
    );
    std::int64_t timeStart = 0;
    for (size_t beat = 0; beat < durations.size(); ++beat) {
        const auto timeEnd = timeStart + durations[beat];
        if (safeTick <= timeEnd) {
            const auto localTimeTick = safeTick - timeStart;
            const auto localPatternTick =
                localTimeTick * ticksPerBeat / std::max<std::int64_t>(1, durations[beat]);
            return static_cast<std::int64_t>(beat) * ticksPerBeat + localPatternTick;
        }
        timeStart = timeEnd;
    }
    return ticksPerBar;
}

double PaganAudioProcessor::getBeatTimeScaleForPatternTick(std::int64_t patternTick) const {
    const auto safeTick = juce::jlimit<std::int64_t>(0, ticksPerBar - 1, patternTick);
    const auto beat = static_cast<size_t>(safeTick / ticksPerBeat);
    return static_cast<double>(beatDurations[beat].load(std::memory_order_acquire)) /
        static_cast<double>(ticksPerBeat);
}

void PaganAudioProcessor::setBeatDurationTicks(int beat, std::int64_t durationTicks) {
    if (beat < 0 || beat >= static_cast<int>(beatDurations.size()))
        return;
    beatDurations[static_cast<size_t>(beat)].store(
        juce::jlimit(minimumBeatDurationTicks, maximumBeatDurationTicks, durationTicks),
        std::memory_order_release
    );
}

bool PaganAudioProcessor::isSequencerMidiOutputEnabled() const {
    return sequencerMidiOutputEnabled.load(std::memory_order_acquire);
}

void PaganAudioProcessor::setSequencerMidiOutputEnabled(bool enabled) {
    sequencerMidiOutputEnabled.store(enabled, std::memory_order_release);
}

int PaganAudioProcessor::getSequencerTempo() const {
    return sequencerTempo.load();
}

void PaganAudioProcessor::setSequencerTempo(int beatsPerMinute) {
    sequencerTempo.store(juce::jlimit(40, 240, beatsPerMinute));
}

int PaganAudioProcessor::getSequencerOctave() const {
    return sequencerOctave.load();
}

void PaganAudioProcessor::setSequencerOctave(int octave) {
    sequencerOctave.store(juce::jlimit(1, 7, octave));
}

bool PaganAudioProcessor::isSequencerStepActive(int track, int row, int step) const {
    const auto startTick = static_cast<std::int64_t>(step) * (ticksPerBar / sequencerStepCount);
    for (int index = 0; index < maxNotesPerTrack; ++index) {
        const auto note = getNoteEvent(track, index);
        if (note.active && note.row == row && note.startTick == startTick)
            return true;
    }
    return false;
}

int PaganAudioProcessor::getSequencerNoteLength(int track, int row, int step) const {
    if (step < 0 || step >= sequencerStepCount)
        return 0;
    const auto startTick = static_cast<std::int64_t>(step) * (ticksPerBar / sequencerStepCount);
    for (int index = 0; index < maxNotesPerTrack; ++index) {
        const auto note = getNoteEvent(track, index);
        if (note.active && note.row == row && note.startTick == startTick)
            return static_cast<int>(note.durationTicks / (ticksPerBar / sequencerStepCount));
    }
    return 0;
}

void PaganAudioProcessor::setSequencerStepActive(int track, int row, int step, bool isActive) {
    setSequencerNoteLength(track, row, step, isActive ? 1 : 0);
}

void PaganAudioProcessor::setSequencerNoteLength(int track, int row, int step, int length) {
    if (track < 0 || track >= sequencerTrackCount || row < 0 ||
        row >= sequencerPitchRowCount || step < 0 || step >= sequencerStepCount)
        return;

    const auto startTick = static_cast<std::int64_t>(step) * (ticksPerBar / sequencerStepCount);
    for (int index = 0; index < maxNotesPerTrack; ++index) {
        auto note = getNoteEvent(track, index);
        if (note.active && note.row == row && note.startTick == startTick) {
            if (length <= 0) {
                removeNoteEvent(track, index);
                return;
            }
            note.durationTicks = static_cast<std::int64_t>(length) *
                (ticksPerBar / sequencerStepCount);
            setNoteEvent(track, index, note);
            return;
        }
    }
    if (length > 0) {
        NoteEventState note;
        note.active = true;
        note.row = row;
        note.startTick = startTick;
        note.durationTicks = static_cast<std::int64_t>(length) *
            (ticksPerBar / sequencerStepCount);
        note.anchorCellTicks = ticksPerBar / sequencerStepCount;
        addNoteEvent(track, note);
    }
}

PaganAudioProcessor::NoteEventState PaganAudioProcessor::getNoteEvent(
    int track,
    int eventIndex
) const {
    NoteEventState note;
    if (track < 0 || track >= sequencerTrackCount ||
        eventIndex < 0 || eventIndex >= maxNotesPerTrack)
        return note;

    const auto& source = sequencerNotes[static_cast<size_t>(
        track * maxNotesPerTrack + eventIndex
    )];
    note.active = source.active.load(std::memory_order_acquire);
    if (!note.active)
        return note;
    note.row = source.row.load(std::memory_order_relaxed);
    note.startTick = source.startTick.load(std::memory_order_relaxed);
    note.durationTicks = source.durationTicks.load(std::memory_order_relaxed);
    note.anchorCellTicks = source.anchorCellTicks.load(std::memory_order_relaxed);
    note.offsetAmount = source.offsetAmount.load(std::memory_order_relaxed);
    note.offsetDirection = source.offsetDirection.load(std::memory_order_relaxed);
    note.playChancePercent = source.playChancePercent.load(std::memory_order_relaxed);
    note.offsetMode = static_cast<OffsetMode>(source.offsetMode.load(std::memory_order_relaxed));
    return note;
}

int PaganAudioProcessor::addNoteEvent(int track, const NoteEventState& note) {
    if (track < 0 || track >= sequencerTrackCount || !note.active)
        return -1;
    for (int index = 0; index < maxNotesPerTrack; ++index) {
        if (!sequencerNotes[static_cast<size_t>(
                track * maxNotesPerTrack + index
            )].active.load(std::memory_order_acquire)) {
            setNoteEvent(track, index, note);
            return index;
        }
    }
    return -1;
}

void PaganAudioProcessor::setNoteEvent(int track, int eventIndex, const NoteEventState& note) {
    if (track < 0 || track >= sequencerTrackCount ||
        eventIndex < 0 || eventIndex >= maxNotesPerTrack)
        return;

    auto& target = sequencerNotes[static_cast<size_t>(
        track * maxNotesPerTrack + eventIndex
    )];
    target.active.store(false, std::memory_order_release);
    if (!note.active)
        return;

    const auto startTick = juce::jlimit<std::int64_t>(0, ticksPerBar - 1, note.startTick);
    target.row.store(juce::jlimit(0, sequencerPitchRowCount - 1, note.row), std::memory_order_relaxed);
    target.startTick.store(startTick, std::memory_order_relaxed);

    std::int64_t maximumDuration = ticksPerBar - startTick;
    const int safeRow = juce::jlimit(0, sequencerPitchRowCount - 1, note.row);
    for (int otherIndex = 0; otherIndex < maxNotesPerTrack; ++otherIndex) {
        if (otherIndex == eventIndex)
            continue;
        const auto other = getNoteEvent(track, otherIndex);
        if (!other.active || other.row != safeRow)
            continue;
        if (other.startTick > startTick) {
            maximumDuration = std::min(maximumDuration, other.startTick - startTick);
        } else if (other.startTick < startTick &&
                   other.startTick + other.durationTicks > startTick) {
            auto& previous = sequencerNotes[static_cast<size_t>(
                track * maxNotesPerTrack + otherIndex
            )];
            previous.durationTicks.store(startTick - other.startTick, std::memory_order_relaxed);
        }
    }
    target.durationTicks.store(
        juce::jlimit<std::int64_t>(1, maximumDuration, note.durationTicks),
        std::memory_order_relaxed
    );
    target.anchorCellTicks.store(
        juce::jlimit<std::int64_t>(1, ticksPerBar, note.anchorCellTicks),
        std::memory_order_relaxed
    );
    const int maxOffset = note.offsetMode == OffsetMode::Milliseconds ? 99 : 9;
    target.offsetAmount.store(juce::jlimit(0, maxOffset, note.offsetAmount), std::memory_order_relaxed);
    target.offsetDirection.store(juce::jlimit(-1, 1, note.offsetDirection), std::memory_order_relaxed);
    target.playChancePercent.store(
        juce::jlimit(0, 100, note.playChancePercent),
        std::memory_order_relaxed
    );
    target.offsetMode.store(
        static_cast<int>(note.offsetMode == OffsetMode::Milliseconds
            ? OffsetMode::Milliseconds
            : OffsetMode::CellFraction),
        std::memory_order_relaxed
    );
    target.active.store(true, std::memory_order_release);
}

void PaganAudioProcessor::removeNoteEvent(int track, int eventIndex) {
    if (track < 0 || track >= sequencerTrackCount ||
        eventIndex < 0 || eventIndex >= maxNotesPerTrack)
        return;
    sequencerNotes[static_cast<size_t>(
        track * maxNotesPerTrack + eventIndex
    )].active.store(false, std::memory_order_release);
}

PaganAudioProcessor::SubdivisionNodeState PaganAudioProcessor::getSubdivisionNode(
    int track,
    int nodeIndex
) const {
    SubdivisionNodeState node;
    if (track < 0 || track >= sequencerTrackCount ||
        nodeIndex < 0 || nodeIndex >= maxSubdivisionNodesPerTrack)
        return node;

    const auto& source = subdivisionNodes[static_cast<size_t>(
        track * maxSubdivisionNodesPerTrack + nodeIndex
    )];
    node.active = source.active.load(std::memory_order_acquire);
    if (node.active) {
        node.startTick = source.startTick.load(std::memory_order_relaxed);
        node.lengthTicks = source.lengthTicks.load(std::memory_order_relaxed);
        node.count = juce::jlimit(
            2,
            maxSubdivisionChildren,
            source.count.load(std::memory_order_relaxed)
        );
        std::int64_t childLengthSum = 0;
        bool validChildLengths = node.count >= 2 &&
            node.count <= maxSubdivisionChildren;
        for (int child = 0; child < maxSubdivisionChildren; ++child) {
            node.childLengths[static_cast<size_t>(child)] =
                source.childLengths[static_cast<size_t>(child)].load(std::memory_order_relaxed);
            if (child < node.count) {
                validChildLengths = validChildLengths &&
                    node.childLengths[static_cast<size_t>(child)] > 0;
                childLengthSum += node.childLengths[static_cast<size_t>(child)];
            }
        }
        validChildLengths = validChildLengths && childLengthSum == node.lengthTicks;
        if (!validChildLengths) {
            for (int child = 0; child < node.count; ++child) {
                const auto start = node.lengthTicks * child / node.count;
                const auto end = node.lengthTicks * (child + 1) / node.count;
                node.childLengths[static_cast<size_t>(child)] = end - start;
            }
        }
    }
    return node;
}

void PaganAudioProcessor::setSubdivisionNode(
    int track,
    int nodeIndex,
    const SubdivisionNodeState& node
) {
    if (track < 0 || track >= sequencerTrackCount ||
        nodeIndex < 0 || nodeIndex >= maxSubdivisionNodesPerTrack)
        return;
    auto& target = subdivisionNodes[static_cast<size_t>(
        track * maxSubdivisionNodesPerTrack + nodeIndex
    )];
    target.active.store(false, std::memory_order_release);
    if (!node.active || node.lengthTicks <= 0 || node.startTick < 0 ||
        node.startTick + node.lengthTicks > ticksPerBar)
        return;

    const int count = juce::jlimit(2, maxSubdivisionChildren, node.count);
    std::int64_t total = 0;
    bool validLengths = true;
    for (int child = 0; child < count; ++child) {
        const auto length = node.childLengths[static_cast<size_t>(child)];
        validLengths = validLengths && length > 0;
        total += length;
    }
    validLengths = validLengths && total == node.lengthTicks;

    target.startTick.store(node.startTick, std::memory_order_relaxed);
    target.lengthTicks.store(node.lengthTicks, std::memory_order_relaxed);
    target.count.store(count, std::memory_order_relaxed);
    for (int child = 0; child < maxSubdivisionChildren; ++child) {
        std::int64_t childLength = 0;
        if (child < count) {
            if (validLengths) {
                childLength = node.childLengths[static_cast<size_t>(child)];
            } else {
                const auto start = node.lengthTicks * child / count;
                const auto end = node.lengthTicks * (child + 1) / count;
                childLength = end - start;
            }
        }
        target.childLengths[static_cast<size_t>(child)].store(
            childLength,
            std::memory_order_relaxed
        );
    }
    target.active.store(true, std::memory_order_release);
}

void PaganAudioProcessor::setSubdivisionForCell(
    int track,
    std::int64_t startTick,
    std::int64_t lengthTicks,
    int count
) {
    if (track < 0 || track >= sequencerTrackCount || lengthTicks <= 0 ||
        startTick < 0 || startTick + lengthTicks > ticksPerBar)
        return;

    const int safeCount = count <= 1 ? 0 : juce::jlimit(2, 16, count);
    int targetIndex = -1;
    for (int index = 0; index < maxSubdivisionNodesPerTrack; ++index) {
        const auto node = getSubdivisionNode(track, index);
        if (node.active && node.startTick == startTick && node.lengthTicks == lengthTicks) {
            targetIndex = index;
            break;
        }
    }

    for (int index = 0; index < maxSubdivisionNodesPerTrack; ++index) {
        const auto node = getSubdivisionNode(track, index);
        if (!node.active || (targetIndex >= 0 && index == targetIndex))
            continue;
        if (node.startTick >= startTick &&
            node.startTick + node.lengthTicks <= startTick + lengthTicks) {
            subdivisionNodes[static_cast<size_t>(
                track * maxSubdivisionNodesPerTrack + index
            )].active.store(false, std::memory_order_release);
        }
    }

    for (int index = 0; index < maxColumnTimingsPerTrack; ++index) {
        const auto timing = getColumnTiming(track, index);
        if (!timing.active ||
            timing.startTick < startTick ||
            timing.startTick + timing.lengthTicks > startTick + lengthTicks ||
            (timing.startTick == startTick && timing.lengthTicks == lengthTicks))
            continue;
        columnTimings[static_cast<size_t>(
            track * maxColumnTimingsPerTrack + index
        )].active.store(false, std::memory_order_release);
    }

    if (safeCount == 0) {
        if (targetIndex >= 0)
            subdivisionNodes[static_cast<size_t>(
                track * maxSubdivisionNodesPerTrack + targetIndex
            )].active.store(false, std::memory_order_release);
        return;
    }

    if (targetIndex < 0) {
        for (int index = 0; index < maxSubdivisionNodesPerTrack; ++index) {
            if (!subdivisionNodes[static_cast<size_t>(
                    track * maxSubdivisionNodesPerTrack + index
                )].active.load(std::memory_order_acquire)) {
                targetIndex = index;
                break;
            }
        }
    }
    if (targetIndex < 0)
        return;

    SubdivisionNodeState target;
    target.active = true;
    target.startTick = startTick;
    target.lengthTicks = lengthTicks;
    target.count = safeCount;
    for (int child = 0; child < safeCount; ++child) {
        const auto childStart = lengthTicks * child / safeCount;
        const auto childEnd = lengthTicks * (child + 1) / safeCount;
        target.childLengths[static_cast<size_t>(child)] = childEnd - childStart;
    }
    setSubdivisionNode(track, targetIndex, target);
}

bool PaganAudioProcessor::findSubdivisionWidthAdjustment(
    int track,
    std::int64_t startTick,
    std::int64_t lengthTicks,
    int widthDirection,
    int amount,
    bool takeFromNext,
    int& nodeIndex,
    int& selectedChild,
    int& donorChild,
    std::int64_t& delta,
    juce::String& errorMessage
) const {
    nodeIndex = -1;
    selectedChild = -1;
    donorChild = -1;
    delta = 0;
    if (track < 0 || track >= sequencerTrackCount ||
        widthDirection == 0 || (widthDirection != -1 && widthDirection != 1) ||
        amount < 1 || amount > 9) {
        errorMessage = "Choose a width command and an amount from 1 to 9.";
        return false;
    }

    for (int index = 0; index < maxSubdivisionNodesPerTrack; ++index) {
        const auto node = getSubdivisionNode(track, index);
        if (!node.active)
            continue;
        auto childStart = node.startTick;
        for (int child = 0; child < node.count; ++child) {
            const auto childLength = node.childLengths[static_cast<size_t>(child)];
            if (childStart == startTick && childLength == lengthTicks) {
                nodeIndex = index;
                selectedChild = child;
                break;
            }
            childStart += childLength;
        }
        if (nodeIndex >= 0)
            break;
    }
    if (nodeIndex < 0) {
        errorMessage = "Select a subdivided cell before changing its width.";
        return false;
    }

    const auto node = getSubdivisionNode(track, nodeIndex);
    if (takeFromNext) {
        donorChild = selectedChild + 1;
        if (donorChild >= node.count) {
            errorMessage = "There is no next cell in this subdivision.";
            return false;
        }
    } else if (selectedChild < node.count - 1) {
        donorChild = node.count - 1;
    } else {
        donorChild = selectedChild - 1;
    }
    if (donorChild < 0 || donorChild >= node.count || donorChild == selectedChild) {
        errorMessage = "This cell has no neighboring cell to adjust.";
        return false;
    }

    delta = std::max<std::int64_t>(1, (lengthTicks * amount + 5) / 10);
    const auto selectedLength = node.childLengths[static_cast<size_t>(selectedChild)];
    const auto donorLength = node.childLengths[static_cast<size_t>(donorChild)];
    if (widthDirection < 0 && selectedLength <= delta) {
        errorMessage = "That change would make the selected cell too small.";
        return false;
    }
    if (widthDirection > 0 && donorLength <= delta) {
        errorMessage = "The neighboring cell is too small to give that much width.";
        return false;
    }
    return true;
}

bool PaganAudioProcessor::canAdjustSubdivisionCellWidth(
    int track,
    std::int64_t startTick,
    std::int64_t lengthTicks,
    int widthDirection,
    int amount,
    bool takeFromNext
) const {
    int nodeIndex = -1;
    int selectedChild = -1;
    int donorChild = -1;
    std::int64_t delta = 0;
    juce::String errorMessage;
    return findSubdivisionWidthAdjustment(
        track,
        startTick,
        lengthTicks,
        widthDirection,
        amount,
        takeFromNext,
        nodeIndex,
        selectedChild,
        donorChild,
        delta,
        errorMessage
    );
}

void PaganAudioProcessor::rescalePatternRegion(
    int track,
    std::int64_t oldStartTick,
    std::int64_t oldLengthTicks,
    std::int64_t newStartTick,
    std::int64_t newLengthTicks
) {
    if (oldLengthTicks <= 0 || newLengthTicks <= 0 ||
        (oldStartTick == newStartTick && oldLengthTicks == newLengthTicks))
        return;
    const auto oldEndTick = oldStartTick + oldLengthTicks;
    const auto mapTick = [=](std::int64_t tick) {
        const auto relative = juce::jlimit<std::int64_t>(0, oldLengthTicks, tick - oldStartTick);
        return newStartTick + relative * newLengthTicks / oldLengthTicks;
    };

    for (int index = 0; index < maxNotesPerTrack; ++index) {
        auto note = getNoteEvent(track, index);
        if (!note.active || note.startTick < oldStartTick || note.startTick >= oldEndTick)
            continue;
        note.startTick = juce::jlimit<std::int64_t>(
            newStartTick,
            newStartTick + newLengthTicks - 1,
            mapTick(note.startTick)
        );
        setNoteEvent(track, index, note);
    }

    for (int index = 0; index < maxSubdivisionNodesPerTrack; ++index) {
        auto node = getSubdivisionNode(track, index);
        if (!node.active || node.startTick < oldStartTick ||
            node.startTick + node.lengthTicks > oldEndTick)
            continue;

        const auto oldNodeStart = node.startTick;
        const auto oldNodeEnd = node.startTick + node.lengthTicks;
        const auto newNodeStart = mapTick(oldNodeStart);
        const auto newNodeEnd = mapTick(oldNodeEnd);
        const auto newNodeLength = newNodeEnd - newNodeStart;
        if (newNodeLength < node.count)
            continue;

        std::array<std::int64_t, maxSubdivisionChildren> scaledLengths{};
        auto oldChildStart = oldNodeStart;
        auto newChildStart = newNodeStart;
        for (int child = 0; child < node.count; ++child) {
            oldChildStart += node.childLengths[static_cast<size_t>(child)];
            const auto newChildEnd = newNodeStart +
                (oldChildStart - oldNodeStart) * newNodeLength / node.lengthTicks;
            scaledLengths[static_cast<size_t>(child)] =
                std::max<std::int64_t>(1, newChildEnd - newChildStart);
            newChildStart = newChildEnd;
        }
        node.startTick = newNodeStart;
        node.lengthTicks = newNodeLength;
        node.childLengths = scaledLengths;
        setSubdivisionNode(track, index, node);
    }

    for (int index = 0; index < maxColumnTimingsPerTrack; ++index) {
        auto timing = getColumnTiming(track, index);
        if (!timing.active || timing.startTick < oldStartTick ||
            timing.startTick + timing.lengthTicks > oldEndTick)
            continue;
        const auto newTimingStart = mapTick(timing.startTick);
        const auto newTimingEnd = mapTick(timing.startTick + timing.lengthTicks);
        if (newTimingEnd <= newTimingStart)
            continue;
        timing.startTick = newTimingStart;
        timing.lengthTicks = newTimingEnd - newTimingStart;
        setColumnTiming(track, index, timing);
    }
}

bool PaganAudioProcessor::adjustSubdivisionCellWidth(
    int track,
    std::int64_t startTick,
    std::int64_t lengthTicks,
    int widthDirection,
    int amount,
    bool takeFromNext,
    std::int64_t& newStartTick,
    std::int64_t& newLengthTicks,
    juce::String& errorMessage
) {
    int nodeIndex = -1;
    int selectedChild = -1;
    int donorChild = -1;
    std::int64_t delta = 0;
    if (!findSubdivisionWidthAdjustment(
            track,
            startTick,
            lengthTicks,
            widthDirection,
            amount,
            takeFromNext,
            nodeIndex,
            selectedChild,
            donorChild,
            delta,
            errorMessage))
        return false;

    auto node = getSubdivisionNode(track, nodeIndex);
    std::array<std::int64_t, maxSubdivisionChildren> oldStarts{};
    const auto oldLengths = node.childLengths;
    std::array<std::int64_t, maxSubdivisionChildren> newStarts{};
    auto cursor = node.startTick;
    for (int child = 0; child < node.count; ++child) {
        oldStarts[static_cast<size_t>(child)] = cursor;
        cursor += node.childLengths[static_cast<size_t>(child)];
    }

    if (widthDirection > 0) {
        node.childLengths[static_cast<size_t>(selectedChild)] += delta;
        node.childLengths[static_cast<size_t>(donorChild)] -= delta;
    } else {
        node.childLengths[static_cast<size_t>(selectedChild)] -= delta;
        node.childLengths[static_cast<size_t>(donorChild)] += delta;
    }

    cursor = node.startTick;
    for (int child = 0; child < node.count; ++child) {
        newStarts[static_cast<size_t>(child)] = cursor;
        cursor += node.childLengths[static_cast<size_t>(child)];
    }

    for (int child = 0; child < node.count; ++child) {
        const auto oldChildLength = oldLengths[static_cast<size_t>(child)];
        const auto newChildLength = node.childLengths[static_cast<size_t>(child)];
        rescalePatternRegion(
            track,
            oldStarts[static_cast<size_t>(child)],
            oldChildLength,
            newStarts[static_cast<size_t>(child)],
            newChildLength
        );
    }

    setSubdivisionNode(track, nodeIndex, node);
    newStartTick = newStarts[static_cast<size_t>(selectedChild)];
    newLengthTicks = node.childLengths[static_cast<size_t>(selectedChild)];
    return true;
}

bool PaganAudioProcessor::adjustSubdivisionCellWidthByTicks(
    int track,
    std::int64_t startTick,
    std::int64_t lengthTicks,
    std::int64_t deltaTicks,
    std::int64_t& newStartTick,
    std::int64_t& newLengthTicks,
    juce::String& errorMessage
) {
    if (track < 0 || track >= sequencerTrackCount || deltaTicks == 0) {
        errorMessage = "Choose a cell boundary and move it by a nonzero amount.";
        return false;
    }

    int nodeIndex = -1;
    int selectedChild = -1;
    for (int index = 0; index < maxSubdivisionNodesPerTrack; ++index) {
        const auto node = getSubdivisionNode(track, index);
        if (!node.active)
            continue;
        auto childStart = node.startTick;
        for (int child = 0; child < node.count; ++child) {
            const auto childLength = node.childLengths[static_cast<size_t>(child)];
            if (childStart == startTick && childLength == lengthTicks) {
                nodeIndex = index;
                selectedChild = child;
                break;
            }
            childStart += childLength;
        }
        if (nodeIndex >= 0)
            break;
    }
    if (nodeIndex < 0) {
        errorMessage = "Only a boundary between cells in the same subdivision can be resized.";
        return false;
    }

    auto node = getSubdivisionNode(track, nodeIndex);
    const int donorChild = selectedChild + 1;
    if (donorChild >= node.count) {
        errorMessage = "There is no neighboring cell to the right of this boundary.";
        return false;
    }
    const auto selectedLength = node.childLengths[static_cast<size_t>(selectedChild)];
    const auto donorLength = node.childLengths[static_cast<size_t>(donorChild)];
    if (selectedLength + deltaTicks < 1 || donorLength - deltaTicks < 1) {
        errorMessage = "Keep at least one timing tick in both neighboring cells.";
        return false;
    }

    std::array<std::int64_t, maxSubdivisionChildren> oldStarts{};
    std::array<std::int64_t, maxSubdivisionChildren> newStarts{};
    const auto oldLengths = node.childLengths;
    auto cursor = node.startTick;
    for (int child = 0; child < node.count; ++child) {
        oldStarts[static_cast<size_t>(child)] = cursor;
        cursor += oldLengths[static_cast<size_t>(child)];
    }

    node.childLengths[static_cast<size_t>(selectedChild)] += deltaTicks;
    node.childLengths[static_cast<size_t>(donorChild)] -= deltaTicks;

    cursor = node.startTick;
    for (int child = 0; child < node.count; ++child) {
        newStarts[static_cast<size_t>(child)] = cursor;
        cursor += node.childLengths[static_cast<size_t>(child)];
    }

    for (int child = 0; child < node.count; ++child) {
        rescalePatternRegion(
            track,
            oldStarts[static_cast<size_t>(child)],
            oldLengths[static_cast<size_t>(child)],
            newStarts[static_cast<size_t>(child)],
            node.childLengths[static_cast<size_t>(child)]
        );
    }

    setSubdivisionNode(track, nodeIndex, node);
    newStartTick = newStarts[static_cast<size_t>(selectedChild)];
    newLengthTicks = node.childLengths[static_cast<size_t>(selectedChild)];
    return true;
}

PaganAudioProcessor::ColumnTimingState PaganAudioProcessor::getColumnTiming(
    int track,
    int timingIndex
) const {
    ColumnTimingState timing;
    if (track < 0 || track >= sequencerTrackCount ||
        timingIndex < 0 || timingIndex >= maxColumnTimingsPerTrack)
        return timing;

    const auto& source = columnTimings[static_cast<size_t>(
        track * maxColumnTimingsPerTrack + timingIndex
    )];
    timing.active = source.active.load(std::memory_order_acquire);
    if (!timing.active)
        return timing;
    timing.startTick = source.startTick.load(std::memory_order_relaxed);
    timing.lengthTicks = source.lengthTicks.load(std::memory_order_relaxed);
    timing.offsetAmount = source.offsetAmount.load(std::memory_order_relaxed);
    timing.offsetDirection = source.offsetDirection.load(std::memory_order_relaxed);
    timing.offsetMode = static_cast<OffsetMode>(
        source.offsetMode.load(std::memory_order_relaxed)
    );
    return timing;
}

PaganAudioProcessor::ColumnTimingState PaganAudioProcessor::getColumnTimingForCell(
    int track,
    std::int64_t startTick,
    std::int64_t lengthTicks
) const {
    for (int index = 0; index < maxColumnTimingsPerTrack; ++index) {
        const auto timing = getColumnTiming(track, index);
        if (timing.active && timing.startTick == startTick &&
            timing.lengthTicks == lengthTicks)
            return timing;
    }
    return {};
}

PaganAudioProcessor::ColumnTimingState PaganAudioProcessor::getColumnTimingAtTick(
    int track,
    std::int64_t tick
) const {
    ColumnTimingState selected;
    for (int index = 0; index < maxColumnTimingsPerTrack; ++index) {
        const auto timing = getColumnTiming(track, index);
        if (!timing.active || tick < timing.startTick ||
            tick >= timing.startTick + timing.lengthTicks)
            continue;
        if (!selected.active || timing.lengthTicks < selected.lengthTicks)
            selected = timing;
    }
    return selected;
}

void PaganAudioProcessor::setColumnTiming(
    int track,
    int timingIndex,
    const ColumnTimingState& timing
) {
    if (track < 0 || track >= sequencerTrackCount ||
        timingIndex < 0 || timingIndex >= maxColumnTimingsPerTrack)
        return;

    auto& target = columnTimings[static_cast<size_t>(
        track * maxColumnTimingsPerTrack + timingIndex
    )];
    target.active.store(false, std::memory_order_release);
    if (!timing.active || timing.lengthTicks <= 0 ||
        timing.startTick < 0 || timing.startTick + timing.lengthTicks > ticksPerBar)
        return;

    const auto mode = timing.offsetMode == OffsetMode::Milliseconds
        ? OffsetMode::Milliseconds
        : OffsetMode::CellFraction;
    const int maxOffset = mode == OffsetMode::Milliseconds ? 99 : 9;
    const int amount = juce::jlimit(0, maxOffset, timing.offsetAmount);
    const int direction = juce::jlimit(-1, 1, timing.offsetDirection);
    if (amount == 0 || direction == 0)
        return;

    target.startTick.store(timing.startTick, std::memory_order_relaxed);
    target.lengthTicks.store(timing.lengthTicks, std::memory_order_relaxed);
    target.offsetAmount.store(amount, std::memory_order_relaxed);
    target.offsetDirection.store(direction, std::memory_order_relaxed);
    target.offsetMode.store(static_cast<int>(mode), std::memory_order_relaxed);
    target.active.store(true, std::memory_order_release);
}

void PaganAudioProcessor::setColumnTimingForCell(
    int track,
    std::int64_t startTick,
    std::int64_t lengthTicks,
    OffsetMode mode,
    int amount,
    int direction
) {
    if (track < 0 || track >= sequencerTrackCount || lengthTicks <= 0 ||
        startTick < 0 || startTick + lengthTicks > ticksPerBar)
        return;

    int targetIndex = -1;
    for (int index = 0; index < maxColumnTimingsPerTrack; ++index) {
        const auto timing = getColumnTiming(track, index);
        if (timing.active && timing.startTick == startTick &&
            timing.lengthTicks == lengthTicks) {
            targetIndex = index;
            break;
        }
        if (targetIndex < 0 && !timing.active)
            targetIndex = index;
    }
    if (targetIndex < 0)
        return;

    ColumnTimingState timing;
    timing.active = amount > 0 && direction != 0;
    timing.startTick = startTick;
    timing.lengthTicks = lengthTicks;
    timing.offsetAmount = amount;
    timing.offsetDirection = direction;
    timing.offsetMode = mode;
    setColumnTiming(track, targetIndex, timing);
}

void PaganAudioProcessor::getTrackPatternState(int track, TrackPatternState& state) const {
    if (track < 0 || track >= sequencerTrackCount)
        return;
    for (int index = 0; index < maxNotesPerTrack; ++index)
        state.notes[static_cast<size_t>(index)] = getNoteEvent(track, index);
    for (int index = 0; index < maxSubdivisionNodesPerTrack; ++index)
        state.subdivisions[static_cast<size_t>(index)] = getSubdivisionNode(track, index);
    for (int index = 0; index < maxColumnTimingsPerTrack; ++index)
        state.columnTimings[static_cast<size_t>(index)] = getColumnTiming(track, index);
}

bool PaganAudioProcessor::isArrangementClipActive(int track, int bar) const {
    if (track < 0 || track >= sequencerTrackCount || bar < 0 || bar >= arrangementBarCount)
        return false;

    return arrangementClips[static_cast<size_t>(track * arrangementBarCount + bar)].load();
}

void PaganAudioProcessor::setArrangementClipActive(int track, int bar, bool isActive) {
    if (track < 0 || track >= sequencerTrackCount || bar < 0 || bar >= arrangementBarCount)
        return;

    const auto index = static_cast<size_t>(track * arrangementBarCount + bar);
    if (isActive)
        arrangementClipStartTicks[index].store(static_cast<std::int64_t>(bar) * ticksPerBar);
    arrangementClips[index].store(isActive);
}

std::int64_t PaganAudioProcessor::getArrangementClipStartTick(
    int track,
    int clipIndex
) const {
    if (track < 0 || track >= sequencerTrackCount ||
        clipIndex < 0 || clipIndex >= arrangementBarCount)
        return 0;

    return arrangementClipStartTicks[
        static_cast<size_t>(track * arrangementBarCount + clipIndex)
    ].load(std::memory_order_acquire);
}

std::int64_t PaganAudioProcessor::setArrangementClipStartTick(
    int track,
    int clipIndex,
    std::int64_t startTick
) {
    if (track < 0 || track >= sequencerTrackCount ||
        clipIndex < 0 || clipIndex >= arrangementBarCount)
        return 0;

    const auto index = static_cast<size_t>(track * arrangementBarCount + clipIndex);
    const auto loopEnd = static_cast<std::int64_t>(arrangementBarCount) * ticksPerBar;
    const auto latestStart = loopEnd - ticksPerBar;
    auto safeStart = juce::jlimit<std::int64_t>(0, latestStart, startTick);

    if (arrangementClips[index].load(std::memory_order_acquire)) {
        const auto currentStart = arrangementClipStartTicks[index].load(
            std::memory_order_acquire
        );
        std::int64_t earliestStart = 0;
        std::int64_t latestNonOverlappingStart = latestStart;
        for (int otherIndex = 0; otherIndex < arrangementBarCount; ++otherIndex) {
            if (otherIndex == clipIndex || !isArrangementClipActive(track, otherIndex))
                continue;
            const auto otherStart = getArrangementClipStartTick(track, otherIndex);
            if (otherStart + ticksPerBar <= currentStart) {
                earliestStart = std::max(earliestStart, otherStart + ticksPerBar);
            } else if (otherStart >= currentStart + ticksPerBar) {
                latestNonOverlappingStart = std::min(
                    latestNonOverlappingStart,
                    otherStart - ticksPerBar
                );
            }
        }
        safeStart = juce::jlimit(earliestStart, latestNonOverlappingStart, safeStart);
    }

    arrangementClipStartTicks[index].store(safeStart, std::memory_order_release);
    return safeStart;
}

bool PaganAudioProcessor::canAddArrangementClipAtTick(
    int track,
    std::int64_t startTick
) const {
    if (track < 0 || track >= sequencerTrackCount)
        return false;

    const auto safeStart = juce::jlimit<std::int64_t>(
        0,
        static_cast<std::int64_t>(arrangementBarCount - 1) * ticksPerBar,
        startTick
    );
    bool hasAvailableSlot = false;
    for (int clipIndex = 0; clipIndex < arrangementBarCount; ++clipIndex) {
        if (isArrangementClipActive(track, clipIndex))
            continue;
        hasAvailableSlot = true;
    }
    if (!hasAvailableSlot)
        return false;

    for (int otherIndex = 0; otherIndex < arrangementBarCount; ++otherIndex) {
        if (!isArrangementClipActive(track, otherIndex))
            continue;
        const auto otherStart = getArrangementClipStartTick(track, otherIndex);
        if (safeStart < otherStart + ticksPerBar &&
            safeStart + ticksPerBar > otherStart)
            return false;
    }
    return true;
}

int PaganAudioProcessor::addArrangementClipAtTick(int track, std::int64_t startTick) {
    if (!canAddArrangementClipAtTick(track, startTick))
        return -1;

    const auto safeStart = juce::jlimit<std::int64_t>(
        0,
        static_cast<std::int64_t>(arrangementBarCount - 1) * ticksPerBar,
        startTick
    );
    for (int clipIndex = 0; clipIndex < arrangementBarCount; ++clipIndex) {
        if (isArrangementClipActive(track, clipIndex))
            continue;
        const auto index = static_cast<size_t>(track * arrangementBarCount + clipIndex);
        arrangementClipStartTicks[index].store(safeStart, std::memory_order_release);
        arrangementClips[index].store(true, std::memory_order_release);
        return clipIndex;
    }
    return -1;
}

void PaganAudioProcessor::copySequenceState(PatternState& pattern, ArrangementState& arrangement) const {
    for (int track = 0; track < sequencerTrackCount; ++track)
        getTrackPatternState(track, pattern[static_cast<size_t>(track)]);
    pattern.beatDurations = getBeatDurations();
    for (size_t index = 0; index < arrangementClips.size(); ++index) {
        arrangement[index].active = arrangementClips[index].load();
        arrangement[index].startTick = arrangementClipStartTicks[index].load();
    }
}

void PaganAudioProcessor::restoreSequenceState(
    const PatternState& pattern,
    const ArrangementState& arrangement
) {
    for (int beat = 0; beat < static_cast<int>(pattern.beatDurations.size()); ++beat)
        setBeatDurationTicks(beat, pattern.beatDurations[static_cast<size_t>(beat)]);

    for (int track = 0; track < sequencerTrackCount; ++track)
        for (int index = 0; index < maxNotesPerTrack; ++index)
            removeNoteEvent(track, index);

    for (int track = 0; track < sequencerTrackCount; ++track) {
        for (int index = 0; index < maxNotesPerTrack; ++index)
            setNoteEvent(track, index, pattern[static_cast<size_t>(track)].notes[static_cast<size_t>(index)]);
        for (int index = 0; index < maxSubdivisionNodesPerTrack; ++index) {
            const auto& node = pattern[static_cast<size_t>(track)].subdivisions[static_cast<size_t>(index)];
            setSubdivisionNode(track, index, node);
        }
        for (int index = 0; index < maxColumnTimingsPerTrack; ++index) {
            const auto& timing = pattern[static_cast<size_t>(track)]
                .columnTimings[static_cast<size_t>(index)];
            setColumnTiming(track, index, timing);
        }
    }
    for (size_t index = 0; index < arrangementClips.size(); ++index) {
        const auto& clip = arrangement[index];
        arrangementClipStartTicks[index].store(
            juce::jlimit<std::int64_t>(
                0,
                static_cast<std::int64_t>(arrangementBarCount - 1) * ticksPerBar,
                clip.startTick
            )
        );
        arrangementClips[index].store(clip.active);
    }
}

int PaganAudioProcessor::getCurrentSequencerStep() const {
    return currentSequencerStep.load();
}

int PaganAudioProcessor::getCurrentArrangementBar() const {
    return currentArrangementBar.load();
}

std::int64_t PaganAudioProcessor::getCurrentSequenceTickInBar() const {
    return currentSequenceTickInBar.load();
}

void PaganAudioProcessor::addSequencerEvents(juce::MidiBuffer& midiMessages, int numSamples) {
    const bool shouldPlay = sequencerPlaying.load();
    const auto beatDurationSnapshot = getBeatDurations();
    const auto barDurationTicks = std::accumulate(
        beatDurationSnapshot.begin(),
        beatDurationSnapshot.end(),
        std::int64_t{0}
    );
    const double barDurationPpq =
        static_cast<double>(barDurationTicks) / static_cast<double>(ticksPerBeat);
    const auto patternTickToTimeTick = [beatDurationSnapshot](std::int64_t patternTick) {
        const auto safeTick = juce::jlimit<std::int64_t>(0, ticksPerBar, patternTick);
        std::int64_t timeStart = 0;
        for (size_t beat = 0; beat < beatDurationSnapshot.size(); ++beat) {
            const auto patternStart = static_cast<std::int64_t>(beat) * ticksPerBeat;
            const auto patternEnd = patternStart + ticksPerBeat;
            if (safeTick <= patternEnd) {
                return timeStart + (safeTick - patternStart) *
                    beatDurationSnapshot[beat] / ticksPerBeat;
            }
            timeStart += beatDurationSnapshot[beat];
        }
        return timeStart;
    };
    const auto beatTimeScaleAtPatternTick = [beatDurationSnapshot](std::int64_t patternTick) {
        const auto safeTick = juce::jlimit<std::int64_t>(0, ticksPerBar - 1, patternTick);
        const auto beat = static_cast<size_t>(safeTick / ticksPerBeat);
        return static_cast<double>(beatDurationSnapshot[beat]) /
            static_cast<double>(ticksPerBeat);
    };
    const auto midiNoteForRow = [](int row) {
        return sequencerPitchRowCount - 1 - row;
    };
    const auto releaseActiveNotes = [this, &midiMessages](int sampleOffset) {
        for (int track = 0; track < sequencerTrackCount; ++track) {
            for (int eventIndex = 0; eventIndex < maxNotesPerTrack; ++eventIndex) {
                const auto index = static_cast<size_t>(track * maxNotesPerTrack + eventIndex);
                auto& activeNote = sequencerActiveNotes[index];
                if (activeNote >= 0) {
                    midiMessages.addEvent(
                        juce::MidiMessage::noteOff(track + 1, activeNote),
                        sampleOffset
                    );
                    activeNote = -1;
                    sequencerNoteOffPpq[index] = 0.0;
                }
            }
        }
    };

    if (!shouldPlay) {
        if (sequencerWasPlaying)
            releaseActiveNotes(0);

        sequencerWasPlaying = false;
        sequencerWasHostSynced = false;
        currentSequencerStep.store(-1);
        currentArrangementBar.store(-1);
        currentSequenceTickInBar.store(-1);
        return;
    }

    const bool resetRequested = sequencerResetRequested.exchange(false);
    if (resetRequested)
        releaseActiveNotes(0);
    const bool beginningPlaybackCycle = !sequencerWasPlaying || resetRequested;
    if (beginningPlaybackCycle) {
        sequencerPpq = 0.0;
        ++chanceCycleCounter;
    }

    sequencerWasPlaying = true;

    double tempo = static_cast<double>(sequencerTempo.load());
    double ppqStart = sequencerPpq;
    bool hostSynced = false;

    if (auto* hostPlayHead = getPlayHead()) {
        if (const auto position = hostPlayHead->getPosition()) {
            if (position->getIsPlaying()) {
                if (const auto hostTempo = position->getBpm())
                    tempo = *hostTempo;
                if (const auto hostPpq = position->getPpqPosition()) {
                    hostSynced = true;
                    ppqStart = *hostPpq;
                }
            }
        }
    }

    if (sequencerWasHostSynced && !hostSynced) {
        sequencerPpq = 0.0;
        ppqStart = 0.0;
    }

    tempo = juce::jlimit(40.0, 240.0, tempo);
    const double samplesPerQuarterNote =
        static_cast<double>(sampleRate.load()) * 60.0 / tempo;
    const double ppqPerSample = 1.0 / samplesPerQuarterNote;
    const double ppqEnd = ppqStart + static_cast<double>(numSamples) * ppqPerSample;

    const bool transportJumped = sequencerWasHostSynced != hostSynced ||
        (hostSynced && std::abs(ppqStart - lastHostPpq) > 0.02);
    if (transportJumped)
        releaseActiveNotes(0);
    if (hostSynced && sequencerWasHostSynced && ppqStart < lastHostPpq - 0.02)
        ++chanceCycleCounter;

    constexpr double boundaryEpsilon = 1.0e-9;
    const auto sampleOffsetForPpq = [ppqStart, ppqPerSample, numSamples, boundaryEpsilon](double ppq) {
        return juce::jlimit(
            0,
            std::max(0, numSamples - 1),
            juce::roundToInt((ppq - ppqStart) / ppqPerSample + boundaryEpsilon)
        );
    };

    for (int track = 0; track < sequencerTrackCount; ++track) {
        for (int eventIndex = 0; eventIndex < maxNotesPerTrack; ++eventIndex) {
            const auto activeIndex = static_cast<size_t>(track * maxNotesPerTrack + eventIndex);
            auto& activeNote = sequencerActiveNotes[activeIndex];
            if (activeNote < 0 || sequencerNoteOffPpq[activeIndex] >= ppqEnd - boundaryEpsilon)
                continue;

            const int sampleOffset = sequencerNoteOffPpq[activeIndex] <= ppqStart + boundaryEpsilon
                ? 0
                : sampleOffsetForPpq(sequencerNoteOffPpq[activeIndex]);
            midiMessages.addEvent(
                juce::MidiMessage::noteOff(track + 1, activeNote),
                sampleOffset
            );
            activeNote = -1;
            sequencerNoteOffPpq[activeIndex] = 0.0;
        }
    }

    std::array<std::array<NoteEventState, maxNotesPerTrack>, sequencerTrackCount> noteSnapshot{};
    std::array<std::array<ColumnTimingState, maxNotesPerTrack>, sequencerTrackCount>
        noteColumnTimingSnapshot{};
    for (int track = 0; track < sequencerTrackCount; ++track) {
        std::array<ColumnTimingState, maxColumnTimingsPerTrack> trackTimings{};
        for (int index = 0; index < maxColumnTimingsPerTrack; ++index)
            trackTimings[static_cast<size_t>(index)] = getColumnTiming(track, index);

        for (int eventIndex = 0; eventIndex < maxNotesPerTrack; ++eventIndex) {
            auto& note = noteSnapshot[static_cast<size_t>(track)][static_cast<size_t>(eventIndex)];
            note = getNoteEvent(track, eventIndex);
            if (!note.active)
                continue;
            auto& selectedTiming =
                noteColumnTimingSnapshot[static_cast<size_t>(track)][static_cast<size_t>(eventIndex)];
            for (const auto& timing : trackTimings) {
                if (!timing.active || note.startTick < timing.startTick ||
                    note.startTick >= timing.startTick + timing.lengthTicks)
                    continue;
                if (!selectedTiming.active || timing.lengthTicks < selectedTiming.lengthTicks)
                    selectedTiming = timing;
            }
        }
    }

    const double arrangementLoopDurationPpq =
        barDurationPpq * static_cast<double>(arrangementBarCount);
    const auto firstCycle = static_cast<std::int64_t>(
        std::floor(ppqStart / arrangementLoopDurationPpq)
    ) - 1;
    const auto lastCycle = static_cast<std::int64_t>(
        std::floor(ppqEnd / arrangementLoopDurationPpq)
    ) + 1;
    for (auto absoluteCycle = firstCycle; absoluteCycle <= lastCycle; ++absoluteCycle) {
        const double cycleStartPpq =
            static_cast<double>(absoluteCycle) * arrangementLoopDurationPpq;
        for (int track = 0; track < sequencerTrackCount; ++track) {
            for (int clipIndex = 0; clipIndex < arrangementBarCount; ++clipIndex) {
                if (!isArrangementClipActive(track, clipIndex))
                    continue;

                const auto clipStartTick = getArrangementClipStartTick(track, clipIndex);
                const auto clipStartBar = clipStartTick / ticksPerBar;
                const auto clipOffsetTick = clipStartTick % ticksPerBar;
                const double clipStartPpq = cycleStartPpq +
                    static_cast<double>(clipStartBar) * barDurationPpq +
                    static_cast<double>(patternTickToTimeTick(clipOffsetTick)) /
                        static_cast<double>(ticksPerBeat);
                const auto absoluteBar = absoluteCycle * arrangementBarCount + clipStartBar;

                for (int eventIndex = 0; eventIndex < maxNotesPerTrack; ++eventIndex) {
                    const auto note = noteSnapshot[static_cast<size_t>(track)]
                        [static_cast<size_t>(eventIndex)];
                    if (!note.active)
                        continue;

                    double noteOffsetPpq = 0.0;
                    if (note.offsetMode == OffsetMode::CellFraction) {
                        noteOffsetPpq =
                            static_cast<double>(note.anchorCellTicks) /
                            static_cast<double>(ticksPerBeat) *
                            beatTimeScaleAtPatternTick(note.startTick) *
                            static_cast<double>(note.offsetAmount) / 10.0;
                    } else {
                        noteOffsetPpq =
                            static_cast<double>(note.offsetAmount) * tempo / 60000.0;
                    }
                    noteOffsetPpq *= static_cast<double>(note.offsetDirection);
                    const auto& columnTiming = noteColumnTimingSnapshot[static_cast<size_t>(track)]
                        [static_cast<size_t>(eventIndex)];
                    double columnOffsetPpq = 0.0;
                    if (columnTiming.active) {
                        if (columnTiming.offsetMode == OffsetMode::CellFraction) {
                            columnOffsetPpq =
                                static_cast<double>(columnTiming.lengthTicks) /
                                static_cast<double>(ticksPerBeat) *
                                beatTimeScaleAtPatternTick(columnTiming.startTick) *
                                static_cast<double>(columnTiming.offsetAmount) / 10.0;
                        } else {
                            columnOffsetPpq =
                                static_cast<double>(columnTiming.offsetAmount) * tempo / 60000.0;
                        }
                        columnOffsetPpq *= static_cast<double>(columnTiming.offsetDirection);
                    }

                    double eventPpq = clipStartPpq +
                        static_cast<double>(patternTickToTimeTick(note.startTick)) /
                            static_cast<double>(ticksPerBeat) +
                        noteOffsetPpq + columnOffsetPpq;
                    if (absoluteBar == 0)
                        eventPpq = std::max(0.0, eventPpq);
                    if (eventPpq < ppqStart - boundaryEpsilon ||
                        eventPpq >= ppqEnd - boundaryEpsilon)
                        continue;

                    const int sampleOffset = sampleOffsetForPpq(eventPpq);
                    const auto activeIndex =
                        static_cast<size_t>(track * maxNotesPerTrack + eventIndex);
                    if (note.playChancePercent < 100) {
                        constexpr std::uint64_t cycleSalt = 0x9e3779b97f4a7c15ULL;
                        constexpr std::uint64_t trackSalt = 0x9e3779b97f4a7c15ULL;
                        constexpr std::uint64_t eventSalt = 0xbf58476d1ce4e5b9ULL;
                        constexpr std::uint64_t startSalt = 0x94d049bb133111ebULL;
                        std::uint64_t randomBits = static_cast<std::uint64_t>(absoluteBar) ^
                            (chanceCycleCounter * cycleSalt);
                        randomBits ^= static_cast<std::uint64_t>(track + 1) * trackSalt;
                        randomBits ^= static_cast<std::uint64_t>(eventIndex + 1) * eventSalt;
                        randomBits ^= static_cast<std::uint64_t>(note.startTick) * startSalt;
                        randomBits ^= randomBits >> 30;
                        randomBits *= eventSalt;
                        randomBits ^= randomBits >> 27;
                        randomBits *= startSalt;
                        randomBits ^= randomBits >> 31;
                        if (static_cast<int>(randomBits % 100) >= note.playChancePercent)
                            continue;
                    }
                    auto& activeNote = sequencerActiveNotes[activeIndex];
                    if (activeNote >= 0) {
                        midiMessages.addEvent(
                            juce::MidiMessage::noteOff(track + 1, activeNote),
                            sampleOffset
                        );
                    }
                    const int midiNote = midiNoteForRow(note.row);
                    midiMessages.addEvent(
                        juce::MidiMessage::noteOn(track + 1, midiNote, static_cast<juce::uint8>(100)),
                        sampleOffset
                    );
                    const double noteOffPpq = eventPpq +
                        static_cast<double>(
                            patternTickToTimeTick(note.startTick + note.durationTicks) -
                            patternTickToTimeTick(note.startTick)
                        ) / static_cast<double>(ticksPerBeat);
                    if (noteOffPpq < ppqEnd - boundaryEpsilon) {
                        midiMessages.addEvent(
                            juce::MidiMessage::noteOff(track + 1, midiNote),
                            sampleOffsetForPpq(noteOffPpq)
                        );
                        activeNote = -1;
                        sequencerNoteOffPpq[activeIndex] = 0.0;
                    } else {
                        activeNote = midiNote;
                        sequencerNoteOffPpq[activeIndex] = noteOffPpq;
                    }
                }
            }
        }
    }

    if (numSamples > 0) {
        sequencerPpq = ppqEnd;
        double ppqBeforeEndInBar = std::fmod(ppqEnd - boundaryEpsilon, barDurationPpq);
        if (ppqBeforeEndInBar < 0.0)
            ppqBeforeEndInBar += barDurationPpq;
        const auto step = static_cast<int>(std::floor(
            ppqBeforeEndInBar / barDurationPpq * static_cast<double>(sequencerStepCount)
        ));
        currentSequencerStep.store((step % sequencerStepCount + sequencerStepCount) % sequencerStepCount);
        const auto bar = static_cast<std::int64_t>(
            std::floor((ppqEnd - boundaryEpsilon) / barDurationPpq)
        );
        currentArrangementBar.store(static_cast<int>(
            (bar % arrangementBarCount + arrangementBarCount) % arrangementBarCount
        ));
        double ppqInBar = std::fmod(ppqEnd, barDurationPpq);
        if (ppqInBar < 0.0)
            ppqInBar += barDurationPpq;
        currentSequenceTickInBar.store(static_cast<std::int64_t>(
            ppqInBar * static_cast<double>(ticksPerBeat)
        ));
    }

    sequencerWasHostSynced = hostSynced;
    if (hostSynced)
        lastHostPpq = ppqEnd;
}

void PaganAudioProcessor::getStateInformation(juce::MemoryBlock& destinationData) {
    auto state = parameters.copyState();
    const juce::ScopedLock lock(engineLock);
    state.setProperty("soundFontPath", soundFontPath, nullptr);
    state.setProperty("sequencerTempo", sequencerTempo.load(), nullptr);
    state.setProperty("sequencerOctave", sequencerOctave.load(), nullptr);
    state.setProperty("pitchRangeVersion", 2, nullptr);
    state.setProperty("scalaScalePath", scalaFilePath, nullptr);
    state.setProperty("scalaKeyboardMapPath", keyboardMapFilePath, nullptr);
    const auto savedBeatDurations = getBeatDurations();
    for (size_t beat = 0; beat < savedBeatDurations.size(); ++beat)
        state.setProperty(
            "beatDuration_" + juce::String(static_cast<int>(beat)),
            static_cast<juce::int64>(savedBeatDurations[beat]),
            nullptr
        );
    state.setProperty(
        "sequencerMidiOutputEnabled",
        isSequencerMidiOutputEnabled(),
        nullptr
    );
    state.setProperty("audioSourceMode", static_cast<int>(getAudioSourceMode()), nullptr);
    state.setProperty("wavPlaybackMode", static_cast<int>(getWavPlaybackMode()), nullptr);
    state.setProperty("singleWavRootKey", getSingleWavRootKey(), nullptr);
    {
        const juce::ScopedLock wavLock(wavSampleLibraryLock);
        const auto* wavLibrary = currentWavSampleLibrary.load(std::memory_order_acquire);
        const int wavZoneCount = wavLibrary != nullptr
            ? juce::jmin(maxWavSampleZones, static_cast<int>(wavLibrary->zones.size()))
            : 0;
        state.setProperty("wavZoneCount", wavZoneCount, nullptr);
        for (int index = 0; index < wavZoneCount; ++index) {
            const auto& zone = wavLibrary->zones[static_cast<size_t>(index)];
            const auto prefix = "wavZone_" + juce::String(index) + "_";
            state.setProperty(prefix + "path", zone.info.filePath, nullptr);
            state.setProperty(prefix + "low", zone.info.lowKey, nullptr);
            state.setProperty(prefix + "high", zone.info.highKey, nullptr);
            state.setProperty(prefix + "root", zone.info.rootKey, nullptr);
        }
    }
    for (int track = 0; track < sequencerTrackCount; ++track) {
        for (int index = 0; index < maxNotesPerTrack; ++index) {
            const auto note = getNoteEvent(track, index);
            if (!note.active)
                continue;
            const auto prefix = "note_" + juce::String(track) + "_" + juce::String(index) + "_";
            state.setProperty(prefix + "active", true, nullptr);
            state.setProperty(prefix + "row", note.row, nullptr);
            state.setProperty(prefix + "start", static_cast<juce::int64>(note.startTick), nullptr);
            state.setProperty(prefix + "length", static_cast<juce::int64>(note.durationTicks), nullptr);
            state.setProperty(prefix + "cell", static_cast<juce::int64>(note.anchorCellTicks), nullptr);
            state.setProperty(prefix + "offset", note.offsetAmount, nullptr);
            state.setProperty(prefix + "direction", note.offsetDirection, nullptr);
            state.setProperty(prefix + "chance", note.playChancePercent, nullptr);
            state.setProperty(prefix + "mode", static_cast<int>(note.offsetMode), nullptr);
        }
        for (int index = 0; index < maxSubdivisionNodesPerTrack; ++index) {
            const auto node = getSubdivisionNode(track, index);
            if (!node.active)
                continue;
            const auto prefix = "division_" + juce::String(track) + "_" + juce::String(index) + "_";
            state.setProperty(prefix + "active", true, nullptr);
            state.setProperty(prefix + "start", static_cast<juce::int64>(node.startTick), nullptr);
            state.setProperty(prefix + "length", static_cast<juce::int64>(node.lengthTicks), nullptr);
            state.setProperty(prefix + "count", node.count, nullptr);
            for (int child = 0; child < node.count; ++child)
                state.setProperty(
                    prefix + "child_" + juce::String(child),
                    static_cast<juce::int64>(node.childLengths[static_cast<size_t>(child)]),
                    nullptr
                );
        }
        for (int index = 0; index < maxColumnTimingsPerTrack; ++index) {
            const auto timing = getColumnTiming(track, index);
            if (!timing.active)
                continue;
            const auto prefix = "column_timing_" + juce::String(track) + "_" +
                juce::String(index) + "_";
            state.setProperty(prefix + "active", true, nullptr);
            state.setProperty(prefix + "start", static_cast<juce::int64>(timing.startTick), nullptr);
            state.setProperty(prefix + "length", static_cast<juce::int64>(timing.lengthTicks), nullptr);
            state.setProperty(prefix + "offset", timing.offsetAmount, nullptr);
            state.setProperty(prefix + "direction", timing.offsetDirection, nullptr);
            state.setProperty(prefix + "mode", static_cast<int>(timing.offsetMode), nullptr);
        }
        for (int bar = 0; bar < arrangementBarCount; ++bar) {
            const auto propertyName = "clip_" + juce::String(track) + "_" + juce::String(bar);
            state.setProperty(propertyName, isArrangementClipActive(track, bar), nullptr);
            const auto startProperty = "clipStart_" + juce::String(track) +
                "_" + juce::String(bar);
            state.setProperty(
                startProperty,
                static_cast<juce::int64>(getArrangementClipStartTick(track, bar)),
                nullptr
            );
        }
    }
    if (engine != nullptr && selectedPreset >= 0 && selectedPreset < static_cast<int>(engine->presets.size())) {
        const auto& preset = engine->presets[static_cast<size_t>(selectedPreset)];
        state.setProperty("soundFontBank", preset.bank, nullptr);
        state.setProperty("soundFontProgram", preset.program, nullptr);
    }

    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destinationData);
}

void PaganAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes)) {
        auto state = juce::ValueTree::fromXml(*xml);
        if (state.isValid()) {
            const auto path = state.getProperty("soundFontPath").toString();
            const int bank = static_cast<int>(state.getProperty("soundFontBank", 0));
            const int program = static_cast<int>(state.getProperty("soundFontProgram", 0));
            const auto savedScalePath = state.getProperty("scalaScalePath").toString();
            const auto savedKeyboardMapPath =
                state.getProperty("scalaKeyboardMapPath").toString();
            const int savedPitchRangeVersion = static_cast<int>(
                state.getProperty("pitchRangeVersion", 1)
            );
            const int savedSequencerOctave = juce::jlimit(
                1,
                7,
                static_cast<int>(state.getProperty("sequencerOctave", 3))
            );
            const auto restorePitchRow = [savedPitchRangeVersion, savedSequencerOctave](
                int savedRow
            ) {
                if (savedPitchRangeVersion >= 2)
                    return juce::jlimit(0, sequencerPitchRowCount - 1, savedRow);

                const int legacyRow = juce::jlimit(0, 11, savedRow);
                const int midiNote = (savedSequencerOctave + 1) * 12 + (11 - legacyRow);
                return juce::jlimit(0, sequencerPitchRowCount - 1, 127 - midiNote);
            };
            const auto sourceMode = static_cast<AudioSourceMode>(juce::jlimit(
                static_cast<int>(AudioSourceMode::SoundFont),
                static_cast<int>(AudioSourceMode::WavSamples),
                static_cast<int>(state.getProperty(
                    "audioSourceMode",
                    static_cast<int>(AudioSourceMode::SoundFont)
                ))
            ));
            const auto sampleMode = static_cast<WavPlaybackMode>(juce::jlimit(
                static_cast<int>(WavPlaybackMode::PitchAcrossNotes),
                static_cast<int>(WavPlaybackMode::KeyMapped),
                static_cast<int>(state.getProperty(
                    "wavPlaybackMode",
                    static_cast<int>(WavPlaybackMode::PitchAcrossNotes)
                ))
            ));
            const bool midiOutputEnabled = static_cast<bool>(
                state.getProperty("sequencerMidiOutputEnabled", false)
            );
            const int rootKey = juce::jlimit(
                0,
                127,
                static_cast<int>(state.getProperty("singleWavRootKey", 60))
            );
            std::vector<WavSampleZoneInfo> wavZones;
            const int savedWavZoneCount = juce::jlimit(
                0,
                maxWavSampleZones,
                static_cast<int>(state.getProperty("wavZoneCount", 0))
            );
            wavZones.reserve(static_cast<size_t>(savedWavZoneCount));
            for (int index = 0; index < savedWavZoneCount; ++index) {
                const auto prefix = "wavZone_" + juce::String(index) + "_";
                WavSampleZoneInfo info;
                info.filePath = state.getProperty(prefix + "path").toString();
                info.lowKey = static_cast<int>(state.getProperty(prefix + "low", 0));
                info.highKey = static_cast<int>(state.getProperty(prefix + "high", 127));
                info.rootKey = static_cast<int>(state.getProperty(prefix + "root", 60));
                wavZones.push_back(std::move(info));
            }
            parameters.replaceState(state);
            setWavPlaybackMode(sampleMode);
            setSingleWavRootKey(rootKey);
            restoreWavSampleZones(wavZones);
            setAudioSourceMode(sourceMode);
            setSequencerTempo(static_cast<int>(state.getProperty("sequencerTempo", 120)));
            setSequencerOctave(savedSequencerOctave);
            setSequencerMidiOutputEnabled(midiOutputEnabled);
            clearScalaTuning();
            if (savedScalePath.isNotEmpty()) {
                juce::String tuningError;
                loadScalaTuning(
                    juce::File(savedScalePath),
                    savedKeyboardMapPath.isNotEmpty()
                        ? juce::File(savedKeyboardMapPath)
                        : juce::File{},
                    tuningError
                );
            }
            for (int beat = 0; beat < 4; ++beat) {
                const auto property = "beatDuration_" + juce::String(beat);
                const auto duration = state.getProperty(
                    property,
                    static_cast<juce::int64>(ticksPerBeat)
                )
                    .toString().getLargeIntValue();
                setBeatDurationTicks(beat, duration);
            }

            bool hasSavedNoteEvents = false;
            bool hasSavedDivisions = false;
            bool hasSavedClips = false;
            for (int track = 0; track < sequencerTrackCount; ++track) {
                for (int index = 0; index < maxNotesPerTrack; ++index) {
                    const auto prefix = "note_" + juce::String(track) + "_" + juce::String(index) + "_";
                    hasSavedNoteEvents = hasSavedNoteEvents ||
                        static_cast<bool>(state.getProperty(prefix + "active", false));
                }
                for (int index = 0; index < maxSubdivisionNodesPerTrack; ++index) {
                    const auto prefix = "division_" + juce::String(track) + "_" + juce::String(index) + "_";
                    hasSavedDivisions = hasSavedDivisions ||
                        static_cast<bool>(state.getProperty(prefix + "active", false));
                }
                for (int bar = 0; bar < arrangementBarCount; ++bar) {
                    hasSavedClips = hasSavedClips ||
                        state.hasProperty("clip_" + juce::String(track) + "_" + juce::String(bar));
                }
            }

            for (int track = 0; track < sequencerTrackCount; ++track) {
                for (int index = 0; index < maxNotesPerTrack; ++index)
                    removeNoteEvent(track, index);
                for (int index = 0; index < maxSubdivisionNodesPerTrack; ++index)
                    subdivisionNodes[static_cast<size_t>(
                        track * maxSubdivisionNodesPerTrack + index
                    )].active.store(false, std::memory_order_release);
                for (int index = 0; index < maxColumnTimingsPerTrack; ++index)
                    columnTimings[static_cast<size_t>(
                        track * maxColumnTimingsPerTrack + index
                    )].active.store(false, std::memory_order_release);
                for (int bar = 0; bar < arrangementBarCount; ++bar)
                    setArrangementClipActive(track, bar, false);
            }

            for (int track = 0; track < sequencerTrackCount; ++track) {
                for (int index = 0; index < maxNotesPerTrack; ++index) {
                    const auto prefix = "note_" + juce::String(track) + "_" + juce::String(index) + "_";
                    if (!static_cast<bool>(state.getProperty(prefix + "active", false)))
                        continue;

                    NoteEventState note;
                    note.active = true;
                    note.row = restorePitchRow(
                        static_cast<int>(state.getProperty(prefix + "row", 0))
                    );
                    note.startTick = state.getProperty(prefix + "start", 0).toString().getLargeIntValue();
                    note.durationTicks = state.getProperty(prefix + "length", 1).toString().getLargeIntValue();
                    note.anchorCellTicks = state.getProperty(prefix + "cell", 1).toString().getLargeIntValue();
                    note.offsetAmount = static_cast<int>(state.getProperty(prefix + "offset", 0));
                    note.offsetDirection = static_cast<int>(state.getProperty(prefix + "direction", 0));
                    note.playChancePercent = static_cast<int>(
                        state.getProperty(prefix + "chance", 100)
                    );
                    note.offsetMode = static_cast<OffsetMode>(
                        static_cast<int>(state.getProperty(prefix + "mode", 0))
                    );
                    setNoteEvent(track, index, note);
                }

                for (int index = 0; index < maxSubdivisionNodesPerTrack; ++index) {
                    const auto prefix = "division_" + juce::String(track) + "_" + juce::String(index) + "_";
                    if (!static_cast<bool>(state.getProperty(prefix + "active", false)))
                        continue;
                    SubdivisionNodeState node;
                    node.active = true;
                    node.startTick = state.getProperty(prefix + "start", 0)
                        .toString().getLargeIntValue();
                    node.lengthTicks = state.getProperty(prefix + "length", 1)
                        .toString().getLargeIntValue();
                    node.count = juce::jlimit(
                        2,
                        maxSubdivisionChildren,
                        static_cast<int>(state.getProperty(prefix + "count", 4))
                    );
                    for (int child = 0; child < node.count; ++child) {
                        const auto childProperty = prefix + "child_" + juce::String(child);
                        if (state.hasProperty(childProperty)) {
                            node.childLengths[static_cast<size_t>(child)] =
                                state.getProperty(childProperty, 0).toString().getLargeIntValue();
                        }
                    }
                    setSubdivisionNode(track, index, node);
                }

                for (int index = 0; index < maxColumnTimingsPerTrack; ++index) {
                    const auto prefix = "column_timing_" + juce::String(track) + "_" +
                        juce::String(index) + "_";
                    if (!static_cast<bool>(state.getProperty(prefix + "active", false)))
                        continue;
                    ColumnTimingState timing;
                    timing.active = true;
                    timing.startTick = state.getProperty(prefix + "start", 0)
                        .toString().getLargeIntValue();
                    timing.lengthTicks = state.getProperty(prefix + "length", 1)
                        .toString().getLargeIntValue();
                    timing.offsetAmount = static_cast<int>(state.getProperty(prefix + "offset", 0));
                    timing.offsetDirection = static_cast<int>(
                        state.getProperty(prefix + "direction", 0)
                    );
                    timing.offsetMode = static_cast<OffsetMode>(
                        static_cast<int>(state.getProperty(prefix + "mode", 0))
                    );
                    setColumnTiming(track, index, timing);
                }

                for (int bar = 0; bar < arrangementBarCount; ++bar) {
                    const auto propertyName = "clip_" + juce::String(track) + "_" + juce::String(bar);
                    if (state.hasProperty(propertyName)) {
                        const bool isActive = static_cast<bool>(
                            state.getProperty(propertyName)
                        );
                        setArrangementClipActive(track, bar, isActive);
                        const auto startProperty = "clipStart_" + juce::String(track) +
                            "_" + juce::String(bar);
                        if (isActive && state.hasProperty(startProperty)) {
                            const auto startTick = state.getProperty(startProperty)
                                .toString().getLargeIntValue();
                            arrangementClipStartTicks[static_cast<size_t>(
                                track * arrangementBarCount + bar
                            )].store(
                                juce::jlimit<std::int64_t>(
                                    0,
                                    static_cast<std::int64_t>(arrangementBarCount - 1) *
                                        ticksPerBar,
                                    startTick
                                ),
                                std::memory_order_release
                            );
                        }
                    }
                }
            }

            if (!hasSavedNoteEvents) {
                const int savedRowCount = savedPitchRangeVersion >= 2
                    ? sequencerPitchRowCount
                    : 12;
                for (int track = 0; track < sequencerTrackCount; ++track) {
                    for (int row = 0; row < savedRowCount; ++row) {
                        for (int step = 0; step < sequencerStepCount; ++step) {
                            const auto currentProperty = "sequence_" + juce::String(track) + "_" +
                                juce::String(row) + "_" + juce::String(step);
                            const auto oldProperty = "sequence_" + juce::String(row) + "_" +
                                juce::String(step);
                            const int length = state.hasProperty(currentProperty)
                                ? static_cast<int>(state.getProperty(currentProperty))
                                : (track == 0 && state.hasProperty(oldProperty)
                                    ? (static_cast<bool>(state.getProperty(oldProperty)) ? 1 : 0)
                                    : 0);
                            if (length > 0)
                                setSequencerNoteLength(
                                    track,
                                    restorePitchRow(row),
                                    step,
                                    length
                                );
                        }
                    }
                }
            }

            if (!hasSavedDivisions) {
                for (int track = 0; track < sequencerTrackCount; ++track)
                    for (int beat = 0; beat < 4; ++beat)
                        setSubdivisionForCell(track, beat * ticksPerBeat, ticksPerBeat, 4);
            }
            if (!hasSavedClips) {
                for (const int bar : {0, 2, 4, 6})
                    setArrangementClipActive(0, bar, true);
                for (const int bar : {1, 3, 5, 7})
                    setArrangementClipActive(1, bar, true);
                for (const int bar : {0, 4})
                    setArrangementClipActive(2, bar, true);
            }

            sequencerPlaying.store(false);
            sequencerResetRequested.store(true);
            if (path.isNotEmpty())
                restoreSoundFont(path, bank, program);
        }
    }
}

void PaganAudioProcessor::restoreSoundFont(const juce::String& path, int bank, int program) {
    const juce::File file(path);
    if (!file.existsAsFile())
        return;

    juce::String errorMessage;
    auto nextEngine = createEngine(file, sampleRate.load(), errorMessage);
    if (nextEngine == nullptr)
        return;

    std::unique_ptr<SynthEngine> previousEngine;
    {
        const juce::ScopedLock lock(engineLock);
        previousEngine = std::move(engine);
        engine = std::move(nextEngine);
        soundFontPath = path;
        selectedPreset = 0;
        for (size_t index = 0; index < engine->presets.size(); ++index) {
            const auto& preset = engine->presets[index];
            if (preset.bank == bank && preset.program == program) {
                selectedPreset = static_cast<int>(index);
                break;
            }
        }
        selectPresetLocked(selectedPreset);
    }
}

juce::AudioProcessorEditor* PaganAudioProcessor::createEditor() {
    return new PaganAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new PaganAudioProcessor();
}
