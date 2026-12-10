// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "PluginProcessor.h"

class PaganAudioProcessorEditor final : public juce::AudioProcessorEditor {
public:
    explicit PaganAudioProcessorEditor(PaganAudioProcessor&);
    ~PaganAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void chooseSoundFont();
    void refreshPresets();

    PaganAudioProcessor& processor;
    juce::TextButton loadButton{"Load SF2"};
    juce::ComboBox presetSelector;
    juce::Label titleLabel;
    juce::Label pathLabel;
    juce::Label statusLabel;
    juce::Slider gainSlider;
    juce::Label gainLabel;
    juce::AudioProcessorValueTreeState::SliderAttachment gainAttachment;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PaganAudioProcessorEditor)
};
