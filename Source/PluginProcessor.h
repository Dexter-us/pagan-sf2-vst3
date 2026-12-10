// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include <fluidsynth.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

struct PaganPreset {
    juce::String name;
    int bank = 0;
    int program = 0;
};

class PaganAudioProcessor final : public juce::AudioProcessor {
public:
    static constexpr int sequencerStepCount = 16;
    static constexpr int sequencerPitchRowCount = 12;
    static constexpr int sequencerTrackCount = 4;
    static constexpr int arrangementBarCount = 8;
    using PatternState = std::array<int, sequencerTrackCount * sequencerStepCount * sequencerPitchRowCount>;
    using ArrangementState = std::array<bool, sequencerTrackCount * arrangementBarCount>;

    PaganAudioProcessor();
    ~PaganAudioProcessor() override;

    using juce::AudioProcessor::processBlock;
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destinationData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    bool loadSoundFont(const juce::File& file, juce::String& errorMessage);
    juce::String getSoundFontPath() const;
    std::vector<PaganPreset> getPresets() const;
    int getCurrentPreset() const;
    void selectPreset(int index);
    juce::AudioProcessorValueTreeState& getParameters();
    bool isSequencerPlaying() const;
    void setSequencerPlaying(bool shouldPlay);
    int getSequencerTempo() const;
    void setSequencerTempo(int beatsPerMinute);
    int getSequencerOctave() const;
    void setSequencerOctave(int octave);
    bool isSequencerStepActive(int track, int row, int step) const;
    void setSequencerStepActive(int track, int row, int step, bool isActive);
    int getSequencerNoteLength(int track, int row, int step) const;
    void setSequencerNoteLength(int track, int row, int step, int length);
    bool isArrangementClipActive(int track, int bar) const;
    void setArrangementClipActive(int track, int bar, bool isActive);
    void copySequenceState(PatternState& pattern, ArrangementState& arrangement) const;
    void restoreSequenceState(const PatternState& pattern, const ArrangementState& arrangement);
    int getCurrentSequencerStep() const;
    int getCurrentArrangementBar() const;

private:
    struct SynthEngine;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    static std::unique_ptr<SynthEngine> createEngine(
        const juce::File& file,
        double sampleRate,
        juce::String& errorMessage
    );
    void renderFrames(juce::AudioBuffer<float>& buffer, int startFrame, int frameCount);
    void dispatchMidi(const juce::MidiMessage& message);
    void addSequencerEvents(juce::MidiBuffer& midiMessages, int numSamples);
    void selectPresetLocked(int index);
    void restoreSoundFont(const juce::String& path, int bank, int program);

    juce::AudioProcessorValueTreeState parameters;
    mutable juce::CriticalSection engineLock;
    std::unique_ptr<SynthEngine> engine;
    juce::String soundFontPath;
    std::atomic<int> sampleRate{44100};
    int selectedPreset = 0;
    std::vector<float> monoScratch;
    std::array<std::atomic<int>, sequencerTrackCount * sequencerStepCount * sequencerPitchRowCount> sequencerPattern;
    std::array<std::atomic<bool>, sequencerTrackCount * arrangementBarCount> arrangementClips;
    std::atomic<bool> sequencerPlaying{false};
    std::atomic<bool> sequencerResetRequested{false};
    std::atomic<int> sequencerTempo{120};
    std::atomic<int> sequencerOctave{3};
    std::atomic<int> currentSequencerStep{-1};
    std::atomic<int> currentArrangementBar{-1};
    double sequencerPpq = 0.0;
    double lastHostPpq = 0.0;
    bool sequencerWasPlaying = false;
    bool sequencerWasHostSynced = false;
    std::array<int, sequencerTrackCount * sequencerPitchRowCount> sequencerActiveNotes{};
    std::array<double, sequencerTrackCount * sequencerPitchRowCount> sequencerNoteOffPpq{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PaganAudioProcessor)
};
