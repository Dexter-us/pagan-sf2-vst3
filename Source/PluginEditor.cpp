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
const juce::Colour manufacturerBlue{0xff79d5ff};
const juce::Colour productPurple{0xffc19cff};
const juce::Colour titleSeparator{0xff7e7e7e};
const juce::Colour buttonGrey{0xffbdbdbd};
}

PaganAudioProcessorEditor::PaganAudioProcessorEditor(PaganAudioProcessor& audioProcessor)
    : AudioProcessorEditor(&audioProcessor),
      processor(audioProcessor),
      arrangementTimeline(audioProcessor),
      stepGrid(audioProcessor),
      gainAttachment(processor.getParameters(), "outputGain", gainSlider) {
    setSize(1180, 1080);
    setResizable(true, true);
    setResizeLimits(760, 760, 1600, 1400);

    const auto brandFont = juce::Font(juce::FontOptions(23.0f).withStyle("Bold"));
    manufacturerLabel.setText("DEXTER U.S.", juce::dontSendNotification);
    manufacturerLabel.setFont(brandFont);
    manufacturerLabel.setColour(juce::Label::textColourId, manufacturerBlue);
    addAndMakeVisible(manufacturerLabel);

    titleSeparatorLabel.setText("|", juce::dontSendNotification);
    titleSeparatorLabel.setFont(brandFont);
    titleSeparatorLabel.setColour(juce::Label::textColourId, titleSeparator);
    addAndMakeVisible(titleSeparatorLabel);

    titleLabel.setText("HERETIC SAMPLIER", juce::dontSendNotification);
    titleLabel.setFont(brandFont);
    titleLabel.setColour(juce::Label::textColourId, productPurple);
    addAndMakeVisible(titleLabel);

    sourceSelector.addItem("SoundFont (SF2)", 1);
    sourceSelector.addItem("WAV samples", 2);
    sourceSelector.setSelectedId(
        processor.getAudioSourceMode() == PaganAudioProcessor::AudioSourceMode::WavSamples
            ? 2
            : 1,
        juce::dontSendNotification
    );
    sourceSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff222222));
    sourceSelector.setColour(juce::ComboBox::textColourId, primaryText);
    sourceSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff555555));
    sourceSelector.onChange = [this] {
        processor.setAudioSourceMode(sourceSelector.getSelectedId() == 2
            ? PaganAudioProcessor::AudioSourceMode::WavSamples
            : PaganAudioProcessor::AudioSourceMode::SoundFont);
        refreshSourceControls();
        updatePlaybackControls();
    };
    addAndMakeVisible(sourceSelector);

    loadScaleButton.onClick = [this] { chooseScalaScale(); };
    loadScaleButton.setColour(juce::TextButton::buttonColourId, buttonGrey);
    loadScaleButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff171717));
    loadScaleButton.setTooltip("Load a Scala .scl scale. A .kbm keyboard map is optional.");
    addAndMakeVisible(loadScaleButton);

    loadKeyboardMapButton.onClick = [this] { chooseScalaKeyboardMap(); };
    loadKeyboardMapButton.setColour(juce::TextButton::buttonColourId, buttonGrey);
    loadKeyboardMapButton.setColour(
        juce::TextButton::textColourOffId,
        juce::Colour(0xff171717)
    );
    loadKeyboardMapButton.setTooltip("Load a .kbm map after loading a Scala .scl scale.");
    addAndMakeVisible(loadKeyboardMapButton);

    clearTuningButton.onClick = [this] {
        processor.clearScalaTuning();
        refreshTuningControls();
    };
    clearTuningButton.setColour(juce::TextButton::buttonColourId, buttonGrey);
    clearTuningButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff171717));
    clearTuningButton.setTooltip("Reset a custom scale to standard 12-tone equal temperament.");
    addAndMakeVisible(clearTuningButton);

    tuningLabel.setText("MICRO-TUNING", juce::dontSendNotification);
    tuningLabel.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    tuningLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(tuningLabel);

    tuningStatusLabel.setFont(juce::Font(juce::FontOptions(11.0f)));
    tuningStatusLabel.setColour(juce::Label::textColourId, secondaryText);
    tuningStatusLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(tuningStatusLabel);

    loadButton.onClick = [this] {
        if (processor.getAudioSourceMode() == PaganAudioProcessor::AudioSourceMode::WavSamples)
            chooseWavSample();
        else
            chooseSoundFont();
    };
    loadButton.setColour(juce::TextButton::buttonColourId, buttonGrey);
    loadButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff171717));
    addAndMakeVisible(loadButton);

    pathLabel.setText("No SoundFont loaded", juce::dontSendNotification);
    pathLabel.setFont(juce::Font(juce::FontOptions(14.0f).withStyle("Bold")));
    pathLabel.setColour(juce::Label::textColourId, primaryText);
    pathLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(pathLabel);

    statusLabel.setText(
        "Drag PATTERN blocks sideways to move; click empty bars to add.",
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

    wavPlaybackLabel.setText("WAV MODE", juce::dontSendNotification);
    wavPlaybackLabel.setFont(juce::Font(juce::FontOptions(10.0f).withStyle("Bold")));
    wavPlaybackLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(wavPlaybackLabel);

    wavPlaybackSelector.addItem("Pitch across notes", 1);
    wavPlaybackSelector.addItem("Unpitched", 2);
    wavPlaybackSelector.addItem("Key/range map", 3);
    wavPlaybackSelector.setSelectedId(
        static_cast<int>(processor.getWavPlaybackMode()) + 1,
        juce::dontSendNotification
    );
    wavPlaybackSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff222222));
    wavPlaybackSelector.setColour(juce::ComboBox::textColourId, primaryText);
    wavPlaybackSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff555555));
    wavPlaybackSelector.onChange = [this] {
        processor.setWavPlaybackMode(
            static_cast<PaganAudioProcessor::WavPlaybackMode>(
                juce::jlimit(0, 2, wavPlaybackSelector.getSelectedId() - 1)
            )
        );
        refreshSourceControls();
        updatePlaybackControls();
    };
    addAndMakeVisible(wavPlaybackSelector);

    wavRootKeyLabel.setText("ROOT MIDI KEY", juce::dontSendNotification);
    wavRootKeyLabel.setFont(juce::Font(juce::FontOptions(10.0f).withStyle("Bold")));
    wavRootKeyLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(wavRootKeyLabel);

    wavRootKeySlider.setSliderStyle(juce::Slider::LinearHorizontal);
    wavRootKeySlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 42, 22);
    wavRootKeySlider.setRange(0, 127, 1);
    wavRootKeySlider.setValue(processor.getSingleWavRootKey(), juce::dontSendNotification);
    wavRootKeySlider.setColour(juce::Slider::trackColourId, purple);
    wavRootKeySlider.setColour(juce::Slider::thumbColourId, purple);
    wavRootKeySlider.setColour(juce::Slider::textBoxTextColourId, primaryText);
    wavRootKeySlider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xff222222));
    wavRootKeySlider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colour(0xff555555));
    wavRootKeySlider.onValueChange = [this] {
        processor.setSingleWavRootKey(juce::roundToInt(wavRootKeySlider.getValue()));
    };
    addAndMakeVisible(wavRootKeySlider);

    wavMappingSelector.setTextWhenNothingSelected("No mapped WAVs");
    wavMappingSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff222222));
    wavMappingSelector.setColour(juce::ComboBox::textColourId, primaryText);
    wavMappingSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff555555));
    wavMappingSelector.onChange = [this] {
        const int selectedId = wavMappingSelector.getSelectedId();
        if (selectedId > 0)
            selectedWavMappingIndex = selectedId - 1;
        const auto info = processor.getWavSampleZoneInfo(selectedWavMappingIndex);
        if (info.filePath.isNotEmpty()) {
            statusLabel.setColour(juce::Label::textColourId, secondaryText);
            statusLabel.setText(
                "MIDI keys " + juce::String(info.lowKey) + "-" +
                    juce::String(info.highKey) + " | root " +
                    juce::String(info.rootKey) + " | " +
                    juce::File(info.filePath).getFileName(),
                juce::dontSendNotification
            );
        }
    };
    addAndMakeVisible(wavMappingSelector);

    for (auto* button : {&editWavMappingButton, &removeWavMappingButton}) {
        button->setColour(juce::TextButton::buttonColourId, buttonGrey);
        button->setColour(juce::TextButton::textColourOffId, juce::Colour(0xff171717));
        addAndMakeVisible(*button);
    }
    editWavMappingButton.onClick = [this] { editSelectedWavMapping(); };
    removeWavMappingButton.onClick = [this] {
        const int selectedId = wavMappingSelector.getSelectedId();
        if (selectedId > 0)
            processor.removeWavSampleZone(selectedId - 1);
        selectedWavMappingIndex = std::max(0, selectedId - 2);
        refreshSourceControls();
        updatePlaybackControls();
    };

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

    playHintLabel.setFont(juce::Font(juce::FontOptions(8.5f).withStyle("Bold")));
    playHintLabel.setColour(juce::Label::textColourId, secondaryText);
    playHintLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(playHintLabel);

    midiOutputButton.setClickingTogglesState(true);
    midiOutputButton.setColour(juce::TextButton::buttonColourId, buttonGrey);
    midiOutputButton.setColour(juce::TextButton::buttonOnColourId, purple);
    midiOutputButton.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff171717));
    midiOutputButton.setColour(juce::TextButton::textColourOnId, primaryText);
    midiOutputButton.setTooltip(
        "Send sequencer notes and loaded MTS tuning to the host. Incoming MIDI is not echoed."
    );
    midiOutputButton.onClick = [this] {
        processor.setSequencerMidiOutputEnabled(midiOutputButton.getToggleState());
        updateMidiOutputButton();
    };
    addAndMakeVisible(midiOutputButton);
    updateMidiOutputButton();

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
        "ARRANGEMENT  8 bars  |  Click empty bars to add; drag PATTERN blocks to move; click a block to remove.",
        juce::dontSendNotification
    );
    arrangementLabel.setFont(juce::Font(juce::FontOptions(12.0f).withStyle("Bold")));
    arrangementLabel.setColour(juce::Label::textColourId, primaryText);
    arrangementTabContent.addAndMakeVisible(arrangementLabel);

    pianoRollLabel.setText(
        "PIANO ROLL  Right-click a note for Chance %",
        juce::dontSendNotification
    );
    pianoRollLabel.setFont(juce::Font(juce::FontOptions(12.0f).withStyle("Bold")));
    pianoRollLabel.setColour(juce::Label::textColourId, primaryText);
    notesTabContent.addAndMakeVisible(pianoRollLabel);

    locationLabel.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    locationLabel.setColour(juce::Label::textColourId, blue);
    locationLabel.setJustificationType(juce::Justification::centredRight);
    notesTabContent.addAndMakeVisible(locationLabel);

    subdivisionLabel.setText("DIVIDE CELL", juce::dontSendNotification);
    subdivisionLabel.setFont(juce::Font(juce::FontOptions(10.0f).withStyle("Bold")));
    subdivisionLabel.setColour(juce::Label::textColourId, secondaryText);
    notesTabContent.addAndMakeVisible(subdivisionLabel);

    for (int count = 2; count <= 16; ++count)
        subdivisionSelector.addItem(juce::String(count) + " equal parts", count);
    subdivisionSelector.setSelectedId(3, juce::dontSendNotification);
    subdivisionSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff222222));
    subdivisionSelector.setColour(juce::ComboBox::textColourId, primaryText);
    subdivisionSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff555555));
    notesTabContent.addAndMakeVisible(subdivisionSelector);

    for (auto* button : {&splitCellButton, &resetCellButton, &deleteNoteButton}) {
        button->setColour(juce::TextButton::buttonColourId, buttonGrey);
        button->setColour(juce::TextButton::textColourOffId, juce::Colour(0xff171717));
        notesTabContent.addAndMakeVisible(*button);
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
    notesTabContent.addAndMakeVisible(offsetLabel);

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
    notesTabContent.addAndMakeVisible(offsetTargetSelector);

    offsetModeSelector.addItem("Cell fraction", 1);
    offsetModeSelector.addItem("Milliseconds", 2);
    offsetModeSelector.setSelectedId(1, juce::dontSendNotification);
    offsetModeSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff222222));
    offsetModeSelector.setColour(juce::ComboBox::textColourId, primaryText);
    offsetModeSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff555555));
    offsetModeSelector.onChange = [this] { applyOffsetControls(); };
    notesTabContent.addAndMakeVisible(offsetModeSelector);

    offsetDirectionSelector.addItem("Early <", 1);
    offsetDirectionSelector.addItem("On grid", 2);
    offsetDirectionSelector.addItem("Late >", 3);
    offsetDirectionSelector.setSelectedId(2, juce::dontSendNotification);
    offsetDirectionSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff222222));
    offsetDirectionSelector.setColour(juce::ComboBox::textColourId, primaryText);
    offsetDirectionSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff555555));
    offsetDirectionSelector.onChange = [this] { applyOffsetControls(); };
    notesTabContent.addAndMakeVisible(offsetDirectionSelector);

    offsetAmountLabel.setText("0", juce::dontSendNotification);
    offsetAmountLabel.setFont(juce::Font(juce::FontOptions(10.0f)));
    offsetAmountLabel.setColour(juce::Label::textColourId, primaryText);
    offsetAmountLabel.setJustificationType(juce::Justification::centred);
    notesTabContent.addAndMakeVisible(offsetAmountLabel);

    offsetAmountSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    offsetAmountSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    offsetAmountSlider.setRange(0, 9, 1);
    offsetAmountSlider.setValue(0, juce::dontSendNotification);
    offsetAmountSlider.setColour(juce::Slider::trackColourId, purple);
    offsetAmountSlider.setColour(juce::Slider::thumbColourId, purple);
    offsetAmountSlider.onValueChange = [this] { applyOffsetControls(); };
    notesTabContent.addAndMakeVisible(offsetAmountSlider);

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
    for (int track = 0; track < PaganAudioProcessor::sequencerTrackCount; ++track) {
        noteTrackTabs.addTab(
            "TRACK " + juce::String(track + 1),
            purple,
            &noteTrackTabContent[static_cast<size_t>(track)],
            false
        );
    }
    noteTrackTabContent[0].addAndMakeVisible(stepGrid);
    noteTrackTabs.setColour(
        juce::TabbedComponent::backgroundColourId,
        panelBackground
    );
    noteTrackTabs.setColour(
        juce::TabbedComponent::outlineColourId,
        juce::Colour(0xff555555)
    );
    noteTrackTabs.getTabbedButtonBar().setColour(
        juce::TabbedButtonBar::tabTextColourId,
        secondaryText
    );
    noteTrackTabs.getTabbedButtonBar().setColour(
        juce::TabbedButtonBar::frontTextColourId,
        primaryText
    );
    noteTrackTabs.getTabbedButtonBar().addChangeListener(this);
    notesTabContent.addAndMakeVisible(noteTrackTabs);
    arrangementTabContent.addAndMakeVisible(arrangementTimeline);
    workspaceTabs.addTab("NOTES", purple, &notesTabContent, false);
    workspaceTabs.addTab("ARRANGEMENT", blue, &arrangementTabContent, false);
    workspaceTabs.setColour(juce::TabbedComponent::backgroundColourId, panelBackground);
    workspaceTabs.setColour(juce::TabbedComponent::outlineColourId, juce::Colour(0xff555555));
    workspaceTabs.getTabbedButtonBar().setColour(
        juce::TabbedButtonBar::tabTextColourId,
        secondaryText
    );
    workspaceTabs.getTabbedButtonBar().setColour(
        juce::TabbedButtonBar::frontTextColourId,
        primaryText
    );
    addAndMakeVisible(workspaceTabs);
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

    refreshSourceControls();
    refreshTuningControls();
    updatePlaybackControls();
    updateHistoryButtons();
    startTimerHz(20);
}

PaganAudioProcessorEditor::~PaganAudioProcessorEditor() {
    stopTimer();
    noteTrackTabs.getTabbedButtonBar().removeChangeListener(this);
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

    auto header = content.removeFromTop(66);
    const bool compactHeader = getWidth() < 960;
    const auto brandFont = juce::Font(juce::FontOptions(
        compactHeader && getWidth() < 840 ? 18.0f : 23.0f
    ).withStyle("Bold"));
    manufacturerLabel.setFont(brandFont);
    titleSeparatorLabel.setFont(brandFont);
    titleLabel.setFont(brandFont);
    const auto manufacturerWidth = juce::roundToInt(
        juce::GlyphArrangement::getStringWidth(brandFont, "DEXTER U.S.") + 4.0f
    );
    const auto separatorWidth = juce::roundToInt(
        juce::GlyphArrangement::getStringWidth(brandFont, "|") + 4.0f
    );
    const auto productWidth = juce::roundToInt(
        juce::GlyphArrangement::getStringWidth(brandFont, "HERETIC SAMPLIER") + 4.0f
    );
    manufacturerLabel.setBounds(header.removeFromLeft(manufacturerWidth));
    header.removeFromLeft(7);
    titleSeparatorLabel.setBounds(header.removeFromLeft(separatorWidth));
    header.removeFromLeft(7);
    titleLabel.setBounds(header.removeFromLeft(productWidth));
    auto toolbar = header.removeFromRight(compactHeader ? 318 : 352);
    auto playColumn = toolbar.removeFromLeft(compactHeader ? 82 : 92);
    playButton.setBounds(playColumn.removeFromTop(39).reduced(0, 1));
    playHintLabel.setBounds(playColumn.removeFromTop(20));
    toolbar.removeFromLeft(compactHeader ? 6 : 8);
    auto toolbarButtons = toolbar.removeFromTop(39);
    undoButton.setBounds(toolbarButtons.removeFromLeft(compactHeader ? 60 : 66).reduced(0, 1));
    toolbarButtons.removeFromLeft(compactHeader ? 6 : 8);
    redoButton.setBounds(toolbarButtons.removeFromLeft(compactHeader ? 60 : 66).reduced(0, 1));
    toolbarButtons.removeFromLeft(compactHeader ? 6 : 8);
    midiOutputButton.setBounds(toolbarButtons.removeFromLeft(compactHeader ? 96 : 104).reduced(0, 1));
    content.removeFromTop(10);

    auto sourceRow = content.removeFromTop(54);
    sourceSelector.setBounds(sourceRow.removeFromLeft(144).reduced(0, 7));
    sourceRow.removeFromLeft(8);
    loadButton.setBounds(sourceRow.removeFromLeft(154).reduced(0, 7));
    sourceRow.removeFromLeft(12);
    auto soundFontInfo = sourceRow;
    pathLabel.setBounds(soundFontInfo.removeFromTop(27));
    statusLabel.setBounds(soundFontInfo.removeFromTop(23));
    content.removeFromTop(8);

    auto sourceModeRow = content.removeFromTop(34);
    if (processor.getAudioSourceMode() == PaganAudioProcessor::AudioSourceMode::SoundFont) {
        presetLabel.setBounds(sourceModeRow.removeFromLeft(126));
        presetSelector.setBounds(sourceModeRow);
    } else {
        wavPlaybackLabel.setBounds(sourceModeRow.removeFromLeft(90));
        sourceModeRow.removeFromLeft(4);
        wavPlaybackSelector.setBounds(sourceModeRow.removeFromLeft(198).reduced(0, 3));
        sourceModeRow.removeFromLeft(8);

        const auto mode = processor.getWavPlaybackMode();
        if (mode == PaganAudioProcessor::WavPlaybackMode::PitchAcrossNotes) {
            wavRootKeyLabel.setBounds(sourceModeRow.removeFromLeft(104));
            wavRootKeySlider.setBounds(sourceModeRow.reduced(0, 3));
        } else if (mode == PaganAudioProcessor::WavPlaybackMode::KeyMapped) {
            removeWavMappingButton.setBounds(sourceModeRow.removeFromRight(84).reduced(0, 3));
            sourceModeRow.removeFromLeft(6);
            editWavMappingButton.setBounds(sourceModeRow.removeFromRight(98).reduced(0, 3));
            sourceModeRow.removeFromLeft(6);
            wavMappingSelector.setBounds(sourceModeRow.reduced(0, 3));
        }
    }
    content.removeFromTop(6);

    auto tuningRow = content.removeFromTop(30);
    tuningLabel.setBounds(tuningRow.removeFromLeft(112));
    loadScaleButton.setBounds(tuningRow.removeFromLeft(92).reduced(0, 3));
    tuningRow.removeFromLeft(6);
    loadKeyboardMapButton.setBounds(tuningRow.removeFromLeft(98).reduced(0, 3));
    tuningRow.removeFromLeft(6);
    clearTuningButton.setBounds(tuningRow.removeFromLeft(108).reduced(0, 3));
    tuningRow.removeFromLeft(10);
    tuningStatusLabel.setBounds(tuningRow);
    content.removeFromTop(8);

    content.removeFromTop(8);
    auto controls = content.removeFromBottom(56);
    playButton.setTooltip("Start or stop the arrangement");
    tempoLabel.setBounds(controls.removeFromLeft(50));
    controls.removeFromLeft(4);
    tempoSlider.setBounds(controls.removeFromLeft(206).reduced(0, 3));
    controls.removeFromLeft(14);
    gainLabel.setBounds(controls.removeFromLeft(52));
    controls.removeFromLeft(4);
    gainSlider.setBounds(controls.reduced(0, 3));

    content.removeFromBottom(10);
    workspaceTabs.setBounds(content);

    auto arrangementContent = arrangementTabContent.getLocalBounds().reduced(10, 8);
    arrangementLabel.setBounds(arrangementContent.removeFromTop(22));
    arrangementContent.removeFromTop(6);
    arrangementTimeline.setBounds(arrangementContent);

    auto noteContent = notesTabContent.getLocalBounds().reduced(8, 8);
    auto rollHeader = noteContent.removeFromTop(22);
    pianoRollLabel.setBounds(rollHeader.removeFromLeft(390));
    locationLabel.setBounds(rollHeader);
    noteContent.removeFromTop(6);

    auto divisionRow = noteContent.removeFromTop(30);
    subdivisionLabel.setBounds(divisionRow.removeFromLeft(88));
    subdivisionSelector.setBounds(divisionRow.removeFromLeft(142).reduced(0, 3));
    divisionRow.removeFromLeft(8);
    splitCellButton.setBounds(divisionRow.removeFromLeft(92).reduced(0, 3));
    divisionRow.removeFromLeft(6);
    resetCellButton.setBounds(divisionRow.removeFromLeft(70).reduced(0, 3));
    divisionRow.removeFromLeft(6);
    deleteNoteButton.setBounds(divisionRow.removeFromLeft(96).reduced(0, 3));
    noteContent.removeFromTop(4);

    auto timingRow = noteContent.removeFromTop(30);
    offsetLabel.setBounds(timingRow.removeFromLeft(88));
    offsetTargetSelector.setBounds(timingRow.removeFromLeft(86).reduced(0, 3));
    timingRow.removeFromLeft(6);
    offsetModeSelector.setBounds(timingRow.removeFromLeft(126).reduced(0, 3));
    timingRow.removeFromLeft(6);
    offsetDirectionSelector.setBounds(timingRow.removeFromLeft(96).reduced(0, 3));
    timingRow.removeFromLeft(6);
    offsetAmountSlider.setBounds(
        timingRow.removeFromLeft(std::max(80, timingRow.getWidth() - 36)).reduced(0, 3)
    );
    offsetAmountLabel.setBounds(timingRow.removeFromLeft(36));
    noteContent.removeFromTop(6);
    noteTrackTabs.setBounds(noteContent);
    if (auto* activeTrackContent =
            noteTrackTabs.getTabContentComponent(noteTrackTabs.getCurrentTabIndex())) {
        activeTrackContent->addAndMakeVisible(stepGrid);
        stepGrid.setBounds(activeTrackContent->getLocalBounds());
    }
}

void PaganAudioProcessorEditor::refreshSourceControls() {
    const bool useWav = processor.getAudioSourceMode() ==
        PaganAudioProcessor::AudioSourceMode::WavSamples;
    const auto wavMode = processor.getWavPlaybackMode();
    const bool isKeyMapped = useWav &&
        wavMode == PaganAudioProcessor::WavPlaybackMode::KeyMapped;
    const bool isPitchMode = useWav &&
        wavMode == PaganAudioProcessor::WavPlaybackMode::PitchAcrossNotes;

    presetLabel.setVisible(!useWav);
    presetSelector.setVisible(!useWav);
    wavPlaybackLabel.setVisible(useWav);
    wavPlaybackSelector.setVisible(useWav);
    wavRootKeyLabel.setVisible(isPitchMode);
    wavRootKeySlider.setVisible(isPitchMode);
    wavMappingSelector.setVisible(isKeyMapped);
    editWavMappingButton.setVisible(isKeyMapped);
    removeWavMappingButton.setVisible(isKeyMapped);
    wavRootKeySlider.setValue(processor.getSingleWavRootKey(), juce::dontSendNotification);

    if (!useWav) {
        loadButton.setButtonText("LOAD SOUNDFONT");
        const auto path = processor.getSoundFontPath();
        pathLabel.setText(
            path.isNotEmpty() ? juce::File(path).getFileName() : "No SoundFont loaded",
            juce::dontSendNotification
        );
        statusLabel.setColour(juce::Label::textColourId, secondaryText);
        statusLabel.setText(
            path.isNotEmpty()
                ? "SoundFont ready. Press Play to start the arrangement."
                : "Drag PATTERN blocks sideways to move; click empty bars to add.",
            juce::dontSendNotification
        );
        refreshWavMappings();
    } else {
        const int sampleCount = processor.getWavSampleZoneCount();
        if (isKeyMapped) {
            loadButton.setButtonText("ADD WAV MAP");
            pathLabel.setText(
                sampleCount == 0
                    ? "No WAV samples mapped"
                    : juce::String(sampleCount) + " WAV sample mapping(s)",
                juce::dontSendNotification
            );
            statusLabel.setText(
                "Add WAVs, then assign each one a non-overlapping MIDI key range and root key.",
                juce::dontSendNotification
            );
        } else {
            loadButton.setButtonText("LOAD WAV");
            const auto info = processor.getWavSampleZoneInfo(0);
            pathLabel.setText(
                info.filePath.isNotEmpty()
                    ? juce::File(info.filePath).getFileName()
                    : "No WAV sample loaded",
                juce::dontSendNotification
            );
            statusLabel.setText(
                isPitchMode
                    ? "Pitch the sample from its root MIDI key across the keyboard."
                    : "Trigger the sample at its recorded pitch; it plays through to the end.",
                juce::dontSendNotification
            );
        }
        refreshWavMappings();
        if (sampleCount > 0 && !processor.hasPlayableSource()) {
            statusLabel.setColour(juce::Label::textColourId, juce::Colour(0xffee7777));
            statusLabel.setText(
                "Saved WAV files are missing or unreadable. Load the samples again.",
                juce::dontSendNotification
            );
        } else {
            statusLabel.setColour(juce::Label::textColourId, secondaryText);
        }
    }
    resized();
}

void PaganAudioProcessorEditor::refreshWavMappings() {
    const int count = processor.getWavSampleZoneCount();
    wavMappingSelector.clear(juce::dontSendNotification);
    for (int index = 0; index < count; ++index)
        wavMappingSelector.addItem(processor.getWavSampleZoneName(index), index + 1);

    if (count > 0) {
        selectedWavMappingIndex = juce::jlimit(0, count - 1, selectedWavMappingIndex);
        wavMappingSelector.setSelectedId(
            selectedWavMappingIndex + 1,
            juce::dontSendNotification
        );
    } else {
        selectedWavMappingIndex = 0;
    }
    wavMappingSelector.setEnabled(count > 0);
    editWavMappingButton.setEnabled(count > 0);
    removeWavMappingButton.setEnabled(count > 0);
}

void PaganAudioProcessorEditor::updateMidiOutputButton() {
    const bool enabled = processor.isSequencerMidiOutputEnabled();
    if (midiOutputButton.getToggleState() != enabled)
        midiOutputButton.setToggleState(enabled, juce::dontSendNotification);
    const juce::String text = enabled ? "MIDI OUT ON" : "MIDI OUT OFF";
    if (midiOutputButton.getButtonText() != text)
        midiOutputButton.setButtonText(text);
}

void PaganAudioProcessorEditor::refreshTuningControls() {
    const auto displayName = processor.getTuningDisplayName();
    tuningStatusLabel.setText(
        processor.getTuningStatusMessage(),
        juce::dontSendNotification
    );
    tuningStatusLabel.setTooltip(displayName);
    tuningStatusLabel.setColour(
        juce::Label::textColourId,
        processor.hasTuningError() ? juce::Colour(0xffee7777) : secondaryText
    );
    loadKeyboardMapButton.setEnabled(processor.hasCustomTuning());
    clearTuningButton.setEnabled(processor.hasCustomTuning());
}

void PaganAudioProcessorEditor::chooseScalaScale() {
    chooser = std::make_unique<juce::FileChooser>(
        "Choose a Scala scale",
        juce::File{},
        "*.scl"
    );
    chooser->launchAsync(
        juce::FileBrowserComponent::openMode |
            juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fileChooser) {
            const auto file = fileChooser.getResult();
            if (file == juce::File{})
                return;
            juce::String errorMessage;
            processor.loadScalaTuning(file, juce::File{}, errorMessage);
            refreshTuningControls();
        }
    );
}

void PaganAudioProcessorEditor::chooseScalaKeyboardMap() {
    if (!processor.hasCustomTuning())
        return;
    chooser = std::make_unique<juce::FileChooser>(
        "Choose a Scala keyboard map",
        juce::File{},
        "*.kbm"
    );
    chooser->launchAsync(
        juce::FileBrowserComponent::openMode |
            juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fileChooser) {
            const auto file = fileChooser.getResult();
            if (file == juce::File{})
                return;
            juce::String errorMessage;
            processor.loadScalaKeyboardMap(file, errorMessage);
            refreshTuningControls();
        }
    );
}

void PaganAudioProcessorEditor::chooseWavSample() {
    chooser = std::make_unique<juce::FileChooser>(
        "Choose a WAV sample",
        juce::File{},
        "*.wav"
    );
    chooser->launchAsync(
        juce::FileBrowserComponent::openMode |
            juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fileChooser) {
            const auto file = fileChooser.getResult();
            if (file == juce::File{})
                return;

            if (processor.getWavPlaybackMode() ==
                PaganAudioProcessor::WavPlaybackMode::KeyMapped) {
                showWavMappingDialog(file, -1);
                return;
            }

            juce::String errorMessage;
            const int rootKey = processor.getSingleWavRootKey();
            if (processor.loadWavSample(file, 0, 127, rootKey, true, errorMessage)) {
                statusLabel.setColour(juce::Label::textColourId, secondaryText);
                refreshSourceControls();
                updatePlaybackControls();
            } else {
                statusLabel.setColour(juce::Label::textColourId, juce::Colour(0xffee7777));
                statusLabel.setText(errorMessage, juce::dontSendNotification);
            }
        }
    );
}

void PaganAudioProcessorEditor::showWavMappingDialog(
    const juce::File& file,
    int zoneIndex
) {
    const bool isNewMapping = zoneIndex < 0;
    int lowKey = 60;
    int highKey = 60;
    int rootKey = 60;
    if (isNewMapping) {
        for (int attempt = 0; attempt < 128; ++attempt) {
            const int candidate = (60 + attempt) % 128;
            bool occupied = false;
            for (int index = 0; index < processor.getWavSampleZoneCount(); ++index) {
                const auto info = processor.getWavSampleZoneInfo(index);
                if (candidate >= info.lowKey && candidate <= info.highKey) {
                    occupied = true;
                    break;
                }
            }
            if (!occupied) {
                lowKey = candidate;
                highKey = candidate;
                rootKey = candidate;
                break;
            }
        }
    } else {
        const auto info = processor.getWavSampleZoneInfo(zoneIndex);
        lowKey = info.lowKey;
        highKey = info.highKey;
        rootKey = info.rootKey;
    }

    auto* alert = new juce::AlertWindow(
        isNewMapping ? "Map WAV to MIDI keys" : "Edit WAV key range",
        "Use inclusive MIDI key numbers from 0 to 127. The root key plays this WAV at its recorded pitch.",
        juce::AlertWindow::NoIcon,
        this
    );
    alert->addTextEditor("lowKey", juce::String(lowKey), "Lowest MIDI key");
    alert->addTextEditor("highKey", juce::String(highKey), "Highest MIDI key");
    alert->addTextEditor("rootKey", juce::String(rootKey), "Root MIDI key");
    alert->addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
    alert->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    alert->setSize(470, 290);

    juce::Component::SafePointer<PaganAudioProcessorEditor> safeThis(this);
    alert->enterModalState(
        true,
        juce::ModalCallbackFunction::create(
            [safeThis, alert, file, zoneIndex, isNewMapping](int result) {
                if (result == 1 && safeThis != nullptr) {
                    const auto readKey = [alert](const juce::String& name) {
                        const auto text = alert->getTextEditorContents(name).trim();
                        if (text.isEmpty() || !text.containsOnly("0123456789"))
                            return -1;
                        return text.getIntValue();
                    };
                    const int low = readKey("lowKey");
                    const int high = readKey("highKey");
                    const int root = readKey("rootKey");
                    juce::String errorMessage;
                    bool succeeded = false;
                    if (low >= 0 && low <= 127 && high >= low && high <= 127 &&
                        root >= 0 && root <= 127) {
                        succeeded = isNewMapping
                            ? safeThis->processor.loadWavSample(
                                file,
                                low,
                                high,
                                root,
                                false,
                                errorMessage
                            )
                            : safeThis->processor.updateWavSampleZone(
                                zoneIndex,
                                low,
                                high,
                                root,
                                errorMessage
                            );
                    } else {
                        errorMessage = "Enter whole-number MIDI keys from 0 to 127 and keep the low key at or below the high key.";
                    }

                    if (succeeded) {
                        safeThis->selectedWavMappingIndex = isNewMapping
                            ? safeThis->processor.getWavSampleZoneCount() - 1
                            : zoneIndex;
                        safeThis->statusLabel.setColour(
                            juce::Label::textColourId,
                            secondaryText
                        );
                        safeThis->refreshSourceControls();
                        safeThis->updatePlaybackControls();
                    } else {
                        safeThis->statusLabel.setColour(
                            juce::Label::textColourId,
                            juce::Colour(0xffee7777)
                        );
                        safeThis->statusLabel.setText(errorMessage, juce::dontSendNotification);
                    }
                }
                delete alert;
            }
        ),
        false
    );
}

void PaganAudioProcessorEditor::editSelectedWavMapping() {
    const int selectedId = wavMappingSelector.getSelectedId();
    if (selectedId > 0)
        showWavMappingDialog({}, selectedId - 1);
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
    const bool hasPlayableSource = processor.hasPlayableSource();
    playButton.setEnabled(hasPlayableSource);
    playButton.setToggleState(processor.isSequencerPlaying(), juce::dontSendNotification);
    playButton.setButtonText(processor.isSequencerPlaying() ? "STOP" : "PLAY");
    playHintLabel.setText(
        hasPlayableSource ? "SOURCE READY" : "LOAD SF2 OR WAV",
        juce::dontSendNotification
    );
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
    if (noteTrackTabs.getCurrentTabIndex() != selectedTrack)
        noteTrackTabs.setCurrentTabIndex(selectedTrack);

    if (auto* trackContent = noteTrackTabs.getTabContentComponent(selectedTrack)) {
        trackContent->addAndMakeVisible(stepGrid);
        stepGrid.setBounds(trackContent->getLocalBounds());
    }
}

void PaganAudioProcessorEditor::changeListenerCallback(juce::ChangeBroadcaster* source) {
    if (source == &noteTrackTabs.getTabbedButtonBar())
        selectTrack(noteTrackTabs.getCurrentTabIndex());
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

void PaganAudioProcessorEditor::updateOffsetControls(
    const PaganAudioProcessor::NoteEventState& note,
    bool selected
) {
    deleteNoteButton.setEnabled(selected);
    locationLabel.setText(stepGrid.getSelectionDescription(), juce::dontSendNotification);
    if (offsetTargetSelector.getSelectedId() == 2) {
        pianoRollLabel.setText(
            "COLUMN MODE | Select a cell; drag headers to resize",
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
        "NOTE MODE  Right-click a note for Chance %",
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
    processor.collectRetiredWavSampleLibraries();
    updatePlaybackControls();
    updateMidiOutputButton();
    arrangementTimeline.repaint();
    stepGrid.repaint();
}
