// SPDX-License-Identifier: AGPL-3.0-only
#include "ArrangementTimelineComponent.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr int trackHeaderWidth = 104;
constexpr int barHeaderHeight = 26;

const juce::Colour timelineBackground{0xff202020};
const juce::Colour headerBackground{0xff353535};
const juce::Colour lineColour{0xff5b5b5b};
const juce::Colour textColour{0xffeeeeee};
const juce::Colour mutedText{0xffa7a7a7};
const juce::Colour trackColours[] = {
    juce::Colour(0xff795bd2),
    juce::Colour(0xff549bd0),
    juce::Colour(0xffd1a229),
    juce::Colour(0xff5a9c83)
};
}

ArrangementTimelineComponent::ArrangementTimelineComponent(PaganAudioProcessor& audioProcessor)
    : processor(audioProcessor) {}

void ArrangementTimelineComponent::paint(juce::Graphics& graphics) {
    const auto bounds = getLocalBounds();
    graphics.setColour(timelineBackground);
    graphics.fillRoundedRectangle(bounds.toFloat(), 8.0f);

    const auto timeline = getTimelineArea();
    const int barWidth = timeline.getWidth() / PaganAudioProcessor::arrangementBarCount;
    const int trackHeight = timeline.getHeight() / PaganAudioProcessor::sequencerTrackCount;
    const int currentBar = processor.getCurrentArrangementBar();

    graphics.setColour(headerBackground);
    graphics.fillRect(0, 0, getWidth(), barHeaderHeight);
    graphics.setColour(textColour);
    graphics.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    graphics.drawFittedText(
        "TRACK",
        juce::Rectangle<int>(8, 0, trackHeaderWidth - 12, barHeaderHeight),
        juce::Justification::centredLeft,
        1
    );

    for (int bar = 0; bar < PaganAudioProcessor::arrangementBarCount; ++bar) {
        const int x = timeline.getX() + bar * barWidth;
        const auto header = juce::Rectangle<int>(x, 0, barWidth, barHeaderHeight);
        graphics.setColour(bar % 2 == 0 ? textColour : mutedText);
        graphics.drawFittedText(
            juce::String(bar + 1),
            header,
            juce::Justification::centred,
            1
        );
        graphics.setColour(lineColour);
        graphics.fillRect(x, 0, 1, getHeight());
    }

    for (int track = 0; track < PaganAudioProcessor::sequencerTrackCount; ++track) {
        const int y = timeline.getY() + track * trackHeight;
        const auto trackRow = juce::Rectangle<int>(0, y, getWidth(), trackHeight);
        graphics.setColour(track == selectedTrack
            ? juce::Colour(0xff3c3c3c)
            : juce::Colour(0xff2d2d2d));
        graphics.fillRect(trackRow);

        graphics.setColour(trackColours[track]);
        graphics.fillRoundedRectangle(
            juce::Rectangle<float>(8.0f, static_cast<float>(y + trackHeight / 2 - 8), 4.0f, 16.0f),
            2.0f
        );
        graphics.setColour(textColour);
        graphics.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
        graphics.drawFittedText(
            "TRACK " + juce::String(track + 1),
            juce::Rectangle<int>(20, y, trackHeaderWidth - 28, trackHeight),
            juce::Justification::centredLeft,
            1
        );

        for (int bar = 0; bar < PaganAudioProcessor::arrangementBarCount; ++bar) {
            const int x = timeline.getX() + bar * barWidth;
            const auto cell = juce::Rectangle<int>(x + 3, y + 4, barWidth - 6, trackHeight - 8);
            graphics.setColour(juce::Colour(0xff252525));
            graphics.fillRoundedRectangle(cell.toFloat(), 3.0f);

        }

        for (int clipIndex = 0; clipIndex < PaganAudioProcessor::arrangementBarCount; ++clipIndex) {
            if (!processor.isArrangementClipActive(track, clipIndex))
                continue;

            const auto clip = getPatternClipBounds(track, clipIndex);
            graphics.setColour(trackColours[track]);
            graphics.fillRoundedRectangle(clip.toFloat(), 4.0f);
            graphics.setColour(juce::Colour(0x55ffffff));
            graphics.drawRoundedRectangle(clip.toFloat(), 4.0f, 1.0f);
            graphics.setColour(juce::Colour(0xff171717));
            graphics.setFont(juce::Font(juce::FontOptions(10.0f).withStyle("Bold")));
            graphics.drawFittedText(
                "PATTERN",
                clip.reduced(4),
                juce::Justification::centredLeft,
                1
            );
        }

        if (currentBar >= 0 && currentBar < PaganAudioProcessor::arrangementBarCount) {
            const int x = timeline.getX() + currentBar * barWidth;
            const auto currentCell = juce::Rectangle<int>(
                x + 3,
                y + 4,
                barWidth - 6,
                trackHeight - 8
            );
            graphics.setColour(juce::Colour(0xff58a2d8));
            graphics.drawRoundedRectangle(currentCell.toFloat(), 4.0f, 2.0f);
        }

        graphics.setColour(lineColour);
        graphics.fillRect(0, y + trackHeight - 1, getWidth(), 1);
    }

    graphics.setColour(juce::Colour(0x667f7f7f));
    for (int bar = 0; bar <= PaganAudioProcessor::arrangementBarCount; ++bar) {
        const int x = timeline.getX() + bar * barWidth;
        graphics.fillRect(x, barHeaderHeight, 1, getHeight() - barHeaderHeight);
    }

    graphics.setColour(juce::Colour(0xff111111));
    graphics.fillRect(trackHeaderWidth - 1, barHeaderHeight, 1, getHeight() - barHeaderHeight);
}

void ArrangementTimelineComponent::mouseDown(const juce::MouseEvent& event) {
    const int track = getTrackAtY(event.y);
    if (track < 0)
        return;

    setSelectedTrack(track);
    if (trackSelectedCallback)
        trackSelectedCallback(track);

    if (event.x < trackHeaderWidth)
        return;

    const auto timeline = getTimelineArea();
    if (timeline.getWidth() <= 0 || !timeline.contains(event.getPosition()))
        return;

    for (int clipIndex = 0; clipIndex < PaganAudioProcessor::arrangementBarCount; ++clipIndex) {
        if (!processor.isArrangementClipActive(track, clipIndex))
            continue;
        const auto clip = getPatternClipBounds(track, clipIndex);
        if (!clip.contains(event.getPosition()))
            continue;

        pressedClipIndex = clipIndex;
        clipDragStartX = event.x;
        clipDragGrabOffsetX = event.x - clip.getX();
        clipDragMoved = false;
        clipDragEditRecorded = false;
        return;
    }

    const int bar = juce::jlimit(
        0,
        PaganAudioProcessor::arrangementBarCount - 1,
        (event.x - timeline.getX()) * PaganAudioProcessor::arrangementBarCount /
            timeline.getWidth()
    );
    if (bar < 0 || bar >= PaganAudioProcessor::arrangementBarCount)
        return;

    const auto startTick = static_cast<std::int64_t>(bar) *
        PaganAudioProcessor::ticksPerBar;
    if (!processor.canAddArrangementClipAtTick(track, startTick))
        return;
    if (beforeEditCallback)
        beforeEditCallback();
    processor.addArrangementClipAtTick(track, startTick);
    repaint();
}

void ArrangementTimelineComponent::mouseDrag(const juce::MouseEvent& event) {
    if (pressedClipIndex < 0)
        return;

    const int deltaX = event.x - clipDragStartX;
    if (!clipDragMoved && std::abs(deltaX) < 2)
        return;

    clipDragMoved = true;
    if (!clipDragEditRecorded) {
        if (beforeEditCallback)
            beforeEditCallback();
        clipDragEditRecorded = true;
    }

    const auto timeline = getTimelineArea();
    if (timeline.getWidth() <= 0)
        return;

    const int desiredX = event.x - clipDragGrabOffsetX;
    const auto loopTicks = static_cast<std::int64_t>(
        PaganAudioProcessor::arrangementBarCount
    ) * PaganAudioProcessor::ticksPerBar;
    const auto desiredTick = static_cast<std::int64_t>(std::llround(
        static_cast<double>(desiredX - timeline.getX()) *
        static_cast<double>(loopTicks) / static_cast<double>(timeline.getWidth())
    ));
    processor.setArrangementClipStartTick(selectedTrack, pressedClipIndex, desiredTick);
    repaint();
}

void ArrangementTimelineComponent::mouseUp(const juce::MouseEvent&) {
    if (pressedClipIndex >= 0 && !clipDragMoved) {
        if (beforeEditCallback)
            beforeEditCallback();
        processor.setArrangementClipActive(selectedTrack, pressedClipIndex, false);
    }

    pressedClipIndex = -1;
    clipDragMoved = false;
    clipDragEditRecorded = false;
    repaint();
}

void ArrangementTimelineComponent::mouseMove(const juce::MouseEvent& event) {
    const int track = getTrackAtY(event.y);
    if (track < 0) {
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }

    for (int clipIndex = 0; clipIndex < PaganAudioProcessor::arrangementBarCount; ++clipIndex) {
        if (processor.isArrangementClipActive(track, clipIndex) &&
            getPatternClipBounds(track, clipIndex).contains(event.getPosition())) {
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            return;
        }
    }
    setMouseCursor(juce::MouseCursor::NormalCursor);
}

void ArrangementTimelineComponent::setSelectedTrack(int track) {
    selectedTrack = juce::jlimit(0, PaganAudioProcessor::sequencerTrackCount - 1, track);
    repaint();
}

void ArrangementTimelineComponent::setTrackSelectedCallback(TrackSelectedCallback callback) {
    trackSelectedCallback = std::move(callback);
}

void ArrangementTimelineComponent::setBeforeEditCallback(BeforeEditCallback callback) {
    beforeEditCallback = std::move(callback);
}

juce::Rectangle<int> ArrangementTimelineComponent::getTimelineArea() const {
    return getLocalBounds().withTrimmedLeft(trackHeaderWidth).withTrimmedTop(barHeaderHeight);
}

juce::Rectangle<int> ArrangementTimelineComponent::getPatternClipBounds(
    int track,
    int clipIndex
) const {
    const auto timeline = getTimelineArea();
    const int trackHeight = timeline.getHeight() / PaganAudioProcessor::sequencerTrackCount;
    const auto loopTicks = static_cast<std::int64_t>(
        PaganAudioProcessor::arrangementBarCount
    ) * PaganAudioProcessor::ticksPerBar;
    const auto startTick = processor.getArrangementClipStartTick(track, clipIndex);
    const int x = timeline.getX() + juce::roundToInt(
        static_cast<double>(startTick) * static_cast<double>(timeline.getWidth()) /
        static_cast<double>(loopTicks)
    );
    const int width = juce::roundToInt(
        static_cast<double>(PaganAudioProcessor::ticksPerBar) *
        static_cast<double>(timeline.getWidth()) /
        static_cast<double>(loopTicks)
    );
    const int y = timeline.getY() + track * trackHeight;
    return juce::Rectangle<int>(x + 3, y + 4, std::max(1, width - 6), trackHeight - 8);
}

int ArrangementTimelineComponent::getTrackAtY(int y) const {
    const auto timeline = getTimelineArea();
    if (y < timeline.getY() || y >= timeline.getBottom())
        return -1;

    const int trackHeight = timeline.getHeight() / PaganAudioProcessor::sequencerTrackCount;
    if (trackHeight <= 0)
        return -1;

    const int track = (y - timeline.getY()) / trackHeight;
    return track >= 0 && track < PaganAudioProcessor::sequencerTrackCount ? track : -1;
}
