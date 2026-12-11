// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include <fluidsynth.h>

#include <array>
#include <atomic>
#include <cstdint>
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
    static constexpr int maxNotesPerTrack = 128;
    static constexpr int maxSubdivisionNodesPerTrack = 256;
    static constexpr int maxSubdivisionChildren = 16;
    static constexpr int maxColumnTimingsPerTrack = 256;
    static constexpr std::int64_t ticksPerBeat = 1'000'000;
    static constexpr std::int64_t ticksPerBar = ticksPerBeat * 4;
    enum class OffsetMode : int { CellFraction = 0, Milliseconds = 1 };

    struct NoteEventState {
        bool active = false;
        int row = 0;
        std::int64_t startTick = 0;
        std::int64_t durationTicks = 0;
        std::int64_t anchorCellTicks = 0;
        int offsetAmount = 0;
        int offsetDirection = 0;
        int playChancePercent = 100;
        OffsetMode offsetMode = OffsetMode::CellFraction;
    };
    struct SubdivisionNodeState {
        bool active = false;
        std::int64_t startTick = 0;
        std::int64_t lengthTicks = 0;
        int count = 0;
        std::array<std::int64_t, maxSubdivisionChildren> childLengths{};
    };
    struct ColumnTimingState {
        bool active = false;
        std::int64_t startTick = 0;
        std::int64_t lengthTicks = 0;
        int offsetAmount = 0;
        int offsetDirection = 0;
        OffsetMode offsetMode = OffsetMode::CellFraction;
    };
    struct TrackPatternState {
        std::array<NoteEventState, maxNotesPerTrack> notes{};
        std::array<SubdivisionNodeState, maxSubdivisionNodesPerTrack> subdivisions{};
        std::array<ColumnTimingState, maxColumnTimingsPerTrack> columnTimings{};
    };
    using PatternState = std::array<TrackPatternState, sequencerTrackCount>;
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
    NoteEventState getNoteEvent(int track, int eventIndex) const;
    int addNoteEvent(int track, const NoteEventState& note);
    void setNoteEvent(int track, int eventIndex, const NoteEventState& note);
    void removeNoteEvent(int track, int eventIndex);
    SubdivisionNodeState getSubdivisionNode(int track, int nodeIndex) const;
    void setSubdivisionNode(int track, int nodeIndex, const SubdivisionNodeState& node);
    void setSubdivisionForCell(int track, std::int64_t startTick, std::int64_t lengthTicks, int count);
    bool canAdjustSubdivisionCellWidth(
        int track, std::int64_t startTick, std::int64_t lengthTicks,
        int widthDirection, int amount, bool takeFromNext
    ) const;
    bool adjustSubdivisionCellWidth(
        int track, std::int64_t startTick, std::int64_t lengthTicks,
        int widthDirection, int amount, bool takeFromNext,
        std::int64_t& newStartTick, std::int64_t& newLengthTicks,
        juce::String& errorMessage
    );
    ColumnTimingState getColumnTiming(int track, int timingIndex) const;
    ColumnTimingState getColumnTimingForCell(
        int track,
        std::int64_t startTick,
        std::int64_t lengthTicks
    ) const;
    ColumnTimingState getColumnTimingAtTick(int track, std::int64_t tick) const;
    void setColumnTiming(int track, int timingIndex, const ColumnTimingState& timing);
    void setColumnTimingForCell(
        int track,
        std::int64_t startTick,
        std::int64_t lengthTicks,
        OffsetMode mode,
        int amount,
        int direction
    );
    void getTrackPatternState(int track, TrackPatternState& state) const;
    std::int64_t getCurrentSequenceTickInBar() const;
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
    bool findSubdivisionWidthAdjustment(
        int track, std::int64_t startTick, std::int64_t lengthTicks,
        int widthDirection, int amount, bool takeFromNext,
        int& nodeIndex, int& selectedChild, int& donorChild,
        std::int64_t& delta, juce::String& errorMessage
    ) const;
    void rescalePatternRegion(
        int track, std::int64_t oldStartTick, std::int64_t oldLengthTicks,
        std::int64_t newStartTick, std::int64_t newLengthTicks
    );

    juce::AudioProcessorValueTreeState parameters;
    mutable juce::CriticalSection engineLock;
    std::unique_ptr<SynthEngine> engine;
    juce::String soundFontPath;
    std::atomic<int> sampleRate{44100};
    int selectedPreset = 0;
    std::vector<float> monoScratch;
    struct AtomicNoteEvent {
        std::atomic<bool> active{false};
        std::atomic<int> row{0};
        std::atomic<std::int64_t> startTick{0};
        std::atomic<std::int64_t> durationTicks{0};
        std::atomic<std::int64_t> anchorCellTicks{0};
        std::atomic<int> offsetAmount{0};
        std::atomic<int> offsetDirection{0};
        std::atomic<int> playChancePercent{100};
        std::atomic<int> offsetMode{0};
    };
    struct AtomicSubdivisionNode {
        std::atomic<bool> active{false};
        std::atomic<std::int64_t> startTick{0};
        std::atomic<std::int64_t> lengthTicks{0};
        std::atomic<int> count{0};
        std::array<std::atomic<std::int64_t>, maxSubdivisionChildren> childLengths;

        AtomicSubdivisionNode() {
            for (auto& childLength : childLengths)
                childLength.store(0, std::memory_order_relaxed);
        }
    };
    struct AtomicColumnTiming {
        std::atomic<bool> active{false};
        std::atomic<std::int64_t> startTick{0};
        std::atomic<std::int64_t> lengthTicks{0};
        std::atomic<int> offsetAmount{0};
        std::atomic<int> offsetDirection{0};
        std::atomic<int> offsetMode{0};
    };
    std::array<AtomicNoteEvent, sequencerTrackCount * maxNotesPerTrack> sequencerNotes;
    std::array<AtomicSubdivisionNode, sequencerTrackCount * maxSubdivisionNodesPerTrack> subdivisionNodes;
    std::array<AtomicColumnTiming, sequencerTrackCount * maxColumnTimingsPerTrack> columnTimings;
    std::array<std::atomic<bool>, sequencerTrackCount * arrangementBarCount> arrangementClips;
    std::atomic<bool> sequencerPlaying{false};
    std::atomic<bool> sequencerResetRequested{false};
    std::atomic<int> sequencerTempo{120};
    std::atomic<int> sequencerOctave{3};
    std::atomic<int> currentSequencerStep{-1};
    std::atomic<int> currentArrangementBar{-1};
    std::atomic<std::int64_t> currentSequenceTickInBar{-1};
    double sequencerPpq = 0.0;
    double lastHostPpq = 0.0;
    std::uint64_t chanceCycleCounter = 0;
    bool sequencerWasPlaying = false;
    bool sequencerWasHostSynced = false;
    std::array<int, sequencerTrackCount * maxNotesPerTrack> sequencerActiveNotes{};
    std::array<double, sequencerTrackCount * maxNotesPerTrack> sequencerNoteOffPpq{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PaganAudioProcessor)
};
