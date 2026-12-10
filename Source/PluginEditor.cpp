// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginEditor.h"

PaganAudioProcessorEditor::PaganAudioProcessorEditor(PaganAudioProcessor& audioProcessor)
    : AudioProcessorEditor(&audioProcessor),
      processor(audioProcessor),
      gainAttachment(processor.getParameters(), "outputGain", gainSlider) {
    setSize(520, 250);

    titleLabel.setText("Pagan SF2", juce::dontSendNotification);
    titleLabel.setFont(juce::Font(juce::FontOptions(23.0f).withStyle("Bold")));
    titleLabel.setColour(juce::Label::textColourId, juce::Colour(0xfff3f0e7));
    addAndMakeVisible(titleLabel);

    loadButton.onClick = [this] { chooseSoundFont(); };
    addAndMakeVisible(loadButton);

    presetSelector.setTextWhenNothingSelected("Load a SoundFont to choose a preset");
    presetSelector.onChange = [this] {
        const int selectedId = presetSelector.getSelectedId();
        if (selectedId > 0)
            processor.selectPreset(selectedId - 1);
    };
    addAndMakeVisible(presetSelector);

    pathLabel.setText("No SoundFont loaded", juce::dontSendNotification);
    pathLabel.setColour(juce::Label::textColourId, juce::Colour(0xffb7b9c2));
    pathLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(pathLabel);

    statusLabel.setText("Load an SF2 file to start playing.", juce::dontSendNotification);
    statusLabel.setColour(juce::Label::textColourId, juce::Colour(0xff83c9a8));
    addAndMakeVisible(statusLabel);

    gainLabel.setText("Output", juce::dontSendNotification);
    gainLabel.setColour(juce::Label::textColourId, juce::Colour(0xffd4d0c6));
    addAndMakeVisible(gainLabel);

    gainSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    gainSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 68, 24);
    gainSlider.setRange(0.0, 1.0, 0.001);
    addAndMakeVisible(gainSlider);

    const auto loadedPath = processor.getSoundFontPath();
    if (loadedPath.isNotEmpty()) {
        pathLabel.setText(juce::File(loadedPath).getFileName(), juce::dontSendNotification);
        statusLabel.setText("SoundFont loaded. Send MIDI notes from your DAW.", juce::dontSendNotification);
        refreshPresets();
    }
}

PaganAudioProcessorEditor::~PaganAudioProcessorEditor() = default;

void PaganAudioProcessorEditor::paint(juce::Graphics& graphics) {
    graphics.fillAll(juce::Colour(0xff171a20));
    graphics.setColour(juce::Colour(0xff272d36));
    graphics.fillRoundedRectangle(getLocalBounds().toFloat().reduced(12.0f), 12.0f);
    graphics.setColour(juce::Colour(0xff303845));
    graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(12.0f), 12.0f, 1.0f);
}

void PaganAudioProcessorEditor::resized() {
    auto bounds = getLocalBounds().reduced(28, 24);
    titleLabel.setBounds(bounds.removeFromTop(38));
    bounds.removeFromTop(10);
    loadButton.setBounds(bounds.removeFromTop(34).removeFromLeft(130));
    bounds.removeFromTop(8);
    pathLabel.setBounds(bounds.removeFromTop(24));
    bounds.removeFromTop(10);
    presetSelector.setBounds(bounds.removeFromTop(34));
    bounds.removeFromTop(12);
    auto gainRow = bounds.removeFromTop(32);
    gainLabel.setBounds(gainRow.removeFromLeft(72));
    gainSlider.setBounds(gainRow);
    bounds.removeFromTop(8);
    statusLabel.setBounds(bounds.removeFromTop(22));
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

            statusLabel.setText("Loading SoundFont…", juce::dontSendNotification);
            juce::String errorMessage;
            if (processor.loadSoundFont(file, errorMessage)) {
                pathLabel.setText(file.getFileName(), juce::dontSendNotification);
                statusLabel.setText("SoundFont loaded. Send MIDI notes from your DAW.", juce::dontSendNotification);
                refreshPresets();
            } else {
                statusLabel.setText(errorMessage, juce::dontSendNotification);
            }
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

    if (!presets.empty())
        presetSelector.setSelectedId(processor.getCurrentPreset() + 1, juce::dontSendNotification);
}
