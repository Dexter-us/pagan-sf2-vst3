// SPDX-License-Identifier: AGPL-3.0-only
#include "SequencerGridComponent.h"

namespace {
constexpr int noteLabelWidth = 46;
constexpr int stepHeaderHeight = 22;

const juce::Colour mutedText{0xff858e9c};
const juce::Colour gridLine{0xff29313d};
const juce::Colour inactiveCell{0xff222a35};
const juce::Colour activeCell{0xff55d6b0};
const juce::Colour playheadCell{0xfff4ba58};
}

SequencerGridComponent::SequencerGridComponent(PaganAudioProcessor& audioProcessor)
    : processor(audioProcessor) {
    setWantsKeyboardFocus(false);
}

void SequencerGridComponent::paint(juce::Graphics& graphics) {
    const auto bounds = getLocalBounds();
    graphics.setColour(juce::Colour(0xff131923));
    graphics.fillRoundedRectangle(bounds.toFloat(), 10.0f);

    const auto grid = getGridArea();
    const int cellWidth = grid.getWidth() / PaganAudioProcessor::sequencerStepCount;
    const int rowHeight = grid.getHeight() / PaganAudioProcessor::sequencerPitchRowCount;
    const int currentStep = processor.getCurrentSequencerStep();

    graphics.setFont(juce::Font(juce::FontOptions(11.0f)));
    for (int step = 0; step < PaganAudioProcessor::sequencerStepCount; ++step) {
        const int x = grid.getX() + step * cellWidth;
        const auto header = juce::Rectangle<int>(x, 0, cellWidth, stepHeaderHeight);
        graphics.setColour(step % 4 == 0 ? juce::Colour(0xffc1c9d4) : mutedText);
        graphics.drawFittedText(
            juce::String(step + 1),
            header,
            juce::Justification::centred,
            1
        );

        if (step % 4 == 0) {
            graphics.setColour(juce::Colour(0xff202833));
            graphics.fillRect(x, stepHeaderHeight, 1, grid.getBottom() - stepHeaderHeight);
        }
    }

    for (int row = 0; row < PaganAudioProcessor::sequencerPitchRowCount; ++row) {
        const int y = grid.getY() + row * rowHeight;
        const auto rowBounds = juce::Rectangle<int>(0, y, noteLabelWidth - 4, rowHeight);
        graphics.setColour(juce::Colour(0xffb8c0cc));
        graphics.drawFittedText(
            getNoteNameForRow(row),
            rowBounds,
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
            const bool isActive = processor.isSequencerStepActive(row, step);
            const auto inactive = (step / 4) % 2 == 0
                ? inactiveCell
                : inactiveCell.brighter(0.12f);

            graphics.setColour(isActive ? activeCell : inactive);
            graphics.fillRoundedRectangle(cell.toFloat(), 4.0f);
            if (isActive) {
                graphics.setColour(juce::Colour(0x8855d6b0));
                graphics.fillRoundedRectangle(cell.toFloat().reduced(3.0f), 2.0f);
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

    processor.setSequencerStepActive(
        row,
        step,
        !processor.isSequencerStepActive(row, step)
    );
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
