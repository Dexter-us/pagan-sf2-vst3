// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "PluginProcessor.h"
#include "SequencerGridComponent.h"

class PaganAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                        private juce::Timer {
public:
    explicit PaganAudioProcessorEditor(PaganAudioProcessor&);
    ~PaganAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void chooseSoundFont();
    void refreshPresets();
    void updatePlaybackControls();
    void timerCallback() override;

    PaganAudioProcessor& processor;
    SequencerGridComponent stepGrid;
    juce::TextButton loadButton{"LOAD SOUNDFONT"};
    juce::TextButton playButton{"PLAY"};
    juce::ComboBox presetSelector;
    juce::ComboBox octaveSelector;
    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::Label pathLabel;
    juce::Label statusLabel;
    juce::Label presetLabel;
    juce::Label tempoLabel;
    juce::Label octaveLabel;
    juce::Slider gainSlider;
    juce::Label gainLabel;
    juce::Slider tempoSlider;
    juce::AudioProcessorValueTreeState::SliderAttachment gainAttachment;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PaganAudioProcessorEditor)
};
