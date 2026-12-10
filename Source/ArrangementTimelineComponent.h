// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "PluginProcessor.h"

#include <functional>

class ArrangementTimelineComponent final : public juce::Component {
public:
    using TrackSelectedCallback = std::function<void(int)>;
    using BeforeEditCallback = std::function<void()>;

    explicit ArrangementTimelineComponent(PaganAudioProcessor& audioProcessor);

    void paint(juce::Graphics& graphics) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void setSelectedTrack(int track);
    void setTrackSelectedCallback(TrackSelectedCallback callback);
    void setBeforeEditCallback(BeforeEditCallback callback);

private:
    juce::Rectangle<int> getTimelineArea() const;
    int getTrackAtY(int y) const;

    PaganAudioProcessor& processor;
    int selectedTrack = 0;
    TrackSelectedCallback trackSelectedCallback;
    BeforeEditCallback beforeEditCallback;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ArrangementTimelineComponent)
};
