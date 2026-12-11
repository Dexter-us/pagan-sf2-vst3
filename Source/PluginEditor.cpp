// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginEditor.h"

#include <algorithm>

namespace {
const juce::Colour pageBackground{0xff1f1f1f};
const juce::Colour panelBackground{0xff292929};
const juce::Colour primaryText{0xfff1f1f1};
const juce::Colour secondaryText{0xffb8b8b8};
const juce::Colour purple{0xff795bd2};
const juce::Colour blue{0xff58a2d8};
const juce::Colour buttonGrey{0xffbdbdbd};
}

PaganAudioProcessorEditor::PaganAudioProcessorEditor(PaganAudioProcessor& audioProcessor)
    : AudioProcessorEditor(&audioProcessor),
      processor(audioProcessor),
      arrangementTimeline(audioProcessor),
      stepGrid(audioProcessor),
      gainAttachment(processor.getParameters(), "outputGain", gainSlider) {
    setSize(1180, 860);
    setResizable(true, true);
    setResizeLimits(900, 760, 1600, 1200);

    titleLabel.setText("PAGAN  /  SF2 ARRANGER", juce::dontSendNotification);
    titleLabel.setFont(juce::Font(juce::FontOptions(23.0f).withStyle("Bold")));
    titleLabel.setColour(juce::Label::textColourId, primaryText);
    addAndMakeVisible(titleLabel);

    subtitleLabel.setText("8 bars  ·  4 tracks  ·  FluidSynth SoundFont", juce::dontSendNotification);
    subtitleLabel.setFont(juce::Font(juce::FontOptions(12.0f)));
    subtitleLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(subtitleLabel);

    loadButton.onClick = [this] { chooseSoundFont(); };
    loadButton.setColour(juce::TextButton::buttonColourId, buttonGrey);
    loadButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff171717));
    addAndMakeVisible(loadButton);

    pathLabel.setText("No SoundFont loaded", juce::dontSendNotification);
    pathLabel.setFont(juce::Font(juce::FontOptions(14.0f).withStyle("Bold")));
    pathLabel.setColour(juce::Label::textColourId, primaryText);
    pathLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(pathLabel);

    statusLabel.setText(
        "Click a bar to add or remove a clip; select a track to edit its notes below.",
        juce::dontSendNotification
    );
    statusLabel.setFont(juce::Font(juce::FontOptions(12.0f)));
    statusLabel.setColour(juce::Label::textColourId, secondaryText);
    statusLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(statusLabel);

    presetLabel.setText("SOUNDFONT PRESET", juce::dontSendNotification);
    presetLabel.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    presetLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(presetLabel);

    presetSelector.setTextWhenNothingSelected("Load a SoundFont to choose a preset");
    presetSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff222222));
    presetSelector.setColour(juce::ComboBox::textColourId, primaryText);
    presetSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff555555));
    presetSelector.onChange = [this] {
        const int selectedId = presetSelector.getSelectedId();
        if (selectedId > 0)
            processor.selectPreset(selectedId - 1);
    };
    addAndMakeVisible(presetSelector);

    playButton.setClickingTogglesState(true);
    playButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff444444));
    playButton.setColour(juce::TextButton::buttonOnColourId, blue);
    playButton.setColour(juce::TextButton::textColourOffId, primaryText);
    playButton.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff101010));
    playButton.onClick = [this] {
        processor.setSequencerPlaying(playButton.getToggleState());
        updatePlaybackControls();
    };
    addAndMakeVisible(playButton);

    for (auto* button : {&undoButton, &redoButton}) {
        button->setColour(juce::TextButton::buttonColourId, buttonGrey);
        button->setColour(juce::TextButton::textColourOffId, juce::Colour(0xff171717));
        addAndMakeVisible(*button);
    }
    undoButton.onClick = [this] {
        if (undoHistory.empty())
            return;

        SequenceSnapshot current;
        processor.copySequenceState(current.pattern, current.arrangement);
        redoHistory.push_back(current);
        const auto previous = undoHistory.back();
        undoHistory.pop_back();
        restoreSnapshot(previous.pattern, previous.arrangement);
        updateHistoryButtons();
    };
    redoButton.onClick = [this] {
        if (redoHistory.empty())
            return;

        SequenceSnapshot current;
        processor.copySequenceState(current.pattern, current.arrangement);
        undoHistory.push_back(current);
        const auto next = redoHistory.back();
        redoHistory.pop_back();
        restoreSnapshot(next.pattern, next.arrangement);
        updateHistoryButtons();
    };

    arrangementLabel.setText(
        "ARRANGEMENT  ·  8 bars   |   Click a lane to select it; click a bar to place or remove a pattern.",
        juce::dontSendNotification
    );
    arrangementLabel.setFont(juce::Font(juce::FontOptions(12.0f).withStyle("Bold")));
    arrangementLabel.setColour(juce::Label::textColourId, primaryText);
    addAndMakeVisible(arrangementLabel);

    pianoRollLabel.setText(
        "PIANO ROLL  ·  Drag a note handle to resize",
        juce::dontSendNotification
    );
    pianoRollLabel.setFont(juce::Font(juce::FontOptions(12.0f).withStyle("Bold")));
    pianoRollLabel.setColour(juce::Label::textColourId, primaryText);
    addAndMakeVisible(pianoRollLabel);

    locationLabel.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    locationLabel.setColour(juce::Label::textColourId, blue);
    locationLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(locationLabel);

    subdivisionLabel.setText("DIVIDE CELL", juce::dontSendNotification);
    subdivisionLabel.setFont(juce::Font(juce::FontOptions(10.0f).withStyle("Bold")));
    subdivisionLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(subdivisionLabel);

    for (int count = 2; count <= 16; ++count)
        subdivisionSelector.addItem(juce::String(count) + " equal parts", count);
    subdivisionSelector.setSelectedId(3, juce::dontSendNotification);
    subdivisionSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff222222));
    subdivisionSelector.setColour(juce::ComboBox::textColourId, primaryText);
    subdivisionSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff555555));
    addAndMakeVisible(subdivisionSelector);

    for (auto* button : {&splitCellButton, &resetCellButton, &deleteNoteButton}) {
        button->setColour(juce::TextButton::buttonColourId, buttonGrey);
        button->setColour(juce::TextButton::textColourOffId, juce::Colour(0xff171717));
        addAndMakeVisible(*button);
    }
    deleteNoteButton.setEnabled(false);
    splitCellButton.onClick = [this] {
        stepGrid.splitSelectedCell(subdivisionSelector.getSelectedId());
    };
    resetCellButton.onClick = [this] { stepGrid.resetSelectedCell(); };
    deleteNoteButton.onClick = [this] { stepGrid.deleteSelectedNote(); };

    offsetLabel.setText("MICRO TIMING", juce::dontSendNotification);
    offsetLabel.setFont(juce::Font(juce::FontOptions(10.0f).withStyle("Bold")));
    offsetLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(offsetLabel);

    offsetTargetSelector.addItem("Note", 1);
    offsetTargetSelector.addItem("Column", 2);
    offsetTargetSelector.setSelectedId(1, juce::dontSendNotification);
    offsetTargetSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff222222));
    offsetTargetSelector.setColour(juce::ComboBox::textColourId, primaryText);
    offsetTargetSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff555555));
    offsetTargetSelector.onChange = [this] {
        stepGrid.setColumnEditMode(offsetTargetSelector.getSelectedId() == 2);
        PaganAudioProcessor::NoteEventState note;
        updateOffsetControls(note, stepGrid.getSelectedNoteEvent(note));
    };
    addAndMakeVisible(offsetTargetSelector);

    offsetModeSelector.addItem("Cell fraction", 1);
    offsetModeSelector.addItem("Milliseconds", 2);
    offsetModeSelector.setSelectedId(1, juce::dontSendNotification);
    offsetModeSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff222222));
    offsetModeSelector.setColour(juce::ComboBox::textColourId, primaryText);
    offsetModeSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff555555));
    offsetModeSelector.onChange = [this] { applyOffsetControls(); };
    addAndMakeVisible(offsetModeSelector);

    offsetDirectionSelector.addItem("Early <", 1);
    offsetDirectionSelector.addItem("On grid", 2);
    offsetDirectionSelector.addItem("Late >", 3);
    offsetDirectionSelector.setSelectedId(2, juce::dontSendNotification);
    offsetDirectionSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff222222));
    offsetDirectionSelector.setColour(juce::ComboBox::textColourId, primaryText);
    offsetDirectionSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff555555));
    offsetDirectionSelector.onChange = [this] { applyOffsetControls(); };
    addAndMakeVisible(offsetDirectionSelector);

    offsetAmountLabel.setText("0", juce::dontSendNotification);
    offsetAmountLabel.setFont(juce::Font(juce::FontOptions(10.0f)));
    offsetAmountLabel.setColour(juce::Label::textColourId, primaryText);
    offsetAmountLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(offsetAmountLabel);

    offsetAmountSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    offsetAmountSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    offsetAmountSlider.setRange(0, 9, 1);
    offsetAmountSlider.setValue(0, juce::dontSendNotification);
    offsetAmountSlider.setColour(juce::Slider::trackColourId, purple);
    offsetAmountSlider.setColour(juce::Slider::thumbColourId, purple);
    offsetAmountSlider.onValueChange = [this] { applyOffsetControls(); };
    addAndMakeVisible(offsetAmountSlider);

    chanceLabel.setText("NOTE CHANCE", juce::dontSendNotification);
    chanceLabel.setFont(juce::Font(juce::FontOptions(10.0f).withStyle("Bold")));
    chanceLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(chanceLabel);

    chanceSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    chanceSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    chanceSlider.setRange(0, 100, 1);
    chanceSlider.setValue(100, juce::dontSendNotification);
    chanceSlider.setColour(juce::Slider::trackColourId, blue);
    chanceSlider.setColour(juce::Slider::thumbColourId, blue);
    chanceSlider.onValueChange = [this] { applyChanceControl(); };
    addAndMakeVisible(chanceSlider);

    chancePercentLabel.setText("100%", juce::dontSendNotification);
    chancePercentLabel.setFont(juce::Font(juce::FontOptions(10.0f)));
    chancePercentLabel.setColour(juce::Label::textColourId, primaryText);
    chancePercentLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(chancePercentLabel);

    arrangementTimeline.setTrackSelectedCallback([this](int track) { selectTrack(track); });
    arrangementTimeline.setBeforeEditCallback([this] { recordUndoSnapshot(); });
    stepGrid.setBeforeEditCallback([this] { recordUndoSnapshot(); });
    stepGrid.setNoteSelectionCallback(
        [this](const PaganAudioProcessor::NoteEventState& note, bool selected) {
            updateOffsetControls(note, selected);
        }
    );
    stepGrid.setDefaultOffset(
        PaganAudioProcessor::OffsetMode::CellFraction,
        0,
        0
    );
    addAndMakeVisible(arrangementTimeline);
    addAndMakeVisible(stepGrid);
    updateOffsetControls({}, false);

    tempoLabel.setText("TEMPO", juce::dontSendNotification);
    tempoLabel.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    tempoLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(tempoLabel);

    tempoSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    tempoSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 24);
    tempoSlider.setRange(40, 240, 1);
    tempoSlider.setValue(processor.getSequencerTempo(), juce::dontSendNotification);
    tempoSlider.setTextValueSuffix(" BPM");
    tempoSlider.setColour(juce::Slider::trackColourId, purple);
    tempoSlider.setColour(juce::Slider::thumbColourId, purple);
    tempoSlider.setColour(juce::Slider::textBoxTextColourId, primaryText);
    tempoSlider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xff222222));
    tempoSlider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colour(0xff555555));
    tempoSlider.onValueChange = [this] {
        processor.setSequencerTempo(juce::roundToInt(tempoSlider.getValue()));
    };
    addAndMakeVisible(tempoSlider);

    octaveLabel.setText("ROOT", juce::dontSendNotification);
    octaveLabel.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    octaveLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(octaveLabel);

    for (int octave = 2; octave <= 7; ++octave)
        octaveSelector.addItem("C" + juce::String(octave), octave);
    octaveSelector.setSelectedId(processor.getSequencerOctave(), juce::dontSendNotification);
    octaveSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff222222));
    octaveSelector.setColour(juce::ComboBox::textColourId, primaryText);
    octaveSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff555555));
    octaveSelector.onChange = [this] {
        if (octaveSelector.getSelectedId() > 0) {
            processor.setSequencerOctave(octaveSelector.getSelectedId());
            stepGrid.repaint();
        }
    };
    addAndMakeVisible(octaveSelector);

    gainLabel.setText("OUTPUT", juce::dontSendNotification);
    gainLabel.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    gainLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(gainLabel);

    gainSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    gainSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 58, 24);
    gainSlider.setRange(0.0, 1.0, 0.001);
    gainSlider.setColour(juce::Slider::trackColourId, purple);
    gainSlider.setColour(juce::Slider::thumbColourId, purple);
    gainSlider.setColour(juce::Slider::textBoxTextColourId, primaryText);
    gainSlider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xff222222));
    gainSlider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colour(0xff555555));
    addAndMakeVisible(gainSlider);

    const auto loadedPath = processor.getSoundFontPath();
    if (loadedPath.isNotEmpty()) {
        pathLabel.setText(juce::File(loadedPath).getFileName(), juce::dontSendNotification);
        statusLabel.setText("Press Play to run the arrangement; DAW tempo and position sync when available.",
                            juce::dontSendNotification);
        refreshPresets();
    }

    updatePlaybackControls();
    updateHistoryButtons();
    startTimerHz(20);
}

PaganAudioProcessorEditor::~PaganAudioProcessorEditor() {
    stopTimer();
}

void PaganAudioProcessorEditor::paint(juce::Graphics& graphics) {
    graphics.fillAll(pageBackground);
    const auto panel = getLocalBounds().toFloat().reduced(8.0f);
    graphics.setColour(panelBackground);
    graphics.fillRoundedRectangle(panel, 6.0f);
    graphics.setColour(juce::Colour(0xff555555));
    graphics.drawRoundedRectangle(panel, 6.0f, 1.0f);
}

void PaganAudioProcessorEditor::resized() {
    auto content = getLocalBounds().reduced(24, 20);

    auto header = content.removeFromTop(48);
    auto heading = header.removeFromLeft(500);
    titleLabel.setBounds(heading.removeFromTop(29));
    subtitleLabel.setBounds(heading);
    auto toolbar = header.removeFromRight(246);
    playButton.setBounds(toolbar.removeFromLeft(92).reduced(0, 5));
    toolbar.removeFromLeft(8);
    undoButton.setBounds(toolbar.removeFromLeft(66).reduced(0, 5));
    toolbar.removeFromLeft(8);
    redoButton.setBounds(toolbar.removeFromLeft(66).reduced(0, 5));
    content.removeFromTop(10);

    auto soundFontRow = content.removeFromTop(54);
    loadButton.setBounds(soundFontRow.removeFromLeft(168).reduced(0, 7));
    soundFontRow.removeFromLeft(14);
    auto soundFontInfo = soundFontRow;
    pathLabel.setBounds(soundFontInfo.removeFromTop(27));
    statusLabel.setBounds(soundFontInfo.removeFromTop(23));
    content.removeFromTop(8);

    auto presetRow = content.removeFromTop(34);
    presetLabel.setBounds(presetRow.removeFromLeft(126));
    presetSelector.setBounds(presetRow);
    content.removeFromTop(10);

    arrangementLabel.setBounds(content.removeFromTop(22));
    content.removeFromTop(6);
    arrangementTimeline.setBounds(content.removeFromTop(176));
    content.removeFromTop(8);

    auto rollHeader = content.removeFromTop(22);
    pianoRollLabel.setBounds(rollHeader.removeFromLeft(300));
    locationLabel.setBounds(rollHeader);
    content.removeFromTop(6);

    auto divisionRow = content.removeFromTop(30);
    subdivisionLabel.setBounds(divisionRow.removeFromLeft(88));
    subdivisionSelector.setBounds(divisionRow.removeFromLeft(142).reduced(0, 3));
    divisionRow.removeFromLeft(8);
    splitCellButton.setBounds(divisionRow.removeFromLeft(92).reduced(0, 3));
    divisionRow.removeFromLeft(6);
    resetCellButton.setBounds(divisionRow.removeFromLeft(70).reduced(0, 3));
    divisionRow.removeFromLeft(6);
    deleteNoteButton.setBounds(divisionRow.removeFromLeft(96).reduced(0, 3));
    content.removeFromTop(4);

    auto timingRow = content.removeFromTop(30);
    offsetLabel.setBounds(timingRow.removeFromLeft(88));
    offsetTargetSelector.setBounds(timingRow.removeFromLeft(86).reduced(0, 3));
    timingRow.removeFromLeft(6);
    offsetModeSelector.setBounds(timingRow.removeFromLeft(126).reduced(0, 3));
    timingRow.removeFromLeft(6);
    offsetDirectionSelector.setBounds(timingRow.removeFromLeft(96).reduced(0, 3));
    timingRow.removeFromLeft(6);
    const int fixedChanceWidth = 36 + 8 + 80 + 110 + 40;
    offsetAmountSlider.setBounds(
        timingRow.removeFromLeft(std::max(80, timingRow.getWidth() - fixedChanceWidth)).reduced(0, 3)
    );
    offsetAmountLabel.setBounds(timingRow.removeFromLeft(36));
    timingRow.removeFromLeft(8);
    chanceLabel.setBounds(timingRow.removeFromLeft(80));
    chanceSlider.setBounds(timingRow.removeFromLeft(110).reduced(0, 3));
    chancePercentLabel.setBounds(timingRow.removeFromLeft(40));
    content.removeFromTop(6);

    auto controls = content.removeFromBottom(56);
    playButton.setTooltip("Start or stop the arrangement");
    tempoLabel.setBounds(controls.removeFromLeft(50));
    controls.removeFromLeft(4);
    tempoSlider.setBounds(controls.removeFromLeft(206).reduced(0, 3));
    controls.removeFromLeft(14);
    octaveLabel.setBounds(controls.removeFromLeft(40));
    controls.removeFromLeft(4);
    octaveSelector.setBounds(controls.removeFromLeft(72).reduced(0, 7));
    controls.removeFromLeft(16);
    gainLabel.setBounds(controls.removeFromLeft(52));
    controls.removeFromLeft(4);
    gainSlider.setBounds(controls.reduced(0, 3));

    content.removeFromBottom(10);
    stepGrid.setBounds(content);
}

void PaganAudioProcessorEditor::chooseSoundFont() {
    chooser = std::make_unique<juce::FileChooser>(
        "Choose a SoundFont",
        juce::File(processor.getSoundFontPath()),
        "*.sf2"
    );

    chooser->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fileChooser) {
            const auto file = fileChooser.getResult();
            if (file == juce::File{})
                return;

            statusLabel.setColour(juce::Label::textColourId, purple);
            statusLabel.setText("Loading SoundFont…", juce::dontSendNotification);
            juce::String errorMessage;
            if (processor.loadSoundFont(file, errorMessage)) {
                pathLabel.setText(file.getFileName(), juce::dontSendNotification);
                statusLabel.setText(
                    "SoundFont ready. Press Play to start the arrangement.",
                    juce::dontSendNotification
                );
                refreshPresets();
            } else {
                statusLabel.setColour(juce::Label::textColourId, juce::Colour(0xffee7777));
                statusLabel.setText(errorMessage, juce::dontSendNotification);
            }
            updatePlaybackControls();
        }
    );
}

void PaganAudioProcessorEditor::refreshPresets() {
    const auto presets = processor.getPresets();
    presetSelector.clear(juce::dontSendNotification);

    for (size_t index = 0; index < presets.size(); ++index) {
        const auto& preset = presets[index];
        const auto label = juce::String(preset.bank) + ":" +
            juce::String(preset.program) + "  " + preset.name;
        presetSelector.addItem(label, static_cast<int>(index) + 1);
    }

    if (!presets.empty()) {
        presetSelector.setSelectedId(
            processor.getCurrentPreset() + 1,
            juce::dontSendNotification
        );
    }
    presetSelector.setEnabled(!presets.empty());
}

void PaganAudioProcessorEditor::updatePlaybackControls() {
    const bool hasSoundFont = processor.getSoundFontPath().isNotEmpty();
    playButton.setEnabled(hasSoundFont);
    playButton.setToggleState(processor.isSequencerPlaying(), juce::dontSendNotification);
    playButton.setButtonText(processor.isSequencerPlaying() ? "STOP" : "PLAY");
}

void PaganAudioProcessorEditor::recordUndoSnapshot() {
    SequenceSnapshot snapshot;
    processor.copySequenceState(snapshot.pattern, snapshot.arrangement);
    undoHistory.push_back(snapshot);
    if (undoHistory.size() > 64)
        undoHistory.erase(undoHistory.begin());
    redoHistory.clear();
    updateHistoryButtons();
}

void PaganAudioProcessorEditor::restoreSnapshot(
    const PaganAudioProcessor::PatternState& pattern,
    const PaganAudioProcessor::ArrangementState& arrangement
) {
    processor.restoreSequenceState(pattern, arrangement);
    arrangementTimeline.repaint();
    stepGrid.repaint();
    stepGrid.refreshSelection();
}

void PaganAudioProcessorEditor::updateHistoryButtons() {
    undoButton.setEnabled(!undoHistory.empty());
    redoButton.setEnabled(!redoHistory.empty());
}

void PaganAudioProcessorEditor::selectTrack(int track) {
    selectedTrack = juce::jlimit(0, PaganAudioProcessor::sequencerTrackCount - 1, track);
    arrangementTimeline.setSelectedTrack(selectedTrack);
    stepGrid.setSelectedTrack(selectedTrack);
}

void PaganAudioProcessorEditor::applyOffsetControls() {
    if (changingOffsetControls)
        return;
    const juce::ScopedValueSetter<bool> updateGuard(changingOffsetControls, true);

    const auto mode = offsetModeSelector.getSelectedId() == 2
        ? PaganAudioProcessor::OffsetMode::Milliseconds
        : PaganAudioProcessor::OffsetMode::CellFraction;
    const int maximum = mode == PaganAudioProcessor::OffsetMode::Milliseconds ? 99 : 9;
    if (static_cast<int>(offsetAmountSlider.getMaximum()) != maximum)
        offsetAmountSlider.setRange(0, maximum, 1);

    const int amount = juce::roundToInt(offsetAmountSlider.getValue());
    const int direction = offsetDirectionSelector.getSelectedId() - 2;
    juce::String text = direction < 0
        ? "<" + juce::String(amount)
        : (direction > 0 ? ">" + juce::String(amount) : "0");
    if (mode == PaganAudioProcessor::OffsetMode::Milliseconds)
        text += "ms";
    else
        text += "/10";
    offsetAmountLabel.setText(text, juce::dontSendNotification);
    if (offsetTargetSelector.getSelectedId() == 2)
        stepGrid.setSelectedColumnOffset(mode, amount, direction);
    else
        stepGrid.setSelectedNoteOffset(mode, amount, direction);
}

void PaganAudioProcessorEditor::applyChanceControl() {
    stepGrid.setSelectedNotePlayChance(juce::roundToInt(chanceSlider.getValue()));
}

void PaganAudioProcessorEditor::updateOffsetControls(
    const PaganAudioProcessor::NoteEventState& note,
    bool selected
) {
    deleteNoteButton.setEnabled(selected);
    locationLabel.setText(stepGrid.getSelectionDescription(), juce::dontSendNotification);
    showChanceControl(note, selected);
    if (offsetTargetSelector.getSelectedId() == 2) {
        pianoRollLabel.setText(
            "COLUMN MODE  ·  Click an empty cell to select it",
            juce::dontSendNotification
        );
        const auto column = stepGrid.getSelectedColumnTiming();
        showOffsetControls(
            column.active ? column.offsetMode : PaganAudioProcessor::OffsetMode::CellFraction,
            column.active ? column.offsetAmount : 0,
            column.active ? column.offsetDirection : 0
        );
        return;
    }

    pianoRollLabel.setText(
        "NOTE MODE  ·  Drag the handle to resize",
        juce::dontSendNotification
    );
    if (!selected) {
        PaganAudioProcessor::OffsetMode mode;
        int amount = 0;
        int direction = 0;
        stepGrid.getDefaultOffset(mode, amount, direction);
        showOffsetControls(mode, amount, direction);
        return;
    }

    showOffsetControls(note.offsetMode, note.offsetAmount, note.offsetDirection);
    stepGrid.setDefaultOffset(note.offsetMode, note.offsetAmount, note.offsetDirection);
}

void PaganAudioProcessorEditor::showChanceControl(
    const PaganAudioProcessor::NoteEventState& note,
    bool selected
) {
    const int chance = selected ? juce::jlimit(0, 100, note.playChancePercent) : 100;
    chanceSlider.setValue(chance, juce::dontSendNotification);
    chancePercentLabel.setText(juce::String(chance) + "%", juce::dontSendNotification);
    chanceLabel.setEnabled(selected);
    chanceSlider.setEnabled(selected);
    chancePercentLabel.setEnabled(selected);
}

void PaganAudioProcessorEditor::showOffsetControls(
    PaganAudioProcessor::OffsetMode mode,
    int amount,
    int direction
) {
    const juce::ScopedValueSetter<bool> updateGuard(changingOffsetControls, true);
    const int modeId = mode == PaganAudioProcessor::OffsetMode::Milliseconds ? 2 : 1;
    const int maximum = modeId == 2 ? 99 : 9;
    offsetModeSelector.setSelectedId(modeId, juce::dontSendNotification);
    offsetDirectionSelector.setSelectedId(direction + 2, juce::dontSendNotification);
    offsetAmountSlider.setRange(0, maximum, 1);
    offsetAmountSlider.setValue(amount, juce::dontSendNotification);
    juce::String text = direction < 0
        ? "<" + juce::String(amount)
        : (direction > 0 ? ">" + juce::String(amount) : "0");
    if (mode == PaganAudioProcessor::OffsetMode::Milliseconds)
        text += "ms";
    else
        text += "/10";
    offsetAmountLabel.setText(text, juce::dontSendNotification);
}

void PaganAudioProcessorEditor::timerCallback() {
    updatePlaybackControls();
    arrangementTimeline.repaint();
    stepGrid.repaint();
}
