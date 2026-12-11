// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "PluginProcessor.h"

#include <functional>
#include <vector>

class SequencerGridComponent final : public juce::Component {
public:
    using BeforeEditCallback = std::function<void()>;
    using NoteSelectionCallback = std::function<void(const PaganAudioProcessor::NoteEventState&, bool)>;

    explicit SequencerGridComponent(PaganAudioProcessor& audioProcessor);

    void paint(juce::Graphics& graphics) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;

    void setSelectedTrack(int track);
    void setBeforeEditCallback(BeforeEditCallback callback);
    void setNoteSelectionCallback(NoteSelectionCallback callback);
    void setDefaultOffset(PaganAudioProcessor::OffsetMode mode, int amount, int direction);
    void getDefaultOffset(PaganAudioProcessor::OffsetMode& mode, int& amount, int& direction) const;
    void setSelectedNoteOffset(PaganAudioProcessor::OffsetMode mode, int amount, int direction);
    void setSelectedNotePlayChance(int chancePercent);
    void setColumnEditMode(bool enabled);
    bool getSelectedNoteEvent(PaganAudioProcessor::NoteEventState& note) const;
    PaganAudioProcessor::ColumnTimingState getSelectedColumnTiming() const;
    juce::String getSelectionDescription() const;
    void setSelectedColumnOffset(PaganAudioProcessor::OffsetMode mode, int amount, int direction);
    void splitSelectedCell(int count);
    void resetSelectedCell();
    void deleteSelectedNote();
    void refreshSelection();

private:
    struct GridCell {
        std::int64_t startTick = 0;
        std::int64_t lengthTicks = 0;
        int depth = 0;
    };

    juce::Rectangle<int> getGridArea() const;
    std::vector<GridCell> getGridCells() const;
    void appendGridCells(std::vector<GridCell>& cells,
                         std::int64_t startTick,
                         std::int64_t lengthTicks,
                         int depth) const;
    void updateCellAnchorsForNotes();
    PaganAudioProcessor::SubdivisionNodeState findSubdivisionNode(
        std::int64_t startTick,
        std::int64_t lengthTicks
    ) const;
    void openCellCommandEditor(int noteIndex);
    void applyCellCommand(int commandId, int amount, int noteIndex);
    std::int64_t positionToTick(int x) const;
    int getNoteNameMidi(int row) const;
    juce::String getNoteNameForRow(int row) const;
    void selectNote(int eventIndex);

    PaganAudioProcessor& processor;
    int selectedTrack = 0;
    int selectedNoteIndex = -1;
    std::int64_t selectedCellStartTick = 0;
    std::int64_t selectedCellLengthTicks = PaganAudioProcessor::ticksPerBeat;
    int selectedCellDepth = 0;
    int defaultOffsetAmount = 0;
    int defaultOffsetDirection = 0;
    PaganAudioProcessor::OffsetMode defaultOffsetMode =
        PaganAudioProcessor::OffsetMode::CellFraction;
    bool selectedCellIsBeat = true;
    bool columnEditMode = false;
    bool resizingNote = false;
    int resizingNoteIndex = -1;
    BeforeEditCallback beforeEditCallback;
    NoteSelectionCallback noteSelectionCallback;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SequencerGridComponent)
};
