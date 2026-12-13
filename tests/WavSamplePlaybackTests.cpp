#include "../Source/PluginProcessor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void writeU16(std::ostream& output, std::uint16_t value) {
    output.put(static_cast<char>(value & 0xff));
    output.put(static_cast<char>((value >> 8) & 0xff));
}

void writeU32(std::ostream& output, std::uint32_t value) {
    output.put(static_cast<char>(value & 0xff));
    output.put(static_cast<char>((value >> 8) & 0xff));
    output.put(static_cast<char>((value >> 16) & 0xff));
    output.put(static_cast<char>((value >> 24) & 0xff));
}

void writeWav(const std::filesystem::path& path, const std::vector<std::int16_t>& samples) {
    constexpr std::uint32_t sampleRate = 44100;
    constexpr std::uint16_t channelCount = 1;
    constexpr std::uint16_t bitsPerSample = 16;
    const auto dataBytes = static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t));
    std::ofstream output(path, std::ios::binary);
    output.write("RIFF", 4);
    writeU32(output, 36 + dataBytes);
    output.write("WAVEfmt ", 8);
    writeU32(output, 16);
    writeU16(output, 1);
    writeU16(output, channelCount);
    writeU32(output, sampleRate);
    writeU32(output, sampleRate * channelCount * bitsPerSample / 8);
    writeU16(output, channelCount * bitsPerSample / 8);
    writeU16(output, bitsPerSample);
    output.write("data", 4);
    writeU32(output, dataBytes);
    for (const auto sample : samples)
        writeU16(output, static_cast<std::uint16_t>(sample));
    if (!output)
        throw std::runtime_error("Could not write test WAV: " + path.string());
}

class TemporaryWavFiles {
public:
    TemporaryWavFiles() {
        const auto uniqueSuffix = std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()
        );
        directory = std::filesystem::temp_directory_path() /
            ("heretic-wav-tests-" + uniqueSuffix);
        std::filesystem::create_directories(directory);

        std::vector<std::int16_t> ramp(256);
        for (std::size_t index = 0; index < ramp.size(); ++index)
            ramp[index] = static_cast<std::int16_t>(-16000 + static_cast<int>(index) * 120);
        rampFile = directory / "ramp.wav";
        writeWav(rampFile, ramp);

        lowLevelFile = directory / "low.wav";
        writeWav(lowLevelFile, std::vector<std::int16_t>(256, 6000));
        highLevelFile = directory / "high.wav";
        writeWav(highLevelFile, std::vector<std::int16_t>(256, 24000));
        longLevelFile = directory / "long.wav";
        writeWav(longLevelFile, std::vector<std::int16_t>(44100, 24000));
    }

    ~TemporaryWavFiles() {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    }

    std::filesystem::path directory;
    std::filesystem::path rampFile;
    std::filesystem::path lowLevelFile;
    std::filesystem::path highLevelFile;
    std::filesystem::path longLevelFile;
};

void prepare(PaganAudioProcessor& processor) {
    processor.prepareToPlay(44100.0, 256);
    processor.setAudioSourceMode(PaganAudioProcessor::AudioSourceMode::WavSamples);
}

void loadSingleSample(
    PaganAudioProcessor& processor,
    const std::filesystem::path& file,
    PaganAudioProcessor::WavPlaybackMode mode,
    int rootKey = 60
) {
    prepare(processor);
    processor.setWavPlaybackMode(mode);
    processor.setSingleWavRootKey(rootKey);
    juce::String error;
    if (!processor.loadWavSample(juce::File(file.string()), 0, 127, rootKey, true, error))
        throw std::runtime_error("Could not load test WAV: " + error.toStdString());
}

std::vector<float> renderLiveNote(PaganAudioProcessor& processor, int midiNote) {
    juce::AudioBuffer<float> audio(2, 64);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, midiNote, 1.0f), 0);
    processor.processBlock(audio, midi);

    std::vector<float> output(static_cast<std::size_t>(audio.getNumSamples()));
    for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        output[static_cast<std::size_t>(frame)] = audio.getSample(0, frame);
    return output;
}

void require(bool condition, const std::string& message) {
    if (!condition)
        throw std::runtime_error(message);
}

void testHostPluginIdentityAndMidiCapabilities() {
    PaganAudioProcessor processor;
    require(processor.getName() == "Heretic", "Host-visible plugin name is not Heretic.");
    require(processor.acceptsMidi(), "The instrument must accept MIDI input.");
    require(processor.producesMidi(), "The plugin must declare MIDI output.");
    require(!processor.isMidiEffect(), "The plugin must be an instrument, not a MIDI effect.");
}

void clearNotes(PaganAudioProcessor& processor) {
    for (int track = 0; track < PaganAudioProcessor::sequencerTrackCount; ++track) {
        for (int index = 0; index < PaganAudioProcessor::maxNotesPerTrack; ++index)
            processor.setNoteEvent(track, index, {});
    }
}

PaganAudioProcessor::NoteEventState makeTestNote(
    int midiNote,
    std::int64_t startTick,
    std::int64_t durationTicks
) {
    PaganAudioProcessor::NoteEventState note;
    note.active = true;
    note.row = 127 - midiNote;
    note.startTick = startTick;
    note.durationTicks = durationTicks;
    note.anchorCellTicks = PaganAudioProcessor::ticksPerBeat / 4;
    return note;
}

void testMidiOutputToggleAndNoteTiming(const TemporaryWavFiles& files) {
    PaganAudioProcessor disabledProcessor;
    require(disabledProcessor.producesMidi(),
            "Plugin does not advertise MIDI output capability.");
    loadSingleSample(
        disabledProcessor,
        files.highLevelFile,
        PaganAudioProcessor::WavPlaybackMode::Unpitched
    );
    clearNotes(disabledProcessor);
    disabledProcessor.setNoteEvent(0, 0, makeTestNote(48, 0, 500000));
    disabledProcessor.setSequencerPlaying(true);
    require(
        !disabledProcessor.isSequencerMidiOutputEnabled(),
        "Sequencer MIDI output should be disabled by default."
    );

    juce::AudioBuffer<float> disabledAudio(2, 256);
    juce::MidiBuffer disabledMidi;
    disabledMidi.addEvent(juce::MidiMessage::noteOn(1, 72, 1.0f), 5);
    disabledProcessor.processBlock(disabledAudio, disabledMidi);
    require(disabledMidi.getNumEvents() == 0, "Disabled MIDI output emitted events.");
    require(
        std::abs(disabledAudio.getSample(0, 5)) > 0.05f,
        "Internal WAV playback stopped when MIDI output was disabled."
    );

    PaganAudioProcessor outputProcessor;
    loadSingleSample(
        outputProcessor,
        files.highLevelFile,
        PaganAudioProcessor::WavPlaybackMode::Unpitched
    );
    clearNotes(outputProcessor);
    auto offsetNote = makeTestNote(48, 0, 500000);
    offsetNote.offsetMode = PaganAudioProcessor::OffsetMode::Milliseconds;
    offsetNote.offsetAmount = 5;
    offsetNote.offsetDirection = 1;
    outputProcessor.setNoteEvent(0, 0, offsetNote);
    outputProcessor.setSequencerMidiOutputEnabled(true);

    juce::MemoryBlock savedState;
    outputProcessor.getStateInformation(savedState);
    PaganAudioProcessor restored;
    restored.setStateInformation(savedState.getData(), static_cast<int>(savedState.getSize()));
    require(
        restored.isSequencerMidiOutputEnabled(),
        "Sequencer MIDI output setting was not restored."
    );

    outputProcessor.setSequencerPlaying(true);
    juce::AudioBuffer<float> outputAudio(2, 22050);
    juce::MidiBuffer outputMidi;
    outputMidi.addEvent(juce::MidiMessage::noteOn(1, 72, 1.0f), 5);
    outputProcessor.processBlock(outputAudio, outputMidi);
    require(outputMidi.getNumEvents() == 2, "Output did not contain one sequencer note pair.");

    auto event = outputMidi.begin();
    const auto noteOnMetadata = *event++;
    const auto noteOffMetadata = *event;
    const auto noteOn = noteOnMetadata.getMessage();
    const auto noteOff = noteOffMetadata.getMessage();
    require(noteOn.isNoteOn() && noteOn.getNoteNumber() == 48,
            "MIDI output included the wrong note or echoed live MIDI input.");
    require(noteOnMetadata.samplePosition == 221,
            "MIDI output did not respect the note's 5 ms timing offset.");
    require(noteOff.isNoteOff() && noteOff.getNoteNumber() == 48,
            "MIDI output did not include the sequencer note-off.");
    require(noteOffMetadata.samplePosition == 11246,
            "MIDI note-off did not respect the note's duration and offset.");

    auto chanceNote = makeTestNote(49, 1500000, 100000);
    chanceNote.playChancePercent = 0;
    outputProcessor.setNoteEvent(0, 1, chanceNote);
    outputMidi.clear();
    juce::AudioBuffer<float> chanceAudio(2, 22050);
    outputProcessor.processBlock(chanceAudio, outputMidi);
    require(outputMidi.getNumEvents() == 0, "A zero-chance note was sent to MIDI output.");
}

void testFullMidiPitchRange(const TemporaryWavFiles& files) {
    PaganAudioProcessor processor;
    loadSingleSample(
        processor,
        files.highLevelFile,
        PaganAudioProcessor::WavPlaybackMode::Unpitched
    );
    clearNotes(processor);
    processor.setNoteEvent(0, 0, makeTestNote(0, 0, 500000));
    processor.setNoteEvent(0, 1, makeTestNote(127, 0, 500000));
    processor.setSequencerMidiOutputEnabled(true);
    processor.setSequencerPlaying(true);

    juce::AudioBuffer<float> audio(2, 22050);
    juce::MidiBuffer midi;
    processor.processBlock(audio, midi);

    bool sentLowestPitch = false;
    bool sentHighestPitch = false;
    for (const auto metadata : midi) {
        const auto message = metadata.getMessage();
        if (!message.isNoteOn())
            continue;
        sentLowestPitch = sentLowestPitch || message.getNoteNumber() == 0;
        sentHighestPitch = sentHighestPitch || message.getNoteNumber() == 127;
    }
    require(
        sentLowestPitch && sentHighestPitch,
        "The sequencer did not send both ends of the 128-note MIDI range."
    );
}

void testLegacyPitchStateMigration() {
    PaganAudioProcessor source;
    clearNotes(source);

    juce::MemoryBlock currentState;
    source.getStateInformation(currentState);
    auto xml = juce::AudioProcessor::getXmlFromBinary(
        currentState.getData(),
        static_cast<int>(currentState.getSize())
    );
    require(xml != nullptr, "Could not decode the current plugin state for migration test.");

    auto legacyState = juce::ValueTree::fromXml(*xml);
    legacyState.removeProperty("pitchRangeVersion", nullptr);
    legacyState.setProperty("sequencerOctave", 4, nullptr);
    legacyState.setProperty("note_0_0_active", true, nullptr);
    legacyState.setProperty("note_0_0_row", 11, nullptr);
    legacyState.setProperty("note_0_0_start", juce::String("0"), nullptr);
    legacyState.setProperty("note_0_0_length", juce::String("100000"), nullptr);
    legacyState.setProperty("note_0_0_cell", juce::String("100000"), nullptr);

    auto legacyXml = legacyState.createXml();
    require(legacyXml != nullptr, "Could not encode the legacy plugin state for migration test.");
    juce::MemoryBlock legacyBinary;
    juce::AudioProcessor::copyXmlToBinary(*legacyXml, legacyBinary);

    PaganAudioProcessor restored;
    restored.setStateInformation(
        legacyBinary.getData(),
        static_cast<int>(legacyBinary.getSize())
    );
    const auto note = restored.getNoteEvent(0, 0);
    require(
        note.active && note.row == 67,
        "Legacy C4 note was not preserved when expanding the pitch range."
    );
}

void testArrangementClipMovementAndState() {
    PaganAudioProcessor processor;
    for (int clipIndex = 0; clipIndex < PaganAudioProcessor::arrangementBarCount; ++clipIndex)
        processor.setArrangementClipActive(0, clipIndex, false);

    const int firstClip = processor.addArrangementClipAtTick(0, 0);
    const int secondClip = processor.addArrangementClipAtTick(
        0,
        PaganAudioProcessor::ticksPerBar * 2
    );
    require(firstClip >= 0 && secondClip >= 0, "Could not create test arrangement clips.");

    const auto oneBar = PaganAudioProcessor::ticksPerBar;
    const auto movedStart = processor.setArrangementClipStartTick(0, firstClip, oneBar);
    require(movedStart == oneBar, "Pattern clip did not move to its requested start.");
    require(
        processor.setArrangementClipStartTick(0, firstClip, oneBar + oneBar / 2) == oneBar,
        "Pattern clip moved into an occupied clip."
    );

    PaganAudioProcessor::PatternState pattern;
    PaganAudioProcessor::ArrangementState arrangement{};
    processor.copySequenceState(pattern, arrangement);
    processor.setArrangementClipStartTick(0, firstClip, 0);
    processor.restoreSequenceState(pattern, arrangement);
    require(
        processor.getArrangementClipStartTick(0, firstClip) == oneBar,
        "Undo snapshot did not restore the pattern clip position."
    );

    juce::MemoryBlock savedState;
    processor.getStateInformation(savedState);
    PaganAudioProcessor restored;
    restored.setStateInformation(savedState.getData(), static_cast<int>(savedState.getSize()));
    require(
        restored.isArrangementClipActive(0, firstClip) &&
            restored.getArrangementClipStartTick(0, firstClip) == oneBar,
        "Pattern clip position was not saved and restored."
    );

    auto xml = juce::AudioProcessor::getXmlFromBinary(
        savedState.getData(),
        static_cast<int>(savedState.getSize())
    );
    require(xml != nullptr, "Could not decode plugin state for legacy clip test.");
    auto legacyState = juce::ValueTree::fromXml(*xml);
    legacyState.removeProperty(
        juce::Identifier("clipStart_0_" + juce::String(firstClip)),
        nullptr
    );
    auto legacyXml = legacyState.createXml();
    require(legacyXml != nullptr, "Could not encode legacy clip state.");
    juce::MemoryBlock legacyBinary;
    juce::AudioProcessor::copyXmlToBinary(*legacyXml, legacyBinary);
    PaganAudioProcessor restoredLegacy;
    restoredLegacy.setStateInformation(
        legacyBinary.getData(),
        static_cast<int>(legacyBinary.getSize())
    );
    require(
        restoredLegacy.getArrangementClipStartTick(0, firstClip) ==
            static_cast<std::int64_t>(firstClip) * oneBar,
        "Old arrangement states did not restore clips to their original bars."
    );
}

void testPatternClipOffsetPlayback() {
    PaganAudioProcessor processor;
    clearNotes(processor);
    processor.setNoteEvent(0, 0, makeTestNote(60, 0, 100000));
    for (int track = 0; track < PaganAudioProcessor::sequencerTrackCount; ++track)
        for (int clipIndex = 0; clipIndex < PaganAudioProcessor::arrangementBarCount; ++clipIndex)
            processor.setArrangementClipActive(track, clipIndex, false);

    const auto clipOffset = PaganAudioProcessor::ticksPerBeat / 4;
    require(
        processor.addArrangementClipAtTick(0, clipOffset) >= 0,
        "Could not create the offset pattern clip."
    );
    processor.setSequencerMidiOutputEnabled(true);
    processor.prepareToPlay(44100.0, 6000);
    processor.setSequencerPlaying(true);

    juce::AudioBuffer<float> audio(2, 6000);
    juce::MidiBuffer midi;
    processor.processBlock(audio, midi);

    int noteOnSample = -1;
    for (const auto event : midi) {
        if (event.getMessage().isNoteOn()) {
            noteOnSample = event.samplePosition;
            break;
        }
    }
    require(noteOnSample >= 0, "Shifted pattern did not produce its note.");
    require(
        noteOnSample >= 5512 && noteOnSample <= 5513,
        "Pattern clip movement did not shift playback by a sixteenth note."
    );
}

void testMidiOutputStopAndDisableCleanup(const TemporaryWavFiles& files) {
    PaganAudioProcessor processor;
    loadSingleSample(
        processor,
        files.highLevelFile,
        PaganAudioProcessor::WavPlaybackMode::Unpitched
    );
    clearNotes(processor);
    processor.setNoteEvent(0, 0, makeTestNote(48, 0, 4000000));
    processor.setSequencerMidiOutputEnabled(true);
    processor.setSequencerPlaying(true);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    processor.processBlock(audio, midi);
    require(midi.getNumEvents() == 1 && (*midi.begin()).getMessage().isNoteOn(),
            "Long sequencer note was not sent to MIDI output.");

    processor.setSequencerPlaying(false);
    midi.clear();
    juce::AudioBuffer<float> stopAudio(2, 64);
    processor.processBlock(stopAudio, midi);
    require(midi.getNumEvents() == 1 && (*midi.begin()).getMessage().isNoteOff(),
            "Stopping the sequencer did not send a MIDI note-off.");

    processor.setSequencerPlaying(true);
    midi.clear();
    juce::AudioBuffer<float> restartAudio(2, 64);
    processor.processBlock(restartAudio, midi);
    require(midi.getNumEvents() == 1 && (*midi.begin()).getMessage().isNoteOn(),
            "Restarting the sequencer did not send a new MIDI note-on.");

    processor.setSequencerMidiOutputEnabled(false);
    midi.clear();
    juce::AudioBuffer<float> disableAudio(2, 64);
    processor.processBlock(disableAudio, midi);
    require(midi.getNumEvents() == 1 && (*midi.begin()).getMessage().isNoteOff(),
            "Disabling output left a MIDI note stuck on.");
    require(
        std::abs(disableAudio.getSample(0, 0)) > 0.05f,
        "Disabling MIDI output stopped the instrument's internal audio."
    );
}

void testPitchAndUnpitchedModes(const TemporaryWavFiles& files) {
    PaganAudioProcessor rootNoteProcessor;
    PaganAudioProcessor octaveUpProcessor;
    loadSingleSample(
        rootNoteProcessor,
        files.rampFile,
        PaganAudioProcessor::WavPlaybackMode::PitchAcrossNotes
    );
    loadSingleSample(
        octaveUpProcessor,
        files.rampFile,
        PaganAudioProcessor::WavPlaybackMode::PitchAcrossNotes
    );
    const auto rootOutput = renderLiveNote(rootNoteProcessor, 60);
    const auto octaveOutput = renderLiveNote(octaveUpProcessor, 72);
    require(
        std::abs(rootOutput[10] - octaveOutput[10]) > 0.015f,
        "Pitch-across-notes mode did not change sample playback rate."
    );
    rootNoteProcessor.setSingleWavRootKey(67);
    juce::MemoryBlock singleSampleState;
    rootNoteProcessor.getStateInformation(singleSampleState);
    PaganAudioProcessor restoredSingleSample;
    restoredSingleSample.setStateInformation(
        singleSampleState.getData(),
        static_cast<int>(singleSampleState.getSize())
    );
    require(
        restoredSingleSample.getSingleWavRootKey() == 67,
        "Single-sample root MIDI key was not restored."
    );
    require(
        restoredSingleSample.getWavSampleZoneInfo(0).filePath ==
            juce::File(files.rampFile.string()).getFullPathName(),
        "Single-sample WAV path was not restored."
    );

    PaganAudioProcessor unpitchedLowNote;
    PaganAudioProcessor unpitchedHighNote;
    loadSingleSample(
        unpitchedLowNote,
        files.rampFile,
        PaganAudioProcessor::WavPlaybackMode::Unpitched
    );
    loadSingleSample(
        unpitchedHighNote,
        files.rampFile,
        PaganAudioProcessor::WavPlaybackMode::Unpitched
    );
    const auto lowOutput = renderLiveNote(unpitchedLowNote, 60);
    const auto highOutput = renderLiveNote(unpitchedHighNote, 72);
    for (std::size_t index = 0; index < lowOutput.size(); ++index) {
        require(
            std::abs(lowOutput[index] - highOutput[index]) < 0.000001f,
            "Unpitched mode changed sample playback rate with MIDI note."
        );
    }
}

void testKeyMappingAndState(const TemporaryWavFiles& files) {
    PaganAudioProcessor processor;
    prepare(processor);
    processor.setWavPlaybackMode(PaganAudioProcessor::WavPlaybackMode::KeyMapped);

    juce::String error;
    require(
        processor.loadWavSample(
            juce::File(files.lowLevelFile.string()),
            60,
            60,
            60,
            false,
            error
        ),
        "Could not load the first key-mapped WAV: " + error.toStdString()
    );
    require(
        processor.loadWavSample(
            juce::File(files.highLevelFile.string()),
            61,
            61,
            61,
            false,
            error
        ),
        "Could not load the second key-mapped WAV: " + error.toStdString()
    );
    require(
        !processor.loadWavSample(
            juce::File(files.highLevelFile.string()),
            61,
            62,
            61,
            false,
            error
        ),
        "Overlapping sample key ranges should be rejected."
    );

    const auto lowOutput = renderLiveNote(processor, 60);
    const auto highOutput = renderLiveNote(processor, 61);
    require(
        highOutput[0] > lowOutput[0] * 2.0f,
        "MIDI key mapping did not select the WAV assigned to that key."
    );

    juce::MemoryBlock savedState;
    processor.getStateInformation(savedState);
    PaganAudioProcessor restored;
    restored.setStateInformation(savedState.getData(), static_cast<int>(savedState.getSize()));
    require(
        restored.getAudioSourceMode() == PaganAudioProcessor::AudioSourceMode::WavSamples,
        "WAV source selection was not restored."
    );
    require(
        restored.getWavPlaybackMode() == PaganAudioProcessor::WavPlaybackMode::KeyMapped,
        "WAV playback mode was not restored."
    );
    require(restored.getWavSampleZoneCount() == 2, "WAV mappings were not restored.");
    require(
        restored.getWavSampleZoneInfo(0).filePath ==
            juce::File(files.lowLevelFile.string()).getFullPathName(),
        "Mapped WAV file path was not restored."
    );
    const auto restoredSecondZone = restored.getWavSampleZoneInfo(1);
    require(
        restoredSecondZone.lowKey == 61 &&
            restoredSecondZone.highKey == 61 &&
            restoredSecondZone.rootKey == 61,
        "Mapped WAV key range or root key was not restored."
    );
    require(restored.hasPlayableSource(), "Restored WAV files did not load.");
}

void testSequencerPlayback(const TemporaryWavFiles& files) {
    PaganAudioProcessor processor;
    loadSingleSample(
        processor,
        files.highLevelFile,
        PaganAudioProcessor::WavPlaybackMode::Unpitched
    );
    processor.setSequencerPlaying(true);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    processor.processBlock(audio, midi);
    require(
        std::abs(audio.getSample(0, 0)) > 0.05f,
        "Sequencer-generated MIDI did not trigger the loaded WAV sample."
    );
}

void testSamePitchNotesCanOverlap() {
    PaganAudioProcessor processor;
    const auto first = makeTestNote(60, 120, 360);
    const auto second = makeTestNote(60, 240, 240);
    processor.setNoteEvent(0, 0, first);
    processor.setNoteEvent(0, 1, second);

    const auto storedFirst = processor.getNoteEvent(0, 0);
    const auto storedSecond = processor.getNoteEvent(0, 1);
    require(
        storedFirst.active && storedSecond.active &&
            storedFirst.startTick == 120 && storedFirst.durationTicks == 360 &&
            storedSecond.startTick == 240 && storedSecond.durationTicks == 240,
        "Overlapping notes on the same pitch were shortened or rejected."
    );
}

void testGridNoteLengthStopsEveryWavMode(const TemporaryWavFiles& files) {
    const std::array modes{
        PaganAudioProcessor::WavPlaybackMode::PitchAcrossNotes,
        PaganAudioProcessor::WavPlaybackMode::Unpitched,
        PaganAudioProcessor::WavPlaybackMode::KeyMapped
    };

    for (const auto mode : modes) {
        PaganAudioProcessor processor;
        loadSingleSample(processor, files.longLevelFile, mode);
        clearNotes(processor);
        processor.setNoteEvent(0, 0, makeTestNote(60, 0, 96));
        processor.setArrangementClipActive(0, 0, true);
        processor.setSequencerPlaying(true);

        juce::AudioBuffer<float> audio(2, 4096);
        juce::MidiBuffer midi;
        processor.processBlock(audio, midi);
        require(
            std::abs(audio.getSample(0, 100)) > 0.1f,
            "A short grid note did not trigger its WAV sample."
        );

        float tailPeak = 0.0f;
        for (int frame = 2500; frame < audio.getNumSamples(); ++frame)
            tailPeak = std::max(tailPeak, std::abs(audio.getSample(0, frame)));
        require(
            tailPeak < 0.001f,
            "A WAV sample continued playing well after its grid note-off."
        );
    }
}

void testVariableBeatLengthsAndCellBoundaries(const TemporaryWavFiles& files) {
    PaganAudioProcessor processor;
    const auto beatDuration = PaganAudioProcessor::ticksPerBeat * 3 / 2;
    processor.setBeatDurationTicks(0, beatDuration);
    require(
        processor.getBarDurationTicks() == PaganAudioProcessor::ticksPerBar +
            PaganAudioProcessor::ticksPerBeat / 2,
        "Resizing a beat did not change the total bar duration."
    );
    require(
        processor.patternTickToTimeTick(PaganAudioProcessor::ticksPerBeat / 2) ==
            PaganAudioProcessor::ticksPerBeat * 3 / 4,
        "Beat scaling did not map pattern positions into the resized beat."
    );
    require(
        std::abs(processor.getBeatTimeScaleForPatternTick(0) - 1.5) < 0.000001,
        "Resized beat scale was not reported correctly."
    );
    require(
        processor.timeTickToPatternTick(beatDuration) == PaganAudioProcessor::ticksPerBeat,
        "Resized beat boundary did not map back to the pattern timeline."
    );

    PaganAudioProcessor::PatternState pattern;
    PaganAudioProcessor::ArrangementState arrangement{};
    processor.copySequenceState(pattern, arrangement);
    processor.setBeatDurationTicks(0, PaganAudioProcessor::ticksPerBeat * 2);
    processor.restoreSequenceState(pattern, arrangement);
    require(
        processor.getBeatDurations()[0] == beatDuration,
        "Undo snapshot did not restore the resized beat duration."
    );

    juce::MemoryBlock savedState;
    processor.getStateInformation(savedState);
    PaganAudioProcessor restored;
    restored.setStateInformation(savedState.getData(), static_cast<int>(savedState.getSize()));
    require(
        restored.getBeatDurations()[0] == beatDuration,
        "Saved plugin state did not restore the resized beat duration."
    );

    std::int64_t newStartTick = 0;
    std::int64_t newLengthTicks = 0;
    juce::String errorMessage;
    require(
        processor.adjustSubdivisionCellWidthByTicks(
            0,
            0,
            PaganAudioProcessor::ticksPerBeat / 4,
            PaganAudioProcessor::ticksPerBeat / 20,
            newStartTick,
            newLengthTicks,
            errorMessage
        ),
        "Dragging a numbered cell boundary failed: " + errorMessage.toStdString()
    );
    const auto resizedDivision = processor.getSubdivisionNode(0, 0);
    require(
        newStartTick == 0 &&
            newLengthTicks == PaganAudioProcessor::ticksPerBeat / 4 +
                PaganAudioProcessor::ticksPerBeat / 20,
        "Dragged cell boundary did not update the selected cell width."
    );
    require(
        resizedDivision.childLengths[0] == newLengthTicks &&
            resizedDivision.childLengths[1] ==
                PaganAudioProcessor::ticksPerBeat / 4 -
                PaganAudioProcessor::ticksPerBeat / 20,
        "Dragged cell boundary did not transfer width to its adjacent cell."
    );

    PaganAudioProcessor playbackProcessor;
    loadSingleSample(
        playbackProcessor,
        files.highLevelFile,
        PaganAudioProcessor::WavPlaybackMode::Unpitched
    );
    clearNotes(playbackProcessor);
    playbackProcessor.setBeatDurationTicks(0, beatDuration);
    playbackProcessor.setNoteEvent(
        0,
        0,
        makeTestNote(48, PaganAudioProcessor::ticksPerBeat, 100000)
    );
    playbackProcessor.setArrangementClipActive(0, 1, true);
    playbackProcessor.setSequencerMidiOutputEnabled(true);
    playbackProcessor.setSequencerPlaying(true);
    juce::AudioBuffer<float> audio(2, 143325);
    juce::MidiBuffer midi;
    playbackProcessor.processBlock(audio, midi);
    require(midi.getNumEvents() == 4, "Custom-duration loop did not repeat the note.");
    auto midiEvent = midi.begin();
    const auto firstNoteOn = *midiEvent++;
    const auto firstNoteOff = *midiEvent++;
    const auto secondNoteOn = *midiEvent++;
    const auto secondNoteOff = *midiEvent;
    require(
        firstNoteOn.getMessage().isNoteOn() && firstNoteOn.samplePosition == 33075 &&
            firstNoteOff.getMessage().isNoteOff() && firstNoteOff.samplePosition == 35280,
        "Resizing the first beat did not delay the next beat in playback."
    );
    require(
        secondNoteOn.getMessage().isNoteOn() && secondNoteOn.samplePosition == 132300 &&
            secondNoteOff.getMessage().isNoteOff() && secondNoteOff.samplePosition == 134505,
        "Sequencer did not repeat at the resized custom bar duration."
    );
}

std::string make19EdoScaleText() {
    std::ostringstream text;
    text << "19 equal divisions of the octave\n19\n";
    for (int degree = 1; degree <= 19; ++degree)
        text << std::to_string(1200.0 * static_cast<double>(degree) / 19.0) << '\n';
    return text.str();
}

std::string make19EdoKeyboardMapText() {
    std::ostringstream text;
    text << "19\n0\n127\n60\n60\n261.6255653005986\n19\n";
    for (int degree = 0; degree < 19; ++degree)
        text << degree << '\n';
    return text.str();
}

void testScalaTuningAndMidiTuningStandard(const TemporaryWavFiles& files) {
    const auto scaleText = make19EdoScaleText();
    const auto keyboardMapText = make19EdoKeyboardMapText();
    heretic::tuning::TuningTable defaultMap;
    std::string defaultMapError;
    require(
        heretic::tuning::parseScala(scaleText, {}, defaultMap, defaultMapError),
        "Could not parse a Scala scale without a .kbm file: " + defaultMapError
    );
    require(
        std::abs(defaultMap.frequencyHz[60] - 261.6255653005986) < 0.0001 &&
            defaultMap.mapped[60],
        "Default Scala mapping did not anchor the scale root at MIDI C4."
    );
    auto integerRatioScale = scaleText;
    const auto octaveCents = integerRatioScale.rfind("1200.000000\n");
    require(octaveCents != std::string::npos, "Could not prepare integer-ratio Scala test.");
    integerRatioScale.replace(octaveCents, 12, "2\n");
    heretic::tuning::TuningTable integerRatioTuning;
    std::string integerRatioError;
    require(
        heretic::tuning::parseScala(
            integerRatioScale,
            {},
            integerRatioTuning,
            integerRatioError
        ) && std::abs(integerRatioTuning.frequencyHz[79] - 523.2511306011972) < 0.001,
        "Scala integer interval did not parse as a ratio."
    );

    heretic::tuning::TuningTable parsed;
    std::string parseError;
    require(
        heretic::tuning::parseScala(scaleText, keyboardMapText, parsed, parseError),
        "Could not parse valid Scala scale and keyboard map: " + parseError
    );
    const double expectedNineteenEdoStep = std::exp2(1.0 / 19.0);
    require(
        std::abs(
            heretic::tuning::playbackRateRatio(parsed, 61, 60) -
            expectedNineteenEdoStep
        ) < 0.00001,
        "WAV tuning did not use the loaded scale interval."
    );
    require(parsed.mtsMessages.size() == 2, "MTS tuning did not split 128 notes into valid packets.");
    require(
        parsed.mtsMessages[0].size() == 7 + 127 * 4 + 1 &&
            parsed.mtsMessages[1].size() == 7 + 4 + 1,
        "MTS tuning packets have an invalid size."
    );
    const auto& firstPacket = parsed.mtsMessages[0];
    require(
        firstPacket[0] == 0xf0 && firstPacket[1] == 0x7f &&
            firstPacket[3] == 0x08 && firstPacket[4] == 0x02 &&
            firstPacket[6] == 127 && firstPacket.back() == 0xf7,
        "MTS tuning packet does not use the Single Note Tuning Change format."
    );
    const auto key60Offset = static_cast<std::size_t>(7 + 60 * 4);
    require(
        firstPacket[key60Offset] == 60 && firstPacket[key60Offset + 1] == 60 &&
            firstPacket[key60Offset + 2] == 0 && firstPacket[key60Offset + 3] == 0,
        "MTS tuning did not encode the reference key as MIDI note 60."
    );
    auto unmappedKeyboardMap = keyboardMapText;
    const auto unmappedEntry = unmappedKeyboardMap.find("\n5\n");
    require(unmappedEntry != std::string::npos, "Could not prepare the unmapped-key test.");
    unmappedKeyboardMap.replace(unmappedEntry, 3, "\nx\n");
    heretic::tuning::TuningTable withUnmappedKey;
    std::string unmappedError;
    require(
        heretic::tuning::parseScala(
            scaleText,
            unmappedKeyboardMap,
            withUnmappedKey,
            unmappedError
        ) && !withUnmappedKey.mapped[65],
        "Scala keyboard-map x entry did not mark its MIDI key as unmapped."
    );

    const auto scalePath = files.directory / "nineteen-edo.scl";
    const auto keyboardMapPath = files.directory / "nineteen-edo.kbm";
    const auto unmappedKeyboardMapPath = files.directory / "nineteen-edo-unmapped.kbm";
    {
        std::ofstream scaleOutput(scalePath);
        scaleOutput << scaleText;
        std::ofstream mapOutput(keyboardMapPath);
        mapOutput << keyboardMapText;
        std::ofstream unmappedMapOutput(unmappedKeyboardMapPath);
        unmappedMapOutput << unmappedKeyboardMap;
    }

    PaganAudioProcessor unmappedProcessor;
    loadSingleSample(
        unmappedProcessor,
        files.highLevelFile,
        PaganAudioProcessor::WavPlaybackMode::PitchAcrossNotes,
        60
    );
    juce::String unmappedLoadError;
    require(
        unmappedProcessor.loadScalaTuning(
            juce::File(scalePath.string()),
            juce::File(unmappedKeyboardMapPath.string()),
            unmappedLoadError
        ),
        "Plugin could not load a Scala unmapped-key marker: " +
            unmappedLoadError.toStdString()
    );
    const auto unmappedAudio = renderLiveNote(unmappedProcessor, 65);
    require(
        std::all_of(unmappedAudio.begin(), unmappedAudio.end(), [](float value) {
            return std::abs(value) < 0.000001f;
        }),
        "A MIDI key marked x in the .kbm map still triggered a pitched WAV."
    );

    PaganAudioProcessor standardProcessor;
    loadSingleSample(
        standardProcessor,
        files.rampFile,
        PaganAudioProcessor::WavPlaybackMode::PitchAcrossNotes,
        60
    );
    const auto standardAudio = renderLiveNote(standardProcessor, 61);

    PaganAudioProcessor tunedProcessor;
    loadSingleSample(
        tunedProcessor,
        files.rampFile,
        PaganAudioProcessor::WavPlaybackMode::PitchAcrossNotes,
        60
    );
    juce::String loadError;
    require(
        tunedProcessor.loadScalaTuning(
            juce::File(scalePath.string()),
            juce::File(keyboardMapPath.string()),
            loadError
        ),
        "Plugin could not load Scala tuning files: " + loadError.toStdString()
    );
    const auto tunedAudio = renderLiveNote(tunedProcessor, 61);
    float maximumDifference = 0.0f;
    for (std::size_t index = 0; index < standardAudio.size(); ++index)
        maximumDifference = std::max(
            maximumDifference,
            std::abs(standardAudio[index] - tunedAudio[index])
        );
    require(
        maximumDifference > 0.001f,
        "Loaded Scala tuning did not change WAV sample playback pitch."
    );

    tunedProcessor.setSequencerMidiOutputEnabled(true);
    juce::AudioBuffer<float> audio(2, 64);
    juce::MidiBuffer midi;
    tunedProcessor.processBlock(audio, midi);
    require(midi.getNumEvents() == 2, "MIDI OUT did not send MTS tuning packets.");
    const auto firstMtsEvent = *midi.begin();
    const auto firstMtsMessage = firstMtsEvent.getMessage();
    require(
        firstMtsMessage.isSysEx() && firstMtsMessage.getRawDataSize() > 500 &&
            firstMtsMessage.getRawData()[0] == 0xf0 &&
            firstMtsMessage.getRawData()[4] == 0x02,
        "MIDI OUT did not forward a complete MTS tuning SysEx message."
    );

    juce::MemoryBlock savedState;
    tunedProcessor.getStateInformation(savedState);
    PaganAudioProcessor restored;
    restored.setStateInformation(savedState.getData(), static_cast<int>(savedState.getSize()));
    require(
        restored.hasCustomTuning() &&
            restored.getTuningDisplayName() == "19 equal divisions of the octave",
        "Plugin state did not restore the Scala tuning."
    );

    tunedProcessor.setSequencerMidiOutputEnabled(false);
    midi.clear();
    tunedProcessor.processBlock(audio, midi);
    const auto resetEvent = *midi.begin();
    const auto resetMessage = resetEvent.getMessage();
    const auto* resetBytes = resetMessage.getRawData();
    const auto resetKey61Offset = static_cast<std::size_t>(7 + 61 * 4);
    require(
        midi.getNumEvents() == 2 &&
            resetMessage.isSysEx() &&
            resetBytes[resetKey61Offset] == 61 &&
            resetBytes[resetKey61Offset + 1] == 61 &&
            resetBytes[resetKey61Offset + 2] == 0 &&
            resetBytes[resetKey61Offset + 3] == 0,
        "Disabling MIDI OUT did not restore standard tuning on the host instrument."
    );
}

} // namespace

int main() {
    try {
        TemporaryWavFiles files;
        testHostPluginIdentityAndMidiCapabilities();
        testPitchAndUnpitchedModes(files);
        testKeyMappingAndState(files);
        testSequencerPlayback(files);
        testSamePitchNotesCanOverlap();
        testGridNoteLengthStopsEveryWavMode(files);
        testMidiOutputToggleAndNoteTiming(files);
        testFullMidiPitchRange(files);
        testLegacyPitchStateMigration();
        testArrangementClipMovementAndState();
        testPatternClipOffsetPlayback();
        testMidiOutputStopAndDisableCleanup(files);
        testVariableBeatLengthsAndCellBoundaries(files);
        testScalaTuningAndMidiTuningStandard(files);
        std::cout << "WAV, MIDI, tuning, arrangement movement, and sequencing tests passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "WAV sample test failed: " << error.what() << '\n';
        return 1;
    }
}
