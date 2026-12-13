// SPDX-License-Identifier: AGPL-3.0-only
#include "SequencerGridComponent.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {
constexpr int noteLabelWidth = 50;
constexpr int beatHeaderHeight = 18;
constexpr int cellNumberRowHeight = 17;
constexpr int stepHeaderHeight = beatHeaderHeight + cellNumberRowHeight + 18;
constexpr int pitchScrollBarWidth = 16;
constexpr int preferredPitchRowHeight = 16;
constexpr int noteResizeHandleWidth = 12;
constexpr size_t maximumVisibleCells = 256;

const juce::Colour mutedText{0xffa5a5a5};
const juce::Colour gridLine{0xff565656};
const juce::Colour inactiveCell{0xff202020};
const juce::Colour activeCell{0xff795bd2};
const juce::Colour selectedCell{0xff58a2d8};
const juce::Colour playheadCell{0xffe2b442};
}

SequencerGridComponent::SequencerGridComponent(PaganAudioProcessor& audioProcessor)
    : processor(audioProcessor) {
    setWantsKeyboardFocus(false);
    pitchScrollBar.setColour(
        juce::ScrollBar::thumbColourId,
        juce::Colour(0xff777777)
    );
    pitchScrollBar.setColour(
        juce::ScrollBar::trackColourId,
        juce::Colour(0xff303030)
    );
    pitchScrollBar.setColour(
        juce::ScrollBar::backgroundColourId,
        juce::Colour(0xff202020)
    );
    addAndMakeVisible(pitchScrollBar);
    pitchScrollBar.addListener(this);
    updatePitchScrollBar();
}

void SequencerGridComponent::scrollBarMoved(
    juce::ScrollBar* scrollBar,
    double rangeStart
) {
    if (scrollBar != &pitchScrollBar)
        return;

    const int maximumStart = PaganAudioProcessor::sequencerPitchRowCount -
        getVisiblePitchRowCount();
    firstVisiblePitchRow = juce::jlimit(
        0,
        std::max(0, maximumStart),
        juce::roundToInt(rangeStart)
    );
    pitchScrollBar.setCurrentRange(
        firstVisiblePitchRow,
        getVisiblePitchRowCount(),
        juce::dontSendNotification
    );
    repaint();
}

void SequencerGridComponent::resized() {
    pitchScrollBar.setBounds(
        getWidth() - pitchScrollBarWidth,
        stepHeaderHeight,
        pitchScrollBarWidth,
        std::max(0, getHeight() - stepHeaderHeight)
    );
    updatePitchScrollBar();
}

void SequencerGridComponent::paint(juce::Graphics& graphics) {
    graphics.setColour(juce::Colour(0xff262626));
    graphics.fillRoundedRectangle(getLocalBounds().toFloat(), 8.0f);

    const auto grid = getGridArea();
    const int visiblePitchRows = getVisiblePitchRowCount();
    const int firstRow = firstVisiblePitchRow;
    const auto cells = getGridCells();
    const auto currentTick = processor.getCurrentSequenceTickInBar();

    graphics.setColour(juce::Colour(0xff353535));
    graphics.fillRect(0, 0, getWidth(), stepHeaderHeight);
    graphics.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    graphics.setColour(juce::Colour(0xffeeeeee));
    graphics.drawFittedText(
        "BEAT",
        juce::Rectangle<int>(6, 0, noteLabelWidth - 10, beatHeaderHeight),
        juce::Justification::centredLeft,
        1
    );
    graphics.setFont(juce::Font(juce::FontOptions(8.0f).withStyle("Bold")));
    graphics.setColour(juce::Colour(0xffc7c7c7));
    graphics.drawFittedText(
        "CELL",
        juce::Rectangle<int>(6, beatHeaderHeight, noteLabelWidth - 10, cellNumberRowHeight),
        juce::Justification::centredLeft,
        1
    );
    graphics.drawFittedText(
        "TIME",
        juce::Rectangle<int>(
            6,
            beatHeaderHeight + cellNumberRowHeight,
            noteLabelWidth - 10,
            stepHeaderHeight - beatHeaderHeight - cellNumberRowHeight
        ),
        juce::Justification::centredLeft,
        1
    );

    for (int beat = 0; beat < 4; ++beat) {
        const int x0 = patternTickToX(
            static_cast<std::int64_t>(beat) * PaganAudioProcessor::ticksPerBeat
        );
        const int x1 = patternTickToX(
            static_cast<std::int64_t>(beat + 1) * PaganAudioProcessor::ticksPerBeat
        );
        graphics.setColour(beat % 2 == 0 ? juce::Colour(0xffeeeeee) : mutedText);
        graphics.drawFittedText(
            juce::String(beat + 1),
            juce::Rectangle<int>(x0, 0, x1 - x0, beatHeaderHeight),
            juce::Justification::centred,
            1
        );
        if (selectedCellIsBeat &&
            selectedCellStartTick == static_cast<std::int64_t>(beat) * PaganAudioProcessor::ticksPerBeat &&
            selectedCellLengthTicks == PaganAudioProcessor::ticksPerBeat) {
            graphics.setColour(selectedCell);
            graphics.drawRect(x0 + 2, 2, std::max(1, x1 - x0 - 4), beatHeaderHeight - 4, 2);
        }
        graphics.setColour(juce::Colour(0xff111111));
        graphics.fillRect(x0, beatHeaderHeight, 1, stepHeaderHeight - beatHeaderHeight);
    }

    graphics.setFont(juce::Font(juce::FontOptions(8.0f).withStyle("Bold")));
    for (size_t index = 0; index < cells.size(); ++index) {
        const auto& cell = cells[index];
        const int x0 = patternTickToX(cell.startTick);
        const int x1 = patternTickToX(cell.startTick + cell.lengthTicks);
        if (index > 0) {
            graphics.setColour(juce::Colour(0xff505050));
            graphics.drawVerticalLine(x0, beatHeaderHeight, beatHeaderHeight + cellNumberRowHeight);
        }
        graphics.setColour(juce::Colour(0xffe1e1e1));
        graphics.drawFittedText(
            juce::String(index + 1),
            juce::Rectangle<int>(
                x0 + 1,
                beatHeaderHeight,
                std::max(1, x1 - x0 - 2),
                cellNumberRowHeight
            ),
            juce::Justification::centred,
            1
        );
    }

    const int timeRowY = beatHeaderHeight + cellNumberRowHeight;
    for (const auto& cell : cells) {
        const auto timing = processor.getColumnTimingAtTick(selectedTrack, cell.startTick);
        if (!timing.active)
            continue;
        const int x0 = patternTickToX(cell.startTick);
        const int x1 = patternTickToX(cell.startTick + cell.lengthTicks);
        if (x1 - x0 < 18) {
            graphics.setColour(juce::Colour(0xffffd36b));
            graphics.fillRect(x0, timeRowY + 3, std::max(1, x1 - x0), 10);
            continue;
        }
        juce::String timingText = timing.offsetDirection < 0
            ? "<" + juce::String(timing.offsetAmount)
            : ">" + juce::String(timing.offsetAmount);
        if (timing.offsetMode == PaganAudioProcessor::OffsetMode::Milliseconds)
            timingText += "ms";
        graphics.setColour(juce::Colour(0xffffd36b));
        graphics.setFont(juce::Font(juce::FontOptions(9.0f).withStyle("Bold")));
        graphics.drawFittedText(
            timingText,
            juce::Rectangle<int>(
                x0 + 1,
                timeRowY,
                std::max(1, x1 - x0 - 2),
                stepHeaderHeight - timeRowY
            ),
            juce::Justification::centred,
            1
        );
    }

    std::array<PaganAudioProcessor::NoteEventState, PaganAudioProcessor::maxNotesPerTrack>
        noteSnapshot{};
    std::array<int, PaganAudioProcessor::maxNotesPerTrack> noteNumbers{};
    std::vector<int> noteOrder;
    noteOrder.reserve(PaganAudioProcessor::maxNotesPerTrack);
    for (int eventIndex = 0; eventIndex < PaganAudioProcessor::maxNotesPerTrack; ++eventIndex) {
        auto& note = noteSnapshot[static_cast<size_t>(eventIndex)];
        note = processor.getNoteEvent(selectedTrack, eventIndex);
        if (note.active)
            noteOrder.push_back(eventIndex);
    }
    std::sort(noteOrder.begin(), noteOrder.end(), [&noteSnapshot](int left, int right) {
        const auto& leftNote = noteSnapshot[static_cast<size_t>(left)];
        const auto& rightNote = noteSnapshot[static_cast<size_t>(right)];
        if (leftNote.startTick != rightNote.startTick)
            return leftNote.startTick < rightNote.startTick;
        if (leftNote.row != rightNote.row)
            return leftNote.row < rightNote.row;
        return left < right;
    });
    for (size_t index = 0; index < noteOrder.size(); ++index)
        noteNumbers[static_cast<size_t>(noteOrder[index])] = static_cast<int>(index + 1);

    for (int visibleRow = 0; visibleRow < visiblePitchRows; ++visibleRow) {
        const int row = firstRow + visibleRow;
        const int y = grid.getY() + visibleRow * grid.getHeight() / visiblePitchRows;
        const int rowBottom = grid.getY() + (visibleRow + 1) * grid.getHeight() /
            visiblePitchRows;
        const int rowHeight = rowBottom - y;
        const auto key = juce::Rectangle<int>(0, y, noteLabelWidth - 4, rowHeight);
        const int midiNote = getNoteNameMidi(row);
        const int pitchClass = midiNote % 12;
        const bool blackKey = pitchClass == 1 || pitchClass == 3 || pitchClass == 6 ||
            pitchClass == 8 || pitchClass == 10;
        graphics.setColour(blackKey ? juce::Colour(0xff111111) : juce::Colour(0xffc9c9c9));
        graphics.fillRect(key);
        graphics.setColour(blackKey ? juce::Colour(0xfff1f1f1) : juce::Colour(0xff111111));
        graphics.setFont(juce::Font(juce::FontOptions(10.0f)));
        graphics.drawFittedText(
            getNoteNameForRow(row),
            key.reduced(2, 0),
            juce::Justification::centredRight,
            1
        );

        for (size_t index = 0; index < cells.size(); ++index) {
            const auto& cell = cells[index];
            const int x0 = patternTickToX(cell.startTick);
            const int x1 = patternTickToX(cell.startTick + cell.lengthTicks);
            const auto cellBounds = juce::Rectangle<int>(
                x0,
                y,
                std::max(1, x1 - x0),
                rowHeight
            ).reduced(2);
            const bool selected = selectedCellStartTick == cell.startTick &&
                selectedCellLengthTicks == cell.lengthTicks && !selectedCellIsBeat;
            graphics.setColour(selected ? selectedCell
                : (cell.startTick / PaganAudioProcessor::ticksPerBeat) % 2 == 0
                    ? inactiveCell
                    : juce::Colour(0xff292929));
            graphics.fillRoundedRectangle(cellBounds.toFloat(), 3.0f);
        }

        if (visibleRow < visiblePitchRows - 1) {
            graphics.setColour(gridLine);
            graphics.fillRect(grid.getX(), rowBottom - 1, grid.getWidth(), 1);
        }

        for (int eventIndex = 0; eventIndex < PaganAudioProcessor::maxNotesPerTrack; ++eventIndex) {
            const auto note = noteSnapshot[static_cast<size_t>(eventIndex)];
            if (!note.active || note.row != row)
                continue;

            const int x0 = patternTickToX(note.startTick);
            const int x1 = patternTickToX(note.startTick + note.durationTicks);
            auto noteBounds = juce::Rectangle<int>(
                x0 + 2,
                y + 2,
                std::max(5, x1 - x0 - 4),
                std::max(3, rowHeight - 4)
            );
            // Keep the note's lane color when selected; the outline and resize handle
            // mark selection without changing the note body from purple to blue.
            graphics.setColour(activeCell);
            graphics.fillRoundedRectangle(noteBounds.toFloat(), 3.0f);
            if (eventIndex == selectedNoteIndex) {
                graphics.setColour(juce::Colour(0xffe7e7e7));
                graphics.drawRoundedRectangle(noteBounds.toFloat(), 3.0f, 1.0f);
            }

            const auto noteNumberText = "N" +
                juce::String(noteNumbers[static_cast<size_t>(eventIndex)]);
            const int numberBadgeWidth = juce::jmin(
                noteBounds.getWidth() - 2,
                8 + noteNumberText.length() * 5
            );
            const auto numberBadge = juce::Rectangle<int>(
                noteBounds.getX() + 1,
                noteBounds.getY() + 1,
                std::max(1, numberBadgeWidth),
                juce::jmax(1, juce::jmin(9, noteBounds.getHeight() - 2))
            );
            graphics.setColour(juce::Colour(0xdd171717));
            graphics.fillRoundedRectangle(numberBadge.toFloat(), 2.0f);
            graphics.setColour(juce::Colour(0xfff4f4f4));
            graphics.setFont(juce::Font(juce::FontOptions(7.0f).withStyle("Bold")));
            graphics.drawFittedText(
                noteNumberText,
                numberBadge.reduced(1, 0),
                juce::Justification::centred,
                1
            );

            const auto chanceText = juce::String(note.playChancePercent) + "%";
            const int chanceBadgeWidth = juce::jmin(
                noteBounds.getWidth() - 2,
                8 + chanceText.length() * 5
            );
            const int chanceBadgeHeight =
                juce::jmax(1, juce::jmin(10, noteBounds.getHeight() - 2));
            const bool chanceFitsBesideNumber =
                noteBounds.getWidth() >= numberBadgeWidth + chanceBadgeWidth + 5;
            const int chanceBadgeX = chanceFitsBesideNumber
                ? noteBounds.getRight() - chanceBadgeWidth - 1
                : noteBounds.getCentreX() - chanceBadgeWidth / 2;
            const int chanceBadgeY = chanceFitsBesideNumber
                ? noteBounds.getY() + 1
                : juce::jmax(
                    noteBounds.getY() + 1,
                    noteBounds.getBottom() - chanceBadgeHeight - 1
                );
            const auto chanceBadge = juce::Rectangle<int>(
                chanceBadgeX,
                chanceBadgeY,
                std::max(1, chanceBadgeWidth),
                chanceBadgeHeight
            );
            graphics.setColour(note.playChancePercent < 100
                ? juce::Colour(0xffffc857)
                : juce::Colour(0xffe0e0e0));
            graphics.fillRoundedRectangle(chanceBadge.toFloat(), 2.0f);
            graphics.setColour(juce::Colour(0xff171717));
            graphics.setFont(juce::Font(juce::FontOptions(8.0f).withStyle("Bold")));
            graphics.drawFittedText(
                chanceText,
                chanceBadge.reduced(1, 0),
                juce::Justification::centred,
                1
            );

            auto noteTextBounds = noteBounds.reduced(3, 0);
            noteTextBounds.removeFromLeft(numberBadgeWidth + 2);
            if (chanceFitsBesideNumber)
                noteTextBounds.removeFromRight(chanceBadgeWidth + 2);
            if (note.offsetAmount > 0 && note.offsetDirection != 0 &&
                chanceFitsBesideNumber && noteTextBounds.getWidth() > 16) {
                juce::String offsetText = note.offsetDirection < 0
                    ? "<" + juce::String(note.offsetAmount)
                    : ">" + juce::String(note.offsetAmount);
                if (note.offsetMode == PaganAudioProcessor::OffsetMode::Milliseconds)
                    offsetText += "ms";
                graphics.setColour(juce::Colour(0xff171717));
                graphics.setFont(juce::Font(juce::FontOptions(9.0f).withStyle("Bold")));
                graphics.drawFittedText(
                    offsetText,
                    noteTextBounds,
                    juce::Justification::centredLeft,
                    1
                );
            }

            const int handleWidth = juce::jmin(
                noteResizeHandleWidth,
                juce::jmax(3, noteBounds.getWidth() / 3)
            );
            const auto handle = juce::Rectangle<int>(
                noteBounds.getRight() - handleWidth,
                noteBounds.getY() + 2,
                handleWidth,
                noteBounds.getHeight() - 4
            );
            graphics.setColour(eventIndex == selectedNoteIndex
                ? juce::Colour(0xfff1f1f1)
                : juce::Colour(0xffd2c4ff));
            graphics.fillRoundedRectangle(handle.toFloat(), 2.0f);
            graphics.setColour(eventIndex == selectedNoteIndex
                ? juce::Colour(0xff555555)
                : juce::Colour(0xff6045b2));
            graphics.fillRect(handle.getCentreX(), handle.getY() + 2, 1, handle.getHeight() - 4);
        }
    }

    if (currentTick >= 0) {
        const int playheadX = timeTickToX(currentTick);
        graphics.setColour(playheadCell.withAlpha(0.8f));
        graphics.drawVerticalLine(
            playheadX,
            static_cast<float>(grid.getY()),
            static_cast<float>(grid.getBottom())
        );
    }
}

void SequencerGridComponent::mouseMove(const juce::MouseEvent& event) {
    const auto position = event.getPosition();
    const auto grid = getGridArea();
    if (position.x >= grid.getX() && position.y >= 0 &&
        position.y < beatHeaderHeight) {
        for (int beat = 0; beat < 4; ++beat) {
            const int boundaryX = patternTickToX(
                static_cast<std::int64_t>(beat + 1) * PaganAudioProcessor::ticksPerBeat
            );
            if (std::abs(position.x - boundaryX) <= 5) {
                setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
                return;
            }
        }
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }
    if (position.x >= grid.getX() && position.y >= beatHeaderHeight &&
        position.y < beatHeaderHeight + cellNumberRowHeight) {
        const auto cells = getGridCells();
        for (size_t index = 0; index + 1 < cells.size(); ++index) {
            const auto& leftCell = cells[index];
            const int boundaryX = patternTickToX(leftCell.startTick + leftCell.lengthTicks);
            if (std::abs(position.x - boundaryX) > 5)
                continue;
            const bool canGrow = processor.canAdjustSubdivisionCellWidth(
                selectedTrack, leftCell.startTick, leftCell.lengthTicks, 1, 1, true
            );
            const bool canShrink = processor.canAdjustSubdivisionCellWidth(
                selectedTrack, leftCell.startTick, leftCell.lengthTicks, -1, 1, true
            );
            if (std::abs(position.x - boundaryX) <= 5 && (canGrow || canShrink)) {
                setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
                return;
            }
        }
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }
    if (!grid.contains(position)) {
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }

    const int row = getPitchRowAtY(position.y);
    if (row < 0) {
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }
    const auto tick = positionToTick(position.x);
    for (int index = 0; index < PaganAudioProcessor::maxNotesPerTrack; ++index) {
        const auto note = processor.getNoteEvent(selectedTrack, index);
        if (!note.active || note.row != row ||
            tick < note.startTick || tick >= note.startTick + note.durationTicks)
            continue;

        const int endX = patternTickToX(note.startTick + note.durationTicks);
        const int startX = patternTickToX(note.startTick);
        const int noteWidth = std::max(5, endX - startX - 4);
        const int handleWidth = juce::jmin(
            noteResizeHandleWidth,
            juce::jmax(3, noteWidth / 3)
        );
        if (position.x >= endX - handleWidth) {
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            return;
        }
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }
    setMouseCursor(juce::MouseCursor::NormalCursor);
}

void SequencerGridComponent::mouseDown(const juce::MouseEvent& event) {
    resizingNote = false;
    resizingNoteIndex = -1;
    movingNote = false;
    noteMoveStarted = false;
    movingNoteIndex = -1;
    resizingBeatBoundary = false;
    resizingBeatIndex = -1;
    resizingCellBoundary = false;

    const auto position = event.getPosition();
    const auto grid = getGridArea();
    if (position.y >= 0 && position.y < beatHeaderHeight &&
        position.x >= grid.getX()) {
        for (int beat = 0; beat < 4; ++beat) {
            const int boundaryX = patternTickToX(
                static_cast<std::int64_t>(beat + 1) * PaganAudioProcessor::ticksPerBeat
            );
            if (std::abs(position.x - boundaryX) > 5)
                continue;
            if (beforeEditCallback)
                beforeEditCallback();
            resizingBeatBoundary = true;
            resizingBeatIndex = beat;
            beatResizeStartX = boundaryX;
            beatResizeGrabOffset = position.x - boundaryX;
            beatResizeOriginalDurations = processor.getBeatDurations();
            beatResizeOriginalDuration =
                beatResizeOriginalDurations[static_cast<size_t>(beat)];
            beatResizeOriginalBarDuration = processor.getBarDurationTicks();
            selectedCellStartTick = static_cast<std::int64_t>(beat) *
                PaganAudioProcessor::ticksPerBeat;
            selectedCellLengthTicks = PaganAudioProcessor::ticksPerBeat;
            selectedCellDepth = 0;
            selectedCellIsBeat = true;
            selectNote(-1);
            repaint();
            return;
        }

        const auto tick = positionToTick(position.x);
        const int beat = juce::jlimit(
            0,
            3,
            static_cast<int>(tick / PaganAudioProcessor::ticksPerBeat)
        );
        selectedCellStartTick = static_cast<std::int64_t>(beat) *
            PaganAudioProcessor::ticksPerBeat;
        selectedCellLengthTicks = PaganAudioProcessor::ticksPerBeat;
        selectedCellDepth = 0;
        selectedCellIsBeat = true;
        selectNote(-1);
        repaint();
        return;
    }
    if (position.y >= beatHeaderHeight &&
        position.y < beatHeaderHeight + cellNumberRowHeight &&
        position.x >= grid.getX()) {
        const auto cells = getGridCells();
        for (size_t index = 0; index + 1 < cells.size(); ++index) {
            const auto& leftCell = cells[index];
            const int boundaryX = patternTickToX(leftCell.startTick + leftCell.lengthTicks);
            if (std::abs(position.x - boundaryX) > 5)
                continue;
            const bool canResize =
                processor.canAdjustSubdivisionCellWidth(
                    selectedTrack, leftCell.startTick, leftCell.lengthTicks, 1, 1, true
                ) ||
                processor.canAdjustSubdivisionCellWidth(
                    selectedTrack, leftCell.startTick, leftCell.lengthTicks, -1, 1, true
                );
            if (!canResize)
                continue;
            if (beforeEditCallback)
                beforeEditCallback();
            resizingCellBoundary = true;
            cellResizeStartTick = leftCell.startTick;
            cellResizeLengthTicks = leftCell.lengthTicks;
            selectedCellStartTick = leftCell.startTick;
            selectedCellLengthTicks = leftCell.lengthTicks;
            selectedCellDepth = leftCell.depth;
            selectedCellIsBeat = false;
            selectNote(-1);
            repaint();
            return;
        }

        const auto tick = positionToTick(position.x);
        const auto selectedCell = std::find_if(
            cells.begin(),
            cells.end(),
            [tick](const GridCell& cell) {
                return tick >= cell.startTick && tick < cell.startTick + cell.lengthTicks;
            }
        );
        if (selectedCell != cells.end()) {
            selectedCellStartTick = selectedCell->startTick;
            selectedCellLengthTicks = selectedCell->lengthTicks;
            selectedCellDepth = selectedCell->depth;
            selectedCellIsBeat = false;
            selectNote(-1);
            repaint();
        }
        return;
    }
    if (position.y >= beatHeaderHeight + cellNumberRowHeight &&
        position.y < stepHeaderHeight && position.x >= grid.getX()) {
        const auto tick = positionToTick(position.x);
        const auto cells = getGridCells();
        const auto selectedCell = std::find_if(
            cells.begin(),
            cells.end(),
            [tick](const GridCell& cell) {
                return tick >= cell.startTick && tick < cell.startTick + cell.lengthTicks;
            }
        );
        if (selectedCell != cells.end()) {
            selectedCellStartTick = selectedCell->startTick;
            selectedCellLengthTicks = selectedCell->lengthTicks;
            selectedCellDepth = selectedCell->depth;
            selectedCellIsBeat = false;
            selectNote(-1);
            repaint();
        }
        return;
    }
    if (!grid.contains(position))
        return;

    const int row = getPitchRowAtY(position.y);
    if (row < 0)
        return;

    const auto cells = getGridCells();
    const auto tick = positionToTick(position.x);
    const GridCell* clickedCell = nullptr;
    for (const auto& cell : cells) {
        if (tick >= cell.startTick && tick < cell.startTick + cell.lengthTicks) {
            clickedCell = &cell;
            break;
        }
    }
    if (clickedCell == nullptr && !cells.empty())
        clickedCell = &cells.back();
    if (clickedCell == nullptr)
        return;

    selectedCellStartTick = clickedCell->startTick;
    selectedCellLengthTicks = clickedCell->lengthTicks;
    selectedCellDepth = clickedCell->depth;
    selectedCellIsBeat = false;

    int hitIndex = -1;
    PaganAudioProcessor::NoteEventState hitNote;
    for (int index = 0; index < PaganAudioProcessor::maxNotesPerTrack; ++index) {
        const auto note = processor.getNoteEvent(selectedTrack, index);
        if (note.active && note.row == row && tick >= note.startTick &&
            tick < note.startTick + note.durationTicks) {
            hitIndex = index;
            hitNote = note;
            break;
        }
    }

    if (event.mods.isRightButtonDown()) {
        selectNote(hitIndex);
        openCellCommandEditor(hitIndex);
        repaint();
        return;
    }

    if (columnEditMode && hitIndex < 0) {
        selectNote(-1);
        repaint();
        return;
    }

    if (hitIndex >= 0) {
        selectNote(hitIndex);
        const int noteEndX = patternTickToX(hitNote.startTick + hitNote.durationTicks);
        const int noteStartX = patternTickToX(hitNote.startTick);
        const int noteWidth = std::max(5, noteEndX - noteStartX - 4);
        const int handleWidth = juce::jmin(
            noteResizeHandleWidth,
            juce::jmax(3, noteWidth / 3)
        );
        if (position.x >= noteEndX - handleWidth) {
            if (beforeEditCallback)
                beforeEditCallback();
            resizingNote = true;
            resizingNoteIndex = hitIndex;
        } else {
            movingNote = true;
            movingNoteIndex = hitIndex;
            noteMoveMouseDownX = position.x;
            noteMoveMouseDownTick = tick;
            noteMoveOriginalStartTick = hitNote.startTick;
        }
        repaint();
        return;
    }

    if (beforeEditCallback)
        beforeEditCallback();
    PaganAudioProcessor::NoteEventState note;
    note.active = true;
    note.row = row;
    note.startTick = clickedCell->startTick;
    note.durationTicks = clickedCell->lengthTicks;
    note.anchorCellTicks = clickedCell->lengthTicks;
    note.offsetAmount = defaultOffsetAmount;
    note.offsetDirection = defaultOffsetDirection;
    note.offsetMode = defaultOffsetMode;
    const int newIndex = processor.addNoteEvent(selectedTrack, note);
    selectNote(newIndex);
    resizingNote = false;
    repaint();
}

void SequencerGridComponent::openCellCommandEditor(int noteIndex) {
    int commandId = 1;
    int amount = 1;
    int chanceAmount = 100;
    int timingAmount = 1;
    if (noteIndex >= 0) {
        const auto note = processor.getNoteEvent(selectedTrack, noteIndex);
        if (note.active) {
            chanceAmount = juce::jlimit(0, 100, note.playChancePercent);
            if (note.offsetAmount > 0 && note.offsetDirection != 0)
                timingAmount = juce::jlimit(1, 9, note.offsetAmount);
        }
        if (note.active && note.playChancePercent < 100) {
            commandId = 7;
            amount = note.playChancePercent;
        } else if (note.active && note.offsetAmount > 0 && note.offsetDirection != 0) {
            commandId = note.offsetDirection < 0 ? 1 : 2;
            amount = juce::jlimit(1, 9, note.offsetAmount);
        }
    } else {
        const auto timing = processor.getColumnTimingForCell(
            selectedTrack,
            selectedCellStartTick,
            selectedCellLengthTicks
        );
        if (timing.active && timing.offsetAmount > 0 && timing.offsetDirection != 0) {
            commandId = timing.offsetDirection < 0 ? 1 : 2;
            amount = juce::jlimit(1, 9, timing.offsetAmount);
        }
    }

    juce::String commandDescription =
        "\nApply one command at a time. Press Enter or click APPLY (ENTER), then reopen "
        "to make another change.\n"
        "<N / >N moves timing; +R / -R changes width and reflows; "
        "+N / -N transfers width to or from the next cell. ";
    if (noteIndex >= 0)
        commandDescription += "Chance % is a separate note setting (0-100). ";
    commandDescription += "Timing and width amounts use tenths, from 1 to 9.";

    auto* alert = new juce::AlertWindow(
        noteIndex >= 0 ? "Edit note" : "Edit cell command",
        getSelectionDescription() + commandDescription,
        juce::AlertWindow::NoIcon,
        this
    );
    juce::StringArray commandOptions;
    commandOptions.add("<  Early");
    commandOptions.add(">  Late");
    commandOptions.add("+R  Grow and reflow");
    commandOptions.add("-R  Shrink and reflow");
    commandOptions.add("+N  Take from next cell");
    commandOptions.add("-N  Give to next cell");
    if (noteIndex >= 0)
        commandOptions.add("Chance %  Set random playback chance");
    alert->addComboBox("command", commandOptions, "Command");
    alert->addTextEditor(
        "amount",
        juce::String(amount),
        noteIndex >= 0 ? "Value (1-9 or chance 0-100)" : "Amount (1-9)"
    );
    if (auto* command = alert->getComboBoxComponent("command")) {
        command->setSelectedId(commandId);
        if (noteIndex >= 0) {
            const int otherCommandAmount = commandId == 7 ? timingAmount : amount;
            command->onChange = [alert, command, chanceAmount, otherCommandAmount] {
                if (auto* valueEditor = alert->getTextEditor("amount")) {
                    const int selectedCommand = command->getSelectedId();
                    valueEditor->setText(
                        juce::String(selectedCommand == 7 ? chanceAmount : otherCommandAmount),
                        juce::dontSendNotification
                    );
                }
            };
        }
    }
    alert->addButton("X", 0);
    alert->addButton("APPLY (ENTER)", 1, juce::KeyPress(juce::KeyPress::returnKey));
    alert->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    alert->setSize(520, 420);

    if (auto* closeButton = alert->getButton("X")) {
        closeButton->setTooltip("Close without applying");
        closeButton->setColour(
            juce::TextButton::buttonColourId,
            juce::Colour(0xff8f3d3d)
        );
        closeButton->setColour(juce::TextButton::textColourOffId, juce::Colours::white);
        closeButton->setBounds(alert->getWidth() - 42, 8, 34, 28);
        closeButton->toFront(false);
    }

    auto* applyButton = alert->getButton("APPLY (ENTER)");
    auto* cancelButton = alert->getButton("Cancel");
    if (applyButton != nullptr && cancelButton != nullptr) {
        constexpr int buttonGap = 16;
        const int buttonRowWidth =
            applyButton->getWidth() + cancelButton->getWidth() + buttonGap;
        const int buttonRowX = (alert->getWidth() - buttonRowWidth) / 2;
        const int buttonRowY = alert->getHeight() - 48;
        applyButton->setTopLeftPosition(buttonRowX, buttonRowY);
        cancelButton->setTopLeftPosition(
            buttonRowX + applyButton->getWidth() + buttonGap,
            buttonRowY
        );
        applyButton->toFront(false);
        cancelButton->toFront(false);
    }

    juce::Component::SafePointer<SequencerGridComponent> safeThis(this);
    alert->enterModalState(
        true,
        juce::ModalCallbackFunction::create(
            [safeThis, alert, noteIndex](int result) {
                if (result == 1 && safeThis != nullptr) {
                    const auto* command = alert->getComboBoxComponent("command");
                    const int selectedCommandId =
                        command != nullptr ? command->getSelectedId() : 0;
                    const auto amountText =
                        alert->getTextEditorContents("amount").trim();
                    const int selectedAmount =
                        amountText.isNotEmpty() && amountText.containsOnly("0123456789")
                            ? amountText.getIntValue()
                            : -1;
                    safeThis->applyCellCommand(selectedCommandId, selectedAmount, noteIndex);
                }
                delete alert;
            }
        ),
        false
    );
}

void SequencerGridComponent::applyCellCommand(int commandId, int amount, int noteIndex) {
    if (commandId == 7) {
        if (noteIndex < 0 || amount < 0 || amount > 100) {
            juce::AlertWindow::showMessageBoxAsync(
                juce::AlertWindow::WarningIcon,
                "Invalid note chance",
                "Choose a note and enter a whole-number chance from 0 to 100."
            );
            return;
        }
        auto note = processor.getNoteEvent(selectedTrack, noteIndex);
        if (!note.active)
            return;
        selectNote(noteIndex);
        setSelectedNotePlayChance(amount);
        return;
    }

    if (commandId < 1 || commandId > 6 || amount < 1 || amount > 9) {
        juce::AlertWindow::showMessageBoxAsync(
            juce::AlertWindow::WarningIcon,
            "Invalid cell command",
            "Choose one of the listed commands and an amount from 1 to 9."
        );
        return;
    }

    if (commandId <= 2) {
        const int direction = commandId == 1 ? -1 : 1;
        if (noteIndex >= 0) {
            auto note = processor.getNoteEvent(selectedTrack, noteIndex);
            if (!note.active)
                return;
            if (beforeEditCallback)
                beforeEditCallback();
            note.offsetMode = PaganAudioProcessor::OffsetMode::CellFraction;
            note.offsetAmount = amount;
            note.offsetDirection = direction;
            processor.setNoteEvent(selectedTrack, noteIndex, note);
            selectNote(noteIndex);
        } else {
            if (beforeEditCallback)
                beforeEditCallback();
            processor.setColumnTimingForCell(
                selectedTrack,
                selectedCellStartTick,
                selectedCellLengthTicks,
                PaganAudioProcessor::OffsetMode::CellFraction,
                amount,
                direction
            );
            selectNote(-1);
        }
        repaint();
        return;
    }

    const int widthDirection = (commandId == 3 || commandId == 5) ? 1 : -1;
    const bool takeFromNext = commandId == 5 || commandId == 6;
    if (!processor.canAdjustSubdivisionCellWidth(
            selectedTrack,
            selectedCellStartTick,
            selectedCellLengthTicks,
            widthDirection,
            amount,
            takeFromNext)) {
        const auto message = takeFromNext
            ? "This command needs a next cell with enough width to transfer."
            : "This cell needs a neighboring cell with enough width to reflow.";
        juce::AlertWindow::showMessageBoxAsync(
            juce::AlertWindow::WarningIcon,
            "Cell width not changed",
            message
        );
        return;
    }

    if (beforeEditCallback)
        beforeEditCallback();
    std::int64_t newStartTick = selectedCellStartTick;
    std::int64_t newLengthTicks = selectedCellLengthTicks;
    juce::String errorMessage;
    if (!processor.adjustSubdivisionCellWidth(
            selectedTrack,
            selectedCellStartTick,
            selectedCellLengthTicks,
            widthDirection,
            amount,
            takeFromNext,
            newStartTick,
            newLengthTicks,
            errorMessage)) {
        juce::AlertWindow::showMessageBoxAsync(
            juce::AlertWindow::WarningIcon,
            "Cell width not changed",
            errorMessage
        );
        return;
    }

    selectedCellStartTick = newStartTick;
    selectedCellLengthTicks = newLengthTicks;
    selectedCellIsBeat = false;
    const auto cells = getGridCells();
    const auto selectedCell = std::find_if(cells.begin(), cells.end(), [this](const GridCell& cell) {
        return cell.startTick == selectedCellStartTick &&
            cell.lengthTicks == selectedCellLengthTicks;
    });
    if (selectedCell != cells.end())
        selectedCellDepth = selectedCell->depth;
    updateCellAnchorsForNotes();
    selectNote(noteIndex);
    repaint();
}

void SequencerGridComponent::mouseDrag(const juce::MouseEvent& event) {
    if (resizingBeatBoundary && resizingBeatIndex >= 0) {
        const auto grid = getGridArea();
        const int targetBoundaryX = event.x - beatResizeGrabOffset;
        std::int64_t newDuration = beatResizeOriginalDuration;
        if (resizingBeatIndex < 3) {
            const double boundaryFraction = juce::jlimit(
                0.0,
                0.999999,
                static_cast<double>(targetBoundaryX - grid.getX()) /
                    static_cast<double>(std::max(1, grid.getWidth()))
            );
            std::int64_t precedingDuration = 0;
            for (int beat = 0; beat < resizingBeatIndex; ++beat)
                precedingDuration +=
                    beatResizeOriginalDurations[static_cast<size_t>(beat)];
            const auto otherBeatDuration =
                beatResizeOriginalBarDuration - beatResizeOriginalDuration;
            const double duration = (
                boundaryFraction * static_cast<double>(otherBeatDuration) -
                static_cast<double>(precedingDuration)
            ) / (1.0 - boundaryFraction);
            newDuration = static_cast<std::int64_t>(std::llround(duration));
        } else {
            const auto deltaTicks = static_cast<std::int64_t>(std::llround(
                static_cast<double>(targetBoundaryX - beatResizeStartX) *
                static_cast<double>(beatResizeOriginalBarDuration) /
                static_cast<double>(std::max(1, grid.getWidth()))
            ));
            newDuration += deltaTicks;
        }
        processor.setBeatDurationTicks(
            resizingBeatIndex,
            newDuration
        );
        repaint();
        return;
    }

    if (resizingCellBoundary) {
        const auto desiredBoundaryTick = positionToTick(event.x);
        const auto currentBoundaryTick = cellResizeStartTick + cellResizeLengthTicks;
        const auto deltaTicks = desiredBoundaryTick - currentBoundaryTick;
        if (deltaTicks == 0)
            return;

        std::int64_t newStartTick = cellResizeStartTick;
        std::int64_t newLengthTicks = cellResizeLengthTicks;
        juce::String errorMessage;
        if (processor.adjustSubdivisionCellWidthByTicks(
                selectedTrack,
                cellResizeStartTick,
                cellResizeLengthTicks,
                deltaTicks,
                newStartTick,
                newLengthTicks,
                errorMessage)) {
            cellResizeStartTick = newStartTick;
            cellResizeLengthTicks = newLengthTicks;
            selectedCellStartTick = newStartTick;
            selectedCellLengthTicks = newLengthTicks;
            updateCellAnchorsForNotes();
            repaint();
        }
        return;
    }

    if (resizingNote && resizingNoteIndex >= 0) {
        const auto targetTick = positionToTick(event.x);

        auto note = processor.getNoteEvent(selectedTrack, resizingNoteIndex);
        if (!note.active)
            return;

        std::int64_t maximumEnd = PaganAudioProcessor::ticksPerBar;
        for (int index = 0; index < PaganAudioProcessor::maxNotesPerTrack; ++index) {
            if (index == resizingNoteIndex)
                continue;
            const auto other = processor.getNoteEvent(selectedTrack, index);
            if (other.active && other.row == note.row && other.startTick > note.startTick)
                maximumEnd = std::min(maximumEnd, other.startTick);
        }
        const auto endTick = juce::jlimit(
            note.startTick + 1,
            maximumEnd,
            targetTick
        );
        note.durationTicks = endTick - note.startTick;
        processor.setNoteEvent(selectedTrack, resizingNoteIndex, note);
        repaint();
        return;
    }

    if (!movingNote || movingNoteIndex < 0)
        return;
    if (!noteMoveStarted) {
        if (std::abs(event.x - noteMoveMouseDownX) < 2)
            return;
        noteMoveStarted = true;
        if (beforeEditCallback)
            beforeEditCallback();
    }

    auto note = processor.getNoteEvent(selectedTrack, movingNoteIndex);
    if (!note.active)
        return;

    const auto originalEndTick = noteMoveOriginalStartTick + note.durationTicks;
    std::int64_t minimumStartTick = 0;
    std::int64_t maximumStartTick = std::max<std::int64_t>(
        0,
        PaganAudioProcessor::ticksPerBar - note.durationTicks
    );
    for (int index = 0; index < PaganAudioProcessor::maxNotesPerTrack; ++index) {
        if (index == movingNoteIndex)
            continue;
        const auto other = processor.getNoteEvent(selectedTrack, index);
        if (!other.active || other.row != note.row)
            continue;

        const auto otherEndTick = other.startTick + other.durationTicks;
        if (otherEndTick <= noteMoveOriginalStartTick) {
            minimumStartTick = std::max(minimumStartTick, otherEndTick);
        } else if (other.startTick >= originalEndTick) {
            maximumStartTick = std::min(
                maximumStartTick,
                other.startTick - note.durationTicks
            );
        }
    }
    if (maximumStartTick < minimumStartTick)
        return;

    const auto desiredStartTick = noteMoveOriginalStartTick +
        positionToTick(event.x) - noteMoveMouseDownTick;
    const auto newStartTick = juce::jlimit(
        minimumStartTick,
        maximumStartTick,
        desiredStartTick
    );
    if (newStartTick == note.startTick)
        return;

    note.startTick = newStartTick;
    const auto cells = getGridCells();
    const auto targetCell = std::find_if(
        cells.begin(),
        cells.end(),
        [newStartTick](const GridCell& cell) {
            return newStartTick >= cell.startTick &&
                newStartTick < cell.startTick + cell.lengthTicks;
        }
    );
    if (targetCell != cells.end()) {
        note.anchorCellTicks = targetCell->lengthTicks;
        selectedCellStartTick = targetCell->startTick;
        selectedCellLengthTicks = targetCell->lengthTicks;
        selectedCellDepth = targetCell->depth;
        selectedCellIsBeat = targetCell->depth == 0 &&
            targetCell->lengthTicks == PaganAudioProcessor::ticksPerBeat;
    }
    processor.setNoteEvent(selectedTrack, movingNoteIndex, note);
    repaint();
}

void SequencerGridComponent::mouseUp(const juce::MouseEvent&) {
    if (noteMoveStarted && movingNoteIndex >= 0)
        selectNote(movingNoteIndex);
    else if (resizingBeatBoundary || resizingCellBoundary)
        selectNote(-1);

    resizingNote = false;
    resizingNoteIndex = -1;
    movingNote = false;
    noteMoveStarted = false;
    movingNoteIndex = -1;
    resizingBeatBoundary = false;
    resizingBeatIndex = -1;
    resizingCellBoundary = false;
}

void SequencerGridComponent::setSelectedTrack(int track) {
    selectedTrack = juce::jlimit(0, PaganAudioProcessor::sequencerTrackCount - 1, track);
    selectNote(-1);
    repaint();
}

void SequencerGridComponent::setBeforeEditCallback(BeforeEditCallback callback) {
    beforeEditCallback = std::move(callback);
}

void SequencerGridComponent::setNoteSelectionCallback(NoteSelectionCallback callback) {
    noteSelectionCallback = std::move(callback);
}

void SequencerGridComponent::setDefaultOffset(
    PaganAudioProcessor::OffsetMode mode,
    int amount,
    int direction
) {
    defaultOffsetMode = mode;
    defaultOffsetAmount = juce::jlimit(
        0,
        mode == PaganAudioProcessor::OffsetMode::Milliseconds ? 99 : 9,
        amount
    );
    defaultOffsetDirection = juce::jlimit(-1, 1, direction);
}

void SequencerGridComponent::getDefaultOffset(
    PaganAudioProcessor::OffsetMode& mode,
    int& amount,
    int& direction
) const {
    mode = defaultOffsetMode;
    amount = defaultOffsetAmount;
    direction = defaultOffsetDirection;
}

void SequencerGridComponent::setSelectedNoteOffset(
    PaganAudioProcessor::OffsetMode mode,
    int amount,
    int direction
) {
    setDefaultOffset(mode, amount, direction);
    if (selectedNoteIndex < 0)
        return;

    auto note = processor.getNoteEvent(selectedTrack, selectedNoteIndex);
    if (!note.active)
        return;
    if (beforeEditCallback)
        beforeEditCallback();
    note.offsetMode = mode;
    note.offsetAmount = defaultOffsetAmount;
    note.offsetDirection = defaultOffsetDirection;
    processor.setNoteEvent(selectedTrack, selectedNoteIndex, note);
    if (noteSelectionCallback)
        noteSelectionCallback(note, true);
    repaint();
}

void SequencerGridComponent::setSelectedNotePlayChance(int chancePercent) {
    if (selectedNoteIndex < 0)
        return;
    auto note = processor.getNoteEvent(selectedTrack, selectedNoteIndex);
    if (!note.active)
        return;
    const int safeChance = juce::jlimit(0, 100, chancePercent);
    if (note.playChancePercent == safeChance)
        return;
    note.playChancePercent = safeChance;
    if (beforeEditCallback)
        beforeEditCallback();
    processor.setNoteEvent(selectedTrack, selectedNoteIndex, note);
    if (noteSelectionCallback)
        noteSelectionCallback(note, true);
    repaint();
}

void SequencerGridComponent::setColumnEditMode(bool enabled) {
    columnEditMode = enabled;
}

bool SequencerGridComponent::getSelectedNoteEvent(
    PaganAudioProcessor::NoteEventState& note
) const {
    if (selectedNoteIndex < 0)
        return false;
    note = processor.getNoteEvent(selectedTrack, selectedNoteIndex);
    return note.active;
}

PaganAudioProcessor::ColumnTimingState SequencerGridComponent::getSelectedColumnTiming() const {
    return processor.getColumnTimingForCell(
        selectedTrack,
        selectedCellStartTick,
        selectedCellLengthTicks
    );
}

juce::String SequencerGridComponent::getSelectionDescription() const {
    const int beat = juce::jlimit(
        0,
        3,
        static_cast<int>(selectedCellStartTick / PaganAudioProcessor::ticksPerBeat)
    );
    juce::String cellDescription = "WHOLE BEAT";
    if (!selectedCellIsBeat) {
        const auto cells = getGridCells();
        int selectedOrdinal = 0;
        for (size_t index = 0; index < cells.size(); ++index) {
            const auto& cell = cells[index];
            if (cell.startTick == selectedCellStartTick &&
                cell.lengthTicks == selectedCellLengthTicks)
                selectedOrdinal = static_cast<int>(index + 1);
        }
        cellDescription = selectedOrdinal > 0
            ? "CELL " + juce::String(selectedOrdinal) + " OF " + juce::String(cells.size())
            : "SPLIT REGION";
    }

    juce::String noteDescription = "NO NOTE";
    std::vector<std::pair<int, PaganAudioProcessor::NoteEventState>> noteOrder;
    noteOrder.reserve(PaganAudioProcessor::maxNotesPerTrack);
    for (int eventIndex = 0; eventIndex < PaganAudioProcessor::maxNotesPerTrack; ++eventIndex) {
        const auto note = processor.getNoteEvent(selectedTrack, eventIndex);
        if (note.active)
            noteOrder.emplace_back(eventIndex, note);
    }
    std::sort(noteOrder.begin(), noteOrder.end(), [](const auto& left, const auto& right) {
        if (left.second.startTick != right.second.startTick)
            return left.second.startTick < right.second.startTick;
        if (left.second.row != right.second.row)
            return left.second.row < right.second.row;
        return left.first < right.first;
    });
    for (size_t index = 0; index < noteOrder.size(); ++index) {
        if (noteOrder[index].first == selectedNoteIndex) {
            noteDescription = "N" + juce::String(index + 1) + " " +
                getNoteNameForRow(noteOrder[index].second.row) +
                "  |  CHANCE " +
                juce::String(noteOrder[index].second.playChancePercent) + "%";
            break;
        }
    }
    return "EDITING: TRACK " + juce::String(selectedTrack + 1) +
        "  |  BEAT " + juce::String(beat + 1) +
        "  |  " + cellDescription +
        "  |  NOTE " + noteDescription;
}

void SequencerGridComponent::setSelectedColumnOffset(
    PaganAudioProcessor::OffsetMode mode,
    int amount,
    int direction
) {
    const auto current = getSelectedColumnTiming();
    const int safeAmount = juce::jlimit(
        0,
        mode == PaganAudioProcessor::OffsetMode::Milliseconds ? 99 : 9,
        amount
    );
    const int safeDirection = juce::jlimit(-1, 1, direction);
    const bool same = current.active
        ? current.offsetMode == mode && current.offsetAmount == safeAmount &&
            current.offsetDirection == safeDirection
        : safeAmount == 0 || safeDirection == 0;
    if (same)
        return;
    if (beforeEditCallback)
        beforeEditCallback();
    processor.setColumnTimingForCell(
        selectedTrack,
        selectedCellStartTick,
        selectedCellLengthTicks,
        mode,
        safeAmount,
        safeDirection
    );
    repaint();
}

void SequencerGridComponent::splitSelectedCell(int count) {
    if (count < 2 || count > 16 ||
        selectedCellLengthTicks < count || selectedCellDepth >= 6)
        return;
    const auto cells = getGridCells();
    const auto replacedCells = static_cast<size_t>(std::count_if(
        cells.begin(),
        cells.end(),
        [this](const GridCell& cell) {
            return cell.startTick >= selectedCellStartTick &&
                cell.startTick + cell.lengthTicks <= selectedCellStartTick + selectedCellLengthTicks;
        }
    ));
    if (cells.size() - std::min(cells.size(), replacedCells) +
        static_cast<size_t>(count) > maximumVisibleCells)
        return;

    if (beforeEditCallback)
        beforeEditCallback();
    processor.setSubdivisionForCell(
        selectedTrack,
        selectedCellStartTick,
        selectedCellLengthTicks,
        count
    );
    updateCellAnchorsForNotes();
    selectedCellIsBeat = selectedCellLengthTicks == PaganAudioProcessor::ticksPerBeat &&
        selectedCellStartTick % PaganAudioProcessor::ticksPerBeat == 0;
    selectNote(selectedNoteIndex);
    repaint();
}

void SequencerGridComponent::resetSelectedCell() {
    if (beforeEditCallback)
        beforeEditCallback();
    processor.setSubdivisionForCell(
        selectedTrack,
        selectedCellStartTick,
        selectedCellLengthTicks,
        1
    );
    updateCellAnchorsForNotes();
    selectedCellIsBeat = selectedCellLengthTicks == PaganAudioProcessor::ticksPerBeat &&
        selectedCellStartTick % PaganAudioProcessor::ticksPerBeat == 0;
    selectNote(selectedNoteIndex);
    repaint();
}

void SequencerGridComponent::deleteSelectedNote() {
    if (selectedNoteIndex < 0)
        return;
    if (beforeEditCallback)
        beforeEditCallback();
    processor.removeNoteEvent(selectedTrack, selectedNoteIndex);
    selectNote(-1);
    repaint();
}

void SequencerGridComponent::refreshSelection() {
    if (selectedNoteIndex < 0) {
        selectNote(-1);
        return;
    }
    const auto note = processor.getNoteEvent(selectedTrack, selectedNoteIndex);
    selectNote(note.active ? selectedNoteIndex : -1);
}

juce::Rectangle<int> SequencerGridComponent::getGridArea() const {
    return getLocalBounds()
        .withTrimmedLeft(noteLabelWidth)
        .withTrimmedRight(pitchScrollBarWidth)
        .withTrimmedTop(stepHeaderHeight);
}

int SequencerGridComponent::getVisiblePitchRowCount() const {
    const int availableHeight = getGridArea().getHeight();
    return juce::jlimit(
        12,
        48,
        availableHeight / preferredPitchRowHeight
    );
}

int SequencerGridComponent::getPitchRowAtY(int y) const {
    const auto grid = getGridArea();
    if (!grid.contains(grid.getX(), y) || grid.getHeight() <= 0)
        return -1;

    const int visibleRows = getVisiblePitchRowCount();
    const int localRow = juce::jlimit(
        0,
        visibleRows - 1,
        (y - grid.getY()) * visibleRows / grid.getHeight()
    );
    return juce::jlimit(
        0,
        PaganAudioProcessor::sequencerPitchRowCount - 1,
        firstVisiblePitchRow + localRow
    );
}

void SequencerGridComponent::updatePitchScrollBar() {
    const int visibleRows = getVisiblePitchRowCount();
    const int maximumStart = PaganAudioProcessor::sequencerPitchRowCount - visibleRows;
    firstVisiblePitchRow = juce::jlimit(0, std::max(0, maximumStart), firstVisiblePitchRow);
    pitchScrollBar.setRangeLimits(
        0.0,
        static_cast<double>(PaganAudioProcessor::sequencerPitchRowCount),
        juce::dontSendNotification
    );
    pitchScrollBar.setCurrentRange(
        firstVisiblePitchRow,
        visibleRows,
        juce::dontSendNotification
    );
}

int SequencerGridComponent::patternTickToX(std::int64_t patternTick) const {
    return timeTickToX(processor.patternTickToTimeTick(patternTick));
}

int SequencerGridComponent::timeTickToX(std::int64_t timeTick) const {
    const auto grid = getGridArea();
    const auto barDuration = std::max<std::int64_t>(1, processor.getBarDurationTicks());
    const auto safeTick = juce::jlimit<std::int64_t>(0, barDuration, timeTick);
    return grid.getX() + juce::roundToInt(
        static_cast<double>(grid.getWidth()) * static_cast<double>(safeTick) /
        static_cast<double>(barDuration)
    );
}

std::vector<SequencerGridComponent::GridCell> SequencerGridComponent::getGridCells() const {
    std::vector<GridCell> cells;
    cells.reserve(64);
    for (int beat = 0; beat < 4; ++beat) {
        appendGridCells(
            cells,
            static_cast<std::int64_t>(beat) * PaganAudioProcessor::ticksPerBeat,
            PaganAudioProcessor::ticksPerBeat,
            0
        );
    }
    return cells;
}

void SequencerGridComponent::appendGridCells(
    std::vector<GridCell>& cells,
    std::int64_t startTick,
    std::int64_t lengthTicks,
    int depth
) const {
    if (cells.size() >= maximumVisibleCells)
        return;

    const auto subdivision = depth < 6
        ? findSubdivisionNode(startTick, lengthTicks)
        : PaganAudioProcessor::SubdivisionNodeState{};
    if (!subdivision.active || subdivision.count <= 1 || lengthTicks < subdivision.count) {
        cells.push_back({startTick, lengthTicks, depth});
        return;
    }

    auto childStart = startTick;
    for (int child = 0; child < subdivision.count; ++child) {
        const auto childLength = subdivision.childLengths[static_cast<size_t>(child)];
        appendGridCells(cells, childStart, childLength, depth + 1);
        childStart += childLength;
    }
}

void SequencerGridComponent::updateCellAnchorsForNotes() {
    const auto cells = getGridCells();
    for (int index = 0; index < PaganAudioProcessor::maxNotesPerTrack; ++index) {
        auto note = processor.getNoteEvent(selectedTrack, index);
        if (!note.active)
            continue;
        const auto cell = std::find_if(cells.begin(), cells.end(), [&note](const GridCell& candidate) {
            return note.startTick >= candidate.startTick &&
                note.startTick < candidate.startTick + candidate.lengthTicks;
        });
        if (cell != cells.end() && note.anchorCellTicks != cell->lengthTicks) {
            note.anchorCellTicks = cell->lengthTicks;
            processor.setNoteEvent(selectedTrack, index, note);
        }
    }
}

PaganAudioProcessor::SubdivisionNodeState SequencerGridComponent::findSubdivisionNode(
    std::int64_t startTick,
    std::int64_t lengthTicks
) const {
    for (int index = 0; index < PaganAudioProcessor::maxSubdivisionNodesPerTrack; ++index) {
        const auto node = processor.getSubdivisionNode(selectedTrack, index);
        if (node.active && node.startTick == startTick && node.lengthTicks == lengthTicks)
            return node;
    }
    return {};
}

std::int64_t SequencerGridComponent::positionToTick(int x) const {
    const auto grid = getGridArea();
    const double normalized = static_cast<double>(x - grid.getX()) /
        static_cast<double>(std::max(1, grid.getWidth()));
    const auto barDuration = processor.getBarDurationTicks();
    const auto timeTick = juce::jlimit<std::int64_t>(
        0,
        barDuration,
        static_cast<std::int64_t>(std::llround(
            normalized * static_cast<double>(barDuration)
        ))
    );
    return processor.timeTickToPatternTick(timeTick);
}

int SequencerGridComponent::getNoteNameMidi(int row) const {
    return PaganAudioProcessor::sequencerPitchRowCount - 1 - row;
}

juce::String SequencerGridComponent::getNoteNameForRow(int row) const {
    static const char* noteNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int midiNote = getNoteNameMidi(row);
    return juce::String(noteNames[midiNote % 12]) + juce::String(midiNote / 12 - 1);
}

void SequencerGridComponent::selectNote(int eventIndex) {
    selectedNoteIndex = eventIndex;
    if (!noteSelectionCallback)
        return;
    if (eventIndex < 0) {
        noteSelectionCallback({}, false);
    } else {
        noteSelectionCallback(processor.getNoteEvent(selectedTrack, eventIndex), true);
    }
}
