// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "PluginProcessor.h"

class SequencerGridComponent final : public juce::Component {
public:
    explicit SequencerGridComponent(PaganAudioProcessor& audioProcessor);

    void paint(juce::Graphics& graphics) override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    juce::Rectangle<int> getGridArea() const;
    juce::String getNoteNameForRow(int row) const;

    PaganAudioProcessor& processor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SequencerGridComponent)
};
