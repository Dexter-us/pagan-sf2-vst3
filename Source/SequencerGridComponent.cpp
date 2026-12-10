// SPDX-License-Identifier: AGPL-3.0-only
#include "SequencerGridComponent.h"

#include <utility>

namespace {
constexpr int noteLabelWidth = 46;
constexpr int stepHeaderHeight = 22;

const juce::Colour mutedText{0xffa5a5a5};
const juce::Colour gridLine{0xff565656};
const juce::Colour inactiveCell{0xff202020};
const juce::Colour activeCell{0xff795bd2};
const juce::Colour playheadCell{0xff58a2d8};
}

SequencerGridComponent::SequencerGridComponent(PaganAudioProcessor& audioProcessor)
    : processor(audioProcessor) {
    setWantsKeyboardFocus(false);
}

void SequencerGridComponent::paint(juce::Graphics& graphics) {
    const auto bounds = getLocalBounds();
    graphics.setColour(juce::Colour(0xff262626));
    graphics.fillRoundedRectangle(bounds.toFloat(), 10.0f);

    const auto grid = getGridArea();
    const int cellWidth = grid.getWidth() / PaganAudioProcessor::sequencerStepCount;
    const int rowHeight = grid.getHeight() / PaganAudioProcessor::sequencerPitchRowCount;
    const int currentStep = processor.getCurrentSequencerStep();

    graphics.setFont(juce::Font(juce::FontOptions(11.0f)));
    for (int step = 0; step < PaganAudioProcessor::sequencerStepCount; ++step) {
        const int x = grid.getX() + step * cellWidth;
        const auto header = juce::Rectangle<int>(x, 0, cellWidth, stepHeaderHeight);
        graphics.setColour(step % 4 == 0 ? juce::Colour(0xffeeeeee) : mutedText);
        graphics.drawFittedText(
            juce::String(step + 1),
            header,
            juce::Justification::centred,
            1
        );

        if (step % 4 == 0) {
            graphics.setColour(juce::Colour(0xff080808));
            graphics.fillRect(x, stepHeaderHeight, 1, grid.getBottom() - stepHeaderHeight);
        }
    }

    for (int row = 0; row < PaganAudioProcessor::sequencerPitchRowCount; ++row) {
        const int y = grid.getY() + row * rowHeight;
        const auto rowBounds = juce::Rectangle<int>(0, y, noteLabelWidth - 4, rowHeight);
        const int midiNote = (processor.getSequencerOctave() + 1) * 12 +
            (PaganAudioProcessor::sequencerPitchRowCount - 1 - row);
        const int pitchClass = midiNote % 12;
        const bool blackKey = pitchClass == 1 || pitchClass == 3 || pitchClass == 6 ||
            pitchClass == 8 || pitchClass == 10;
        graphics.setColour(blackKey ? juce::Colour(0xff111111) : juce::Colour(0xffc9c9c9));
        graphics.fillRect(rowBounds);
        graphics.setColour(blackKey ? juce::Colour(0xfff1f1f1) : juce::Colour(0xff111111));
        graphics.setFont(juce::Font(juce::FontOptions(10.0f)));
        graphics.drawFittedText(
            getNoteNameForRow(row),
            rowBounds.reduced(2, 0),
            juce::Justification::centredRight,
            1
        );

        if (row < PaganAudioProcessor::sequencerPitchRowCount - 1) {
            graphics.setColour(gridLine);
            graphics.fillRect(grid.getX(), y + rowHeight - 1, grid.getWidth(), 1);
        }

        for (int step = 0; step < PaganAudioProcessor::sequencerStepCount; ++step) {
            const int x = grid.getX() + step * cellWidth;
            const auto cell = juce::Rectangle<int>(x, y, cellWidth, rowHeight).reduced(3);
            const auto inactive = (step / 4) % 2 == 0
                ? inactiveCell
                : juce::Colour(0xff292929);

            graphics.setColour(inactive);
            graphics.fillRoundedRectangle(cell.toFloat(), 4.0f);
        }

        for (int step = 0; step < PaganAudioProcessor::sequencerStepCount; ++step) {
            const int noteLength = processor.getSequencerNoteLength(selectedTrack, row, step);
            if (noteLength <= 0)
                continue;

            const int x = grid.getX() + step * cellWidth;
            auto note = juce::Rectangle<int>(
                x,
                y,
                cellWidth * noteLength,
                rowHeight
            ).reduced(3);
            graphics.setColour(activeCell);
            graphics.fillRoundedRectangle(note.toFloat(), 3.0f);
            graphics.setColour(juce::Colour(0xff6045b2));
            graphics.fillRect(note.getRight() - 5, note.getY() + 2, 2, note.getHeight() - 4);
            if (noteLength > 1) {
                graphics.setColour(juce::Colour(0xffece7ff));
                graphics.drawFittedText(
                    juce::String(noteLength) + " step",
                    note.reduced(5, 0),
                    juce::Justification::centredLeft,
                    1
                );
            }
        }
    }

    if (currentStep >= 0 && currentStep < PaganAudioProcessor::sequencerStepCount) {
        const int x = grid.getX() + currentStep * cellWidth;
        graphics.setColour(playheadCell.withAlpha(0.9f));
        graphics.drawRect(x + 1, grid.getY() + 1, cellWidth - 2, grid.getHeight() - 2, 2);
    }
}

void SequencerGridComponent::mouseDown(const juce::MouseEvent& event) {
    const auto grid = getGridArea();
    const auto position = event.getPosition();
    if (!grid.contains(position))
        return;

    const int cellWidth = grid.getWidth() / PaganAudioProcessor::sequencerStepCount;
    const int rowHeight = grid.getHeight() / PaganAudioProcessor::sequencerPitchRowCount;
    if (cellWidth <= 0 || rowHeight <= 0)
        return;

    const int step = (position.x - grid.getX()) / cellWidth;
    const int row = (position.y - grid.getY()) / rowHeight;
    if (step < 0 || step >= PaganAudioProcessor::sequencerStepCount ||
        row < 0 || row >= PaganAudioProcessor::sequencerPitchRowCount)
        return;

    int noteStart = -1;
    int noteLength = 0;
    for (int start = 0; start <= step; ++start) {
        const int length = processor.getSequencerNoteLength(selectedTrack, row, start);
        if (length > 0 && step < start + length) {
            noteStart = start;
            noteLength = length;
        }
    }

    if (event.mods.isRightButtonDown()) {
        if (noteStart >= 0) {
            if (beforeEditCallback)
                beforeEditCallback();
            processor.setSequencerNoteLength(selectedTrack, row, noteStart, 0);
        }
        repaint();
        return;
    }

    if (noteStart >= 0) {
        const int noteEndX = grid.getX() + (noteStart + noteLength) * cellWidth - 3;
        if (position.x >= noteEndX - 9) {
            if (beforeEditCallback)
                beforeEditCallback();
            editingRow = row;
            editingStartStep = noteStart;
            resizingNote = true;
        } else {
            if (beforeEditCallback)
                beforeEditCallback();
            processor.setSequencerNoteLength(selectedTrack, row, noteStart, 0);
        }
    } else {
        if (beforeEditCallback)
            beforeEditCallback();
        processor.setSequencerNoteLength(selectedTrack, row, step, 1);
        editingRow = row;
        editingStartStep = step;
        resizingNote = true;
    }
    repaint();
}

void SequencerGridComponent::mouseDrag(const juce::MouseEvent& event) {
    if (!resizingNote || editingRow < 0 || editingStartStep < 0)
        return;

    const auto grid = getGridArea();
    const int cellWidth = grid.getWidth() / PaganAudioProcessor::sequencerStepCount;
    if (cellWidth <= 0)
        return;

    const int targetStep = juce::jlimit(
        editingStartStep,
        PaganAudioProcessor::sequencerStepCount - 1,
        (event.x - grid.getX()) / cellWidth
    );
    processor.setSequencerNoteLength(
        selectedTrack,
        editingRow,
        editingStartStep,
        targetStep - editingStartStep + 1
    );
    repaint();
}

void SequencerGridComponent::mouseUp(const juce::MouseEvent&) {
    resizingNote = false;
    editingRow = -1;
    editingStartStep = -1;
}

void SequencerGridComponent::setBeforeEditCallback(BeforeEditCallback callback) {
    beforeEditCallback = std::move(callback);
}

void SequencerGridComponent::setSelectedTrack(int track) {
    selectedTrack = juce::jlimit(0, PaganAudioProcessor::sequencerTrackCount - 1, track);
    repaint();
}

juce::Rectangle<int> SequencerGridComponent::getGridArea() const {
    return getLocalBounds().withTrimmedLeft(noteLabelWidth).withTrimmedTop(stepHeaderHeight);
}

juce::String SequencerGridComponent::getNoteNameForRow(int row) const {
    static const char* noteNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int midiNote = (processor.getSequencerOctave() + 1) * 12 +
        (PaganAudioProcessor::sequencerPitchRowCount - 1 - row);
    const int noteIndex = midiNote % 12;
    const int octave = midiNote / 12 - 1;
    return juce::String(noteNames[noteIndex]) + juce::String(octave);
}
