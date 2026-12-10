// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "PluginProcessor.h"

#include <functional>

class SequencerGridComponent final : public juce::Component {
public:
    using BeforeEditCallback = std::function<void()>;

    explicit SequencerGridComponent(PaganAudioProcessor& audioProcessor);

    void paint(juce::Graphics& graphics) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void setSelectedTrack(int track);
    void setBeforeEditCallback(BeforeEditCallback callback);

private:
    juce::Rectangle<int> getGridArea() const;
    juce::String getNoteNameForRow(int row) const;

    PaganAudioProcessor& processor;
    int selectedTrack = 0;
    BeforeEditCallback beforeEditCallback;
    int editingRow = -1;
    int editingStartStep = -1;
    bool resizingNote = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SequencerGridComponent)
};
