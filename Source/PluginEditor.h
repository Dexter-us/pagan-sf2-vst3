// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "ArrangementTimelineComponent.h"
#include "SequencerGridComponent.h"

#include <vector>

class PaganAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                        private juce::Timer,
                                        private juce::ChangeListener {
public:
    explicit PaganAudioProcessorEditor(PaganAudioProcessor&);
    ~PaganAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void chooseSoundFont();
    void chooseWavSample();
    void chooseScalaScale();
    void chooseScalaKeyboardMap();
    void showWavMappingDialog(const juce::File& file, int zoneIndex);
    void editSelectedWavMapping();
    void refreshSourceControls();
    void refreshTuningControls();
    void refreshWavMappings();
    void updateMidiOutputButton();
    void refreshPresets();
    void updatePlaybackControls();
    void recordUndoSnapshot();
    void restoreSnapshot(const PaganAudioProcessor::PatternState& pattern,
                         const PaganAudioProcessor::ArrangementState& arrangement);
    void updateHistoryButtons();
    void selectTrack(int track);
    void applyOffsetControls();
    void updateOffsetControls(const PaganAudioProcessor::NoteEventState& note, bool selected);
    void showOffsetControls(PaganAudioProcessor::OffsetMode mode, int amount, int direction);
    void timerCallback() override;
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;

    struct SequenceSnapshot {
        PaganAudioProcessor::PatternState pattern{};
        PaganAudioProcessor::ArrangementState arrangement{};
    };

    PaganAudioProcessor& processor;
    ArrangementTimelineComponent arrangementTimeline;
    SequencerGridComponent stepGrid;
    juce::TextButton loadButton{"LOAD SOUNDFONT"};
    juce::TextButton loadScaleButton{"LOAD SCL"};
    juce::TextButton loadKeyboardMapButton{"LOAD KBM"};
    juce::TextButton clearTuningButton{"RESET 12-TET"};
    juce::TextButton playButton{"PLAY"};
    juce::Label playHintLabel;
    juce::TextButton midiOutputButton{"MIDI OUT OFF"};
    juce::TextButton undoButton{"UNDO"};
    juce::TextButton redoButton{"REDO"};
    juce::TextButton editWavMappingButton{"EDIT RANGE"};
    juce::TextButton removeWavMappingButton{"REMOVE"};
    juce::ComboBox sourceSelector;
    juce::ComboBox presetSelector;
    juce::ComboBox wavPlaybackSelector;
    juce::ComboBox wavMappingSelector;
    juce::Label manufacturerLabel;
    juce::Label titleSeparatorLabel;
    juce::Label titleLabel;
    juce::Label tuningLabel;
    juce::Label tuningStatusLabel;
    juce::Label wavPlaybackLabel;
    juce::Label wavRootKeyLabel;
    juce::Label arrangementLabel;
    juce::Label pianoRollLabel;
    juce::Label locationLabel;
    juce::Label subdivisionLabel;
    juce::Label offsetLabel;
    juce::Label offsetAmountLabel;
    juce::Label pathLabel;
    juce::Label statusLabel;
    juce::Label presetLabel;
    juce::Label tempoLabel;
    juce::Slider gainSlider;
    juce::Label gainLabel;
    juce::Slider tempoSlider;
    juce::Slider offsetAmountSlider;
    juce::Slider wavRootKeySlider;
    juce::ComboBox subdivisionSelector;
    juce::ComboBox offsetModeSelector;
    juce::ComboBox offsetDirectionSelector;
    juce::ComboBox offsetTargetSelector;
    juce::TextButton splitCellButton{"SPLIT CELL"};
    juce::TextButton resetCellButton{"RESET"};
    juce::TextButton deleteNoteButton{"ERASE NOTE"};
    juce::AudioProcessorValueTreeState::SliderAttachment gainAttachment;
    std::unique_ptr<juce::FileChooser> chooser;
    std::array<juce::Component, PaganAudioProcessor::sequencerTrackCount> noteTrackTabContent;
    juce::TabbedComponent noteTrackTabs{juce::TabbedButtonBar::TabsAtTop};
    juce::Component notesTabContent;
    juce::Component arrangementTabContent;
    juce::TabbedComponent workspaceTabs{juce::TabbedButtonBar::TabsAtTop};
    int selectedTrack = 0;
    int selectedWavMappingIndex = 0;
    bool changingOffsetControls = false;
    std::vector<SequenceSnapshot> undoHistory;
    std::vector<SequenceSnapshot> redoHistory;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PaganAudioProcessorEditor)
};
