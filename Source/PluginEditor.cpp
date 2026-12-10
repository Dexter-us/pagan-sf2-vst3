// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginEditor.h"

namespace {
const juce::Colour pageBackground{0xff0c1016};
const juce::Colour panelBackground{0xff151c26};
const juce::Colour primaryText{0xfff1f4f7};
const juce::Colour secondaryText{0xffa1aab6};
const juce::Colour mint{0xff55d6b0};
}

PaganAudioProcessorEditor::PaganAudioProcessorEditor(PaganAudioProcessor& audioProcessor)
    : AudioProcessorEditor(&audioProcessor),
      processor(audioProcessor),
      stepGrid(audioProcessor),
      gainAttachment(processor.getParameters(), "outputGain", gainSlider) {
    setSize(980, 720);
    setResizable(true, true);
    setResizeLimits(780, 610, 1280, 1000);

    titleLabel.setText("PAGAN  /  SF2 SEQUENCER", juce::dontSendNotification);
    titleLabel.setFont(juce::Font(juce::FontOptions(25.0f).withStyle("Bold")));
    titleLabel.setColour(juce::Label::textColourId, primaryText);
    addAndMakeVisible(titleLabel);

    subtitleLabel.setText(
        "16-step note pattern  •  synced to your DAW transport",
        juce::dontSendNotification
    );
    subtitleLabel.setFont(juce::Font(juce::FontOptions(13.0f)));
    subtitleLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(subtitleLabel);

    loadButton.onClick = [this] { chooseSoundFont(); };
    loadButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff245c51));
    loadButton.setColour(juce::TextButton::textColourOffId, primaryText);
    loadButton.setColour(juce::TextButton::textColourOnId, primaryText);
    addAndMakeVisible(loadButton);

    pathLabel.setText("No SoundFont loaded", juce::dontSendNotification);
    pathLabel.setFont(juce::Font(juce::FontOptions(14.0f).withStyle("Bold")));
    pathLabel.setColour(juce::Label::textColourId, primaryText);
    pathLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(pathLabel);

    statusLabel.setText(
        "Load an SF2 bank, edit the pattern, then press Play.",
        juce::dontSendNotification
    );
    statusLabel.setFont(juce::Font(juce::FontOptions(12.0f)));
    statusLabel.setColour(juce::Label::textColourId, mint);
    statusLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(statusLabel);

    presetLabel.setText("PRESET", juce::dontSendNotification);
    presetLabel.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    presetLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(presetLabel);

    presetSelector.setTextWhenNothingSelected("Load a SoundFont to choose a preset");
    presetSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff202936));
    presetSelector.setColour(juce::ComboBox::textColourId, primaryText);
    presetSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff343e4b));
    presetSelector.onChange = [this] {
        const int selectedId = presetSelector.getSelectedId();
        if (selectedId > 0)
            processor.selectPreset(selectedId - 1);
    };
    addAndMakeVisible(presetSelector);

    playButton.setClickingTogglesState(true);
    playButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff202936));
    playButton.setColour(juce::TextButton::buttonOnColourId, mint);
    playButton.setColour(juce::TextButton::textColourOffId, primaryText);
    playButton.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff0c1714));
    playButton.onClick = [this] {
        processor.setSequencerPlaying(playButton.getToggleState());
        updatePlaybackControls();
    };
    addAndMakeVisible(playButton);

    tempoLabel.setText("TEMPO", juce::dontSendNotification);
    tempoLabel.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    tempoLabel.setColour(juce::Label::textColourId, secondaryText);
    addAndMakeVisible(tempoLabel);

    tempoSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    tempoSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 24);
    tempoSlider.setRange(40, 240, 1);
    tempoSlider.setValue(processor.getSequencerTempo(), juce::dontSendNotification);
    tempoSlider.setTextValueSuffix(" BPM");
    tempoSlider.setColour(juce::Slider::trackColourId, mint);
    tempoSlider.setColour(juce::Slider::thumbColourId, mint);
    tempoSlider.setColour(juce::Slider::textBoxTextColourId, primaryText);
    tempoSlider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xff202936));
    tempoSlider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colour(0xff343e4b));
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
    octaveSelector.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff202936));
    octaveSelector.setColour(juce::ComboBox::textColourId, primaryText);
    octaveSelector.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff343e4b));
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
    gainSlider.setColour(juce::Slider::trackColourId, mint);
    gainSlider.setColour(juce::Slider::thumbColourId, mint);
    gainSlider.setColour(juce::Slider::textBoxTextColourId, primaryText);
    gainSlider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xff202936));
    gainSlider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colour(0xff343e4b));
    addAndMakeVisible(gainSlider);

    addAndMakeVisible(stepGrid);

    const auto loadedPath = processor.getSoundFontPath();
    if (loadedPath.isNotEmpty()) {
        pathLabel.setText(juce::File(loadedPath).getFileName(), juce::dontSendNotification);
        statusLabel.setText(
            "Press Play; host tempo and position sync while running. Stop the DAW to use this tempo.",
            juce::dontSendNotification
        );
        refreshPresets();
    }

    updatePlaybackControls();
    startTimerHz(20);
}

PaganAudioProcessorEditor::~PaganAudioProcessorEditor() {
    stopTimer();
}

void PaganAudioProcessorEditor::paint(juce::Graphics& graphics) {
    graphics.fillAll(pageBackground);
    const auto panel = getLocalBounds().toFloat().reduced(10.0f);
    graphics.setColour(panelBackground);
    graphics.fillRoundedRectangle(panel, 18.0f);
    graphics.setColour(juce::Colour(0xff26303d));
    graphics.drawRoundedRectangle(panel, 18.0f, 1.0f);
}

void PaganAudioProcessorEditor::resized() {
    auto content = getLocalBounds().reduced(28, 24);

    auto header = content.removeFromTop(58);
    titleLabel.setBounds(header.removeFromTop(34));
    subtitleLabel.setBounds(header);
    content.removeFromTop(12);

    auto soundFontRow = content.removeFromTop(60);
    loadButton.setBounds(soundFontRow.removeFromLeft(174).reduced(0, 8));
    soundFontRow.removeFromLeft(16);
    auto soundFontInfo = soundFontRow;
    pathLabel.setBounds(soundFontInfo.removeFromTop(28));
    statusLabel.setBounds(soundFontInfo.removeFromTop(24));
    content.removeFromTop(10);

    auto presetRow = content.removeFromTop(38);
    presetLabel.setBounds(presetRow.removeFromLeft(84));
    presetSelector.setBounds(presetRow);
    content.removeFromTop(12);

    auto controls = content.removeFromBottom(54);
    playButton.setBounds(controls.removeFromLeft(92).reduced(0, 5));
    controls.removeFromLeft(12);
    tempoLabel.setBounds(controls.removeFromLeft(48));
    controls.removeFromLeft(4);
    tempoSlider.setBounds(controls.removeFromLeft(196).reduced(0, 4));
    controls.removeFromLeft(14);
    octaveLabel.setBounds(controls.removeFromLeft(40));
    controls.removeFromLeft(4);
    octaveSelector.setBounds(controls.removeFromLeft(72).reduced(0, 7));
    controls.removeFromLeft(14);
    gainLabel.setBounds(controls.removeFromLeft(52));
    controls.removeFromLeft(4);
    gainSlider.setBounds(controls.reduced(0, 4));

    content.removeFromBottom(12);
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

            statusLabel.setColour(juce::Label::textColourId, mint);
            statusLabel.setText("Loading SoundFont…", juce::dontSendNotification);
            juce::String errorMessage;
            if (processor.loadSoundFont(file, errorMessage)) {
                pathLabel.setText(file.getFileName(), juce::dontSendNotification);
                statusLabel.setText(
                    "SoundFont ready. Press Play to start the pattern.",
                    juce::dontSendNotification
                );
                refreshPresets();
            } else {
                statusLabel.setColour(juce::Label::textColourId, juce::Colour(0xfff08282));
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

void PaganAudioProcessorEditor::timerCallback() {
    updatePlaybackControls();
    stepGrid.repaint();
}
