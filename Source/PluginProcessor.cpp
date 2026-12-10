// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <algorithm>

struct PaganAudioProcessor::SynthEngine {
    fluid_settings_t* settings = nullptr;
    fluid_synth_t* synth = nullptr;
    int soundFontId = FLUID_FAILED;
    std::vector<PaganPreset> presets;

    ~SynthEngine() {
        if (synth != nullptr)
            delete_fluid_synth(synth);
        if (settings != nullptr)
            delete_fluid_settings(settings);
    }
};

PaganAudioProcessor::PaganAudioProcessor()
    : AudioProcessor(BusesProperties().withOutput(
          "Output",
          juce::AudioChannelSet::stereo(),
          true)),
      parameters(*this, nullptr, juce::Identifier("PaganState"), createParameterLayout()) {}

PaganAudioProcessor::~PaganAudioProcessor() = default;

juce::AudioProcessorValueTreeState::ParameterLayout PaganAudioProcessor::createParameterLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"outputGain", 1},
        "Output",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f),
        0.75f
    ));
    return layout;
}

const juce::String PaganAudioProcessor::getName() const { return "Pagan SF2"; }
bool PaganAudioProcessor::acceptsMidi() const { return true; }
bool PaganAudioProcessor::producesMidi() const { return false; }
bool PaganAudioProcessor::isMidiEffect() const { return false; }
double PaganAudioProcessor::getTailLengthSeconds() const { return 8.0; }
bool PaganAudioProcessor::hasEditor() const { return true; }

int PaganAudioProcessor::getNumPrograms() {
    const juce::ScopedLock lock(engineLock);
    return static_cast<int>(engine ? engine->presets.size() : 0);
}

int PaganAudioProcessor::getCurrentProgram() {
    const juce::ScopedLock lock(engineLock);
    return selectedPreset;
}

void PaganAudioProcessor::setCurrentProgram(int index) { selectPreset(index); }

const juce::String PaganAudioProcessor::getProgramName(int index) {
    const auto presets = getPresets();
    if (index < 0 || index >= static_cast<int>(presets.size()))
        return {};
    return presets[static_cast<size_t>(index)].name;
}

void PaganAudioProcessor::changeProgramName(int, const juce::String&) {}

bool PaganAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto output = layouts.getMainOutputChannelSet();
    return output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo();
}

void PaganAudioProcessor::prepareToPlay(double newSampleRate, int samplesPerBlock) {
    sampleRate.store(std::max(8000, static_cast<int>(newSampleRate)));
    monoScratch.resize(static_cast<size_t>(std::max(1, samplesPerBlock)));

    juce::String path;
    int bank = 0;
    int program = 0;
    {
        const juce::ScopedLock lock(engineLock);
        path = soundFontPath;
        if (engine != nullptr && selectedPreset >= 0 && selectedPreset < static_cast<int>(engine->presets.size())) {
            const auto& preset = engine->presets[static_cast<size_t>(selectedPreset)];
            bank = preset.bank;
            program = preset.program;
        }
    }

    if (path.isNotEmpty())
        restoreSoundFont(path, bank, program);
}

void PaganAudioProcessor::releaseResources() {}

void PaganAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        buffer.clear(channel, 0, buffer.getNumSamples());

    {
        const juce::ScopedLock lock(engineLock);
        if (engine == nullptr || engine->synth == nullptr) {
            midiMessages.clear();
            return;
        }

        int renderedThrough = 0;
        for (const auto metadata : midiMessages) {
            const int eventFrame = juce::jlimit(0, buffer.getNumSamples(), metadata.samplePosition);
            if (eventFrame > renderedThrough)
                renderFrames(buffer, renderedThrough, eventFrame - renderedThrough);

            dispatchMidi(metadata.getMessage());
            renderedThrough = eventFrame;
        }

        if (renderedThrough < buffer.getNumSamples())
            renderFrames(buffer, renderedThrough, buffer.getNumSamples() - renderedThrough);
    }

    midiMessages.clear();
    if (const auto* gain = parameters.getRawParameterValue("outputGain"))
        buffer.applyGain(gain->load());
}

void PaganAudioProcessor::renderFrames(juce::AudioBuffer<float>& buffer, int startFrame, int frameCount) {
    if (frameCount <= 0 || engine == nullptr || engine->synth == nullptr)
        return;

    if (buffer.getNumChannels() >= 2) {
        fluid_synth_write_float(
            engine->synth,
            frameCount,
            buffer.getWritePointer(0, startFrame),
            0,
            1,
            buffer.getWritePointer(1, startFrame),
            0,
            1
        );
        return;
    }

    if (monoScratch.empty())
        return;

    int rendered = 0;
    while (rendered < frameCount) {
        const int chunkSize = std::min(
            frameCount - rendered,
            static_cast<int>(monoScratch.size())
        );
        auto* mono = buffer.getWritePointer(0, startFrame + rendered);
        auto* right = monoScratch.data();
        fluid_synth_write_float(engine->synth, chunkSize, mono, 0, 1, right, 0, 1);
        for (int frame = 0; frame < chunkSize; ++frame)
            mono[frame] = (mono[frame] + right[frame]) * 0.5f;
        rendered += chunkSize;
    }
}

void PaganAudioProcessor::dispatchMidi(const juce::MidiMessage& message) {
    if (message.isNoteOn()) {
        fluid_synth_noteon(
            engine->synth,
            message.getChannel() - 1,
            message.getNoteNumber(),
            juce::roundToInt(message.getFloatVelocity() * 127.0f)
        );
    } else if (message.isNoteOff()) {
        fluid_synth_noteoff(engine->synth, message.getChannel() - 1, message.getNoteNumber());
    } else if (message.isController()) {
        fluid_synth_cc(
            engine->synth,
            message.getChannel() - 1,
            message.getControllerNumber(),
            message.getControllerValue()
        );
    } else if (message.isProgramChange()) {
        const int channel = message.getChannel() - 1;
        const auto preset = fluid_synth_get_channel_preset(engine->synth, channel);
        const int bank = preset != nullptr ? fluid_preset_get_banknum(preset) : 0;
        fluid_synth_program_select(engine->synth, channel, engine->soundFontId, bank, message.getProgramChangeNumber());
    } else if (message.isPitchWheel()) {
        fluid_synth_pitch_bend(
            engine->synth,
            message.getChannel() - 1,
            message.getPitchWheelValue()
        );
    } else if (message.isAftertouch()) {
        fluid_synth_key_pressure(
            engine->synth,
            message.getChannel() - 1,
            message.getNoteNumber(),
            message.getAfterTouchValue()
        );
    } else if (message.isChannelPressure()) {
        fluid_synth_channel_pressure(
            engine->synth,
            message.getChannel() - 1,
            message.getChannelPressureValue()
        );
    }
}

std::unique_ptr<PaganAudioProcessor::SynthEngine> PaganAudioProcessor::createEngine(
    const juce::File& file,
    double currentSampleRate,
    juce::String& errorMessage
) {
    auto result = std::make_unique<SynthEngine>();
    result->settings = new_fluid_settings();
    if (result->settings == nullptr) {
        errorMessage = "FluidSynth could not create settings.";
        return nullptr;
    }

    fluid_settings_setnum(result->settings, "synth.sample-rate", currentSampleRate);
    fluid_settings_setnum(result->settings, "synth.gain", 0.7);
    fluid_settings_setint(result->settings, "synth.polyphony", 256);
    fluid_settings_setint(result->settings, "synth.reverb.active", 1);
    fluid_settings_setint(result->settings, "synth.chorus.active", 1);

    result->synth = new_fluid_synth(result->settings);
    if (result->synth == nullptr) {
        errorMessage = "FluidSynth could not start the synthesizer.";
        return nullptr;
    }

    result->soundFontId = fluid_synth_sfload(
        result->synth,
        file.getFullPathName().toRawUTF8(),
        1
    );
    if (result->soundFontId == FLUID_FAILED) {
        errorMessage = "FluidSynth could not load this SF2 file.";
        return nullptr;
    }

    auto* soundFont = fluid_synth_get_sfont_by_id(result->synth, result->soundFontId);
    if (soundFont == nullptr) {
        errorMessage = "The SF2 loaded but its preset list could not be read.";
        return nullptr;
    }

    fluid_sfont_iteration_start(soundFont);
    while (auto* preset = fluid_sfont_iteration_next(soundFont)) {
        result->presets.push_back({
            juce::String(fluid_preset_get_name(preset)),
            fluid_preset_get_banknum(preset),
            fluid_preset_get_num(preset)
        });
    }

    std::sort(result->presets.begin(), result->presets.end(), [](const auto& left, const auto& right) {
        if (left.bank != right.bank)
            return left.bank < right.bank;
        return left.program < right.program;
    });

    if (result->presets.empty()) {
        errorMessage = "This SF2 file contains no playable presets.";
        return nullptr;
    }

    for (int channel = 0; channel < 16; ++channel) {
        const auto& first = result->presets.front();
        fluid_synth_program_select(result->synth, channel, result->soundFontId, first.bank, first.program);
    }

    errorMessage.clear();
    return result;
}

bool PaganAudioProcessor::loadSoundFont(const juce::File& file, juce::String& errorMessage) {
    if (!file.existsAsFile() || !file.hasFileExtension("sf2")) {
        errorMessage = "Choose an existing .sf2 file.";
        return false;
    }

    auto nextEngine = createEngine(file, sampleRate.load(), errorMessage);
    if (nextEngine == nullptr)
        return false;

    std::unique_ptr<SynthEngine> previousEngine;
    {
        const juce::ScopedLock lock(engineLock);
        previousEngine = std::move(engine);
        engine = std::move(nextEngine);
        soundFontPath = file.getFullPathName();
        selectedPreset = 0;
    }
    return true;
}

juce::String PaganAudioProcessor::getSoundFontPath() const {
    const juce::ScopedLock lock(engineLock);
    return soundFontPath;
}

std::vector<PaganPreset> PaganAudioProcessor::getPresets() const {
    const juce::ScopedLock lock(engineLock);
    return engine != nullptr ? engine->presets : std::vector<PaganPreset>{};
}

int PaganAudioProcessor::getCurrentPreset() const {
    const juce::ScopedLock lock(engineLock);
    return selectedPreset;
}

void PaganAudioProcessor::selectPresetLocked(int index) {
    if (engine == nullptr || engine->presets.empty() || index < 0 || index >= static_cast<int>(engine->presets.size()))
        return;

    selectedPreset = index;
    const auto& preset = engine->presets[static_cast<size_t>(index)];
    for (int channel = 0; channel < 16; ++channel)
        fluid_synth_program_select(engine->synth, channel, engine->soundFontId, preset.bank, preset.program);
}

void PaganAudioProcessor::selectPreset(int index) {
    const juce::ScopedLock lock(engineLock);
    selectPresetLocked(index);
}

juce::AudioProcessorValueTreeState& PaganAudioProcessor::getParameters() { return parameters; }

void PaganAudioProcessor::getStateInformation(juce::MemoryBlock& destinationData) {
    auto state = parameters.copyState();
    const juce::ScopedLock lock(engineLock);
    state.setProperty("soundFontPath", soundFontPath, nullptr);
    if (engine != nullptr && selectedPreset >= 0 && selectedPreset < static_cast<int>(engine->presets.size())) {
        const auto& preset = engine->presets[static_cast<size_t>(selectedPreset)];
        state.setProperty("soundFontBank", preset.bank, nullptr);
        state.setProperty("soundFontProgram", preset.program, nullptr);
    }

    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destinationData);
}

void PaganAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes)) {
        auto state = juce::ValueTree::fromXml(*xml);
        if (state.isValid()) {
            const auto path = state.getProperty("soundFontPath").toString();
            const int bank = static_cast<int>(state.getProperty("soundFontBank", 0));
            const int program = static_cast<int>(state.getProperty("soundFontProgram", 0));
            parameters.replaceState(state);
            if (path.isNotEmpty())
                restoreSoundFont(path, bank, program);
        }
    }
}

void PaganAudioProcessor::restoreSoundFont(const juce::String& path, int bank, int program) {
    const juce::File file(path);
    if (!file.existsAsFile())
        return;

    juce::String errorMessage;
    auto nextEngine = createEngine(file, sampleRate.load(), errorMessage);
    if (nextEngine == nullptr)
        return;

    std::unique_ptr<SynthEngine> previousEngine;
    {
        const juce::ScopedLock lock(engineLock);
        previousEngine = std::move(engine);
        engine = std::move(nextEngine);
        soundFontPath = path;
        selectedPreset = 0;
        for (size_t index = 0; index < engine->presets.size(); ++index) {
            const auto& preset = engine->presets[index];
            if (preset.bank == bank && preset.program == program) {
                selectedPreset = static_cast<int>(index);
                break;
            }
        }
        selectPresetLocked(selectedPreset);
    }
}

juce::AudioProcessorEditor* PaganAudioProcessor::createEditor() {
    return new PaganAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new PaganAudioProcessor();
}
