// SPDX-License-Identifier: AGPL-3.0-only
#include "SequencerGridComponent.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {
constexpr int noteLabelWidth = 50;
constexpr int stepHeaderHeight = 36;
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
}

void SequencerGridComponent::paint(juce::Graphics& graphics) {
    graphics.setColour(juce::Colour(0xff262626));
    graphics.fillRoundedRectangle(getLocalBounds().toFloat(), 8.0f);

    const auto grid = getGridArea();
    const int rowHeight = grid.getHeight() / PaganAudioProcessor::sequencerPitchRowCount;
    const auto cells = getGridCells();
    const auto currentTick = processor.getCurrentSequenceTickInBar();

    graphics.setColour(juce::Colour(0xff353535));
    graphics.fillRect(0, 0, getWidth(), stepHeaderHeight);
    graphics.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    graphics.setColour(juce::Colour(0xffeeeeee));
    graphics.drawFittedText(
        "BEAT",
        juce::Rectangle<int>(6, 0, noteLabelWidth - 10, 18),
        juce::Justification::centredLeft,
        1
    );

    for (int beat = 0; beat < 4; ++beat) {
        const int x0 = grid.getX() + grid.getWidth() * beat / 4;
        const int x1 = grid.getX() + grid.getWidth() * (beat + 1) / 4;
        graphics.setColour(beat % 2 == 0 ? juce::Colour(0xffeeeeee) : mutedText);
        graphics.drawFittedText(
            juce::String(beat + 1),
            juce::Rectangle<int>(x0, 0, x1 - x0, 18),
            juce::Justification::centred,
            1
        );
        if (selectedCellIsBeat &&
            selectedCellStartTick == static_cast<std::int64_t>(beat) * PaganAudioProcessor::ticksPerBeat &&
            selectedCellLengthTicks == PaganAudioProcessor::ticksPerBeat) {
            graphics.setColour(selectedCell);
            graphics.drawRect(x0 + 2, 2, std::max(1, x1 - x0 - 4), stepHeaderHeight - 4, 2);
        }
        graphics.setColour(juce::Colour(0xff111111));
        graphics.fillRect(x0, 18, 1, stepHeaderHeight - 18);
    }

    for (const auto& cell : cells) {
        const auto timing = processor.getColumnTimingAtTick(selectedTrack, cell.startTick);
        if (!timing.active)
            continue;
        const int x0 = grid.getX() + static_cast<int>(
            static_cast<double>(grid.getWidth()) * cell.startTick /
            static_cast<double>(PaganAudioProcessor::ticksPerBar)
        );
        const int x1 = grid.getX() + static_cast<int>(
            static_cast<double>(grid.getWidth()) *
            (cell.startTick + cell.lengthTicks) /
            static_cast<double>(PaganAudioProcessor::ticksPerBar)
        );
        if (x1 - x0 < 18) {
            graphics.setColour(juce::Colour(0xffffd36b));
            graphics.fillRect(x0, 21, std::max(1, x1 - x0), 10);
            continue;
        }
        juce::String timingText = timing.offsetDirection < 0
            ? "<" + juce::String(timing.offsetAmount)
            : juce::String(timing.offsetAmount) + ">";
        if (timing.offsetMode == PaganAudioProcessor::OffsetMode::Milliseconds)
            timingText += "ms";
        graphics.setColour(juce::Colour(0xffffd36b));
        graphics.setFont(juce::Font(juce::FontOptions(9.0f).withStyle("Bold")));
        graphics.drawFittedText(
            timingText,
            juce::Rectangle<int>(x0 + 1, 18, std::max(1, x1 - x0 - 2), stepHeaderHeight - 18),
            juce::Justification::centred,
            1
        );
    }

    for (int row = 0; row < PaganAudioProcessor::sequencerPitchRowCount; ++row) {
        const int y = grid.getY() + row * rowHeight;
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
            const int x0 = grid.getX() + static_cast<int>(
                static_cast<double>(grid.getWidth()) * cell.startTick /
                static_cast<double>(PaganAudioProcessor::ticksPerBar)
            );
            const int x1 = grid.getX() + static_cast<int>(
                static_cast<double>(grid.getWidth()) *
                (cell.startTick + cell.lengthTicks) /
                static_cast<double>(PaganAudioProcessor::ticksPerBar)
            );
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

        if (row < PaganAudioProcessor::sequencerPitchRowCount - 1) {
            graphics.setColour(gridLine);
            graphics.fillRect(grid.getX(), y + rowHeight - 1, grid.getWidth(), 1);
        }

        for (int eventIndex = 0; eventIndex < PaganAudioProcessor::maxNotesPerTrack; ++eventIndex) {
            const auto note = processor.getNoteEvent(selectedTrack, eventIndex);
            if (!note.active || note.row != row)
                continue;

            const int x0 = grid.getX() + static_cast<int>(
                static_cast<double>(grid.getWidth()) * note.startTick /
                static_cast<double>(PaganAudioProcessor::ticksPerBar)
            );
            const int x1 = grid.getX() + static_cast<int>(
                static_cast<double>(grid.getWidth()) *
                (note.startTick + note.durationTicks) /
                static_cast<double>(PaganAudioProcessor::ticksPerBar)
            );
            auto noteBounds = juce::Rectangle<int>(
                x0 + 2,
                y + 2,
                std::max(5, x1 - x0 - 4),
                std::max(3, rowHeight - 4)
            );
            graphics.setColour(eventIndex == selectedNoteIndex ? selectedCell : activeCell);
            graphics.fillRoundedRectangle(noteBounds.toFloat(), 3.0f);
            if (eventIndex == selectedNoteIndex) {
                graphics.setColour(juce::Colour(0xffe7e7e7));
                graphics.drawRoundedRectangle(noteBounds.toFloat(), 3.0f, 1.0f);
            }

            if (note.offsetAmount > 0 && note.offsetDirection != 0 &&
                noteBounds.getWidth() > 24) {
                juce::String offsetText = note.offsetDirection < 0
                    ? "<" + juce::String(note.offsetAmount)
                    : juce::String(note.offsetAmount) + ">";
                if (note.offsetMode == PaganAudioProcessor::OffsetMode::Milliseconds)
                    offsetText += "ms";
                graphics.setColour(juce::Colour(0xff171717));
                graphics.setFont(juce::Font(juce::FontOptions(9.0f).withStyle("Bold")));
                graphics.drawFittedText(
                    offsetText,
                    noteBounds.reduced(4, 0),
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
        const int playheadX = grid.getX() + static_cast<int>(
            static_cast<double>(grid.getWidth()) * currentTick /
            static_cast<double>(PaganAudioProcessor::ticksPerBar)
        );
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
    const int rowHeight = grid.getHeight() / PaganAudioProcessor::sequencerPitchRowCount;
    if (!grid.contains(position) || rowHeight <= 0) {
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }

    const int row = (position.y - grid.getY()) / rowHeight;
    const auto tick = positionToTick(position.x);
    for (int index = 0; index < PaganAudioProcessor::maxNotesPerTrack; ++index) {
        const auto note = processor.getNoteEvent(selectedTrack, index);
        if (!note.active || note.row != row ||
            tick < note.startTick || tick >= note.startTick + note.durationTicks)
            continue;

        const int endX = grid.getX() + static_cast<int>(
            static_cast<double>(grid.getWidth()) *
            (note.startTick + note.durationTicks) /
            static_cast<double>(PaganAudioProcessor::ticksPerBar)
        );
        const int startX = grid.getX() + static_cast<int>(
            static_cast<double>(grid.getWidth()) * note.startTick /
            static_cast<double>(PaganAudioProcessor::ticksPerBar)
        );
        const int noteWidth = std::max(5, endX - startX - 4);
        const int handleWidth = juce::jmin(
            noteResizeHandleWidth,
            juce::jmax(3, noteWidth / 3)
        );
        if (position.x >= endX - handleWidth) {
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            return;
        }
    }
    setMouseCursor(juce::MouseCursor::NormalCursor);
}

void SequencerGridComponent::mouseDown(const juce::MouseEvent& event) {
    const auto position = event.getPosition();
    const auto grid = getGridArea();
    if (position.y < stepHeaderHeight && position.x >= grid.getX()) {
        const int beat = juce::jlimit(
            0,
            3,
            (position.x - grid.getX()) * 4 / std::max(1, grid.getWidth())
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
    if (!grid.contains(position))
        return;

    const int rowHeight = grid.getHeight() / PaganAudioProcessor::sequencerPitchRowCount;
    if (rowHeight <= 0)
        return;
    const int row = (position.y - grid.getY()) / rowHeight;
    if (row < 0 || row >= PaganAudioProcessor::sequencerPitchRowCount)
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

    if (columnEditMode && hitIndex < 0) {
        selectNote(-1);
        repaint();
        return;
    }

    if (event.mods.isRightButtonDown()) {
        if (hitIndex >= 0) {
            if (beforeEditCallback)
                beforeEditCallback();
            processor.removeNoteEvent(selectedTrack, hitIndex);
            selectNote(-1);
        }
        repaint();
        return;
    }

    if (hitIndex >= 0) {
        selectNote(hitIndex);
        const int noteEndX = grid.getX() + static_cast<int>(
            static_cast<double>(grid.getWidth()) *
            (hitNote.startTick + hitNote.durationTicks) /
            static_cast<double>(PaganAudioProcessor::ticksPerBar)
        );
        const int noteStartX = grid.getX() + static_cast<int>(
            static_cast<double>(grid.getWidth()) * hitNote.startTick /
            static_cast<double>(PaganAudioProcessor::ticksPerBar)
        );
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

void SequencerGridComponent::mouseDrag(const juce::MouseEvent& event) {
    if (!resizingNote || resizingNoteIndex < 0)
        return;

    const auto cells = getGridCells();
    const auto targetTick = positionToTick(event.x);
    std::int64_t snappedTick = PaganAudioProcessor::ticksPerBar;
    auto nearestDistance = std::numeric_limits<std::int64_t>::max();
    for (const auto& cell : cells) {
        for (const auto boundary : {cell.startTick, cell.startTick + cell.lengthTicks}) {
            const auto distance = std::abs(boundary - targetTick);
            if (distance < nearestDistance) {
                nearestDistance = distance;
                snappedTick = boundary;
            }
        }
    }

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
        snappedTick
    );
    note.durationTicks = endTick - note.startTick;
    processor.setNoteEvent(selectedTrack, resizingNoteIndex, note);
    repaint();
}

void SequencerGridComponent::mouseUp(const juce::MouseEvent&) {
    resizingNote = false;
    resizingNoteIndex = -1;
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
        int totalInBeat = 0;
        int selectedOrdinal = 0;
        for (const auto& cell : cells) {
            if (cell.startTick / PaganAudioProcessor::ticksPerBeat != beat)
                continue;
            ++totalInBeat;
            if (cell.startTick == selectedCellStartTick &&
                cell.lengthTicks == selectedCellLengthTicks)
                selectedOrdinal = totalInBeat;
        }
        cellDescription = selectedOrdinal > 0
            ? "CELL " + juce::String(selectedOrdinal) + " OF " + juce::String(totalInBeat)
            : "SPLIT REGION";
    }

    juce::String noteDescription = "NO NOTE";
    PaganAudioProcessor::NoteEventState note;
    if (getSelectedNoteEvent(note))
        noteDescription = getNoteNameForRow(note.row);
    return "EDITING: TRACK " + juce::String(selectedTrack + 1) +
        "  ·  BEAT " + juce::String(beat + 1) +
        "  ·  " + cellDescription +
        "  ·  NOTE " + noteDescription;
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
    return getLocalBounds().withTrimmedLeft(noteLabelWidth).withTrimmedTop(stepHeaderHeight);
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

    const int count = depth < 6 ? findSubdivisionCount(startTick, lengthTicks) : 0;
    if (count <= 1 || lengthTicks < count) {
        cells.push_back({startTick, lengthTicks, depth});
        return;
    }

    for (int child = 0; child < count; ++child) {
        const auto childStart = startTick + lengthTicks * child / count;
        const auto childEnd = startTick + lengthTicks * (child + 1) / count;
        appendGridCells(cells, childStart, childEnd - childStart, depth + 1);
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

int SequencerGridComponent::findSubdivisionCount(
    std::int64_t startTick,
    std::int64_t lengthTicks
) const {
    for (int index = 0; index < PaganAudioProcessor::maxSubdivisionNodesPerTrack; ++index) {
        const auto node = processor.getSubdivisionNode(selectedTrack, index);
        if (node.active && node.startTick == startTick && node.lengthTicks == lengthTicks)
            return node.count;
    }
    return 0;
}

std::int64_t SequencerGridComponent::positionToTick(int x) const {
    const auto grid = getGridArea();
    const double normalized = static_cast<double>(x - grid.getX()) /
        static_cast<double>(std::max(1, grid.getWidth()));
    return juce::jlimit<std::int64_t>(
        0,
        PaganAudioProcessor::ticksPerBar,
        static_cast<std::int64_t>(std::llround(
            normalized * static_cast<double>(PaganAudioProcessor::ticksPerBar)
        ))
    );
}

int SequencerGridComponent::getNoteNameMidi(int row) const {
    return (processor.getSequencerOctave() + 1) * 12 +
        (PaganAudioProcessor::sequencerPitchRowCount - 1 - row);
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
