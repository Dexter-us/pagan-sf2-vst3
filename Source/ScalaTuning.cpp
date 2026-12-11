// SPDX-License-Identifier: AGPL-3.0-only
#include "ScalaTuning.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#include <utility>

namespace heretic::tuning {
namespace {

constexpr int midiNoteCount = 128;
constexpr int maximumScaleDegrees = 128;
constexpr int maximumKeyboardMapSize = 128;
constexpr double midiZeroFrequencyHz = 8.175798915643707;
constexpr double a4FrequencyHz = 440.0;

struct KeyboardMap {
    int firstNote = 0;
    int lastNote = 127;
    int middleNote = 60;
    int referenceNote = 60;
    int formalOctave = 0;
    double referenceFrequency = 261.6255653005986;
    std::vector<int> degrees;
};

std::string trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::vector<std::string> dataLines(const std::string& text) {
    std::vector<std::string> result;
    std::istringstream input(text);
    std::string line;
    while (std::getline(input, line)) {
        if (line.size() >= 3 &&
            static_cast<unsigned char>(line[0]) == 0xef &&
            static_cast<unsigned char>(line[1]) == 0xbb &&
            static_cast<unsigned char>(line[2]) == 0xbf) {
            line.erase(0, 3);
        }
        const auto comment = line.find('!');
        if (comment != std::string::npos)
            line.resize(comment);
        line = trim(std::move(line));
        if (!line.empty())
            result.push_back(std::move(line));
    }
    return result;
}

bool parseInteger(const std::string& text, int& value) {
    try {
        std::size_t used = 0;
        const int parsed = std::stoi(text, &used);
        if (used != text.size())
            return false;
        value = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

bool parseDouble(const std::string& text, double& value) {
    try {
        std::size_t used = 0;
        const double parsed = std::stod(text, &used);
        if (used != text.size() || !std::isfinite(parsed))
            return false;
        value = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

bool parseInterval(const std::string& text, double& ratio) {
    const auto slash = text.find('/');
    if (slash != std::string::npos) {
        double numerator = 0.0;
        double denominator = 0.0;
        if (!parseDouble(text.substr(0, slash), numerator) ||
            !parseDouble(text.substr(slash + 1), denominator) ||
            numerator <= 0.0 || denominator <= 0.0)
            return false;
        ratio = numerator / denominator;
        return std::isfinite(ratio) && ratio > 1.0;
    }

    const bool isCentValue = text.find('.') != std::string::npos ||
        text.find('e') != std::string::npos ||
        text.find('E') != std::string::npos;
    double interval = 0.0;
    if (!parseDouble(text, interval) || interval <= 0.0)
        return false;
    ratio = isCentValue ? std::exp2(interval / 1200.0) : interval;
    return std::isfinite(ratio) && ratio > 1.0;
}

int floorDivide(int value, int divisor) {
    int quotient = value / divisor;
    const int remainder = value % divisor;
    if (remainder < 0)
        --quotient;
    return quotient;
}

int positiveModulo(int value, int divisor) {
    const int remainder = value % divisor;
    return remainder < 0 ? remainder + divisor : remainder;
}

double equalTemperamentFrequency(int midiNote) {
    return a4FrequencyHz * std::exp2((static_cast<double>(midiNote) - 69.0) / 12.0);
}

bool parseKeyboardMap(
    const std::string& text,
    int scaleDegreeCount,
    KeyboardMap& result,
    std::string& errorMessage
) {
    if (text.empty()) {
        result.formalOctave = scaleDegreeCount;
        result.degrees.resize(static_cast<std::size_t>(scaleDegreeCount));
        for (int degree = 0; degree < scaleDegreeCount; ++degree)
            result.degrees[static_cast<std::size_t>(degree)] = degree;
        return true;
    }

    const auto lines = dataLines(text);
    if (lines.size() < 7) {
        errorMessage = "The .kbm file is missing its seven header values.";
        return false;
    }

    int mapSize = 0;
    if (!parseInteger(lines[0], mapSize) ||
        mapSize < 0 || mapSize > maximumKeyboardMapSize) {
        errorMessage = "The .kbm map size must be from 0 to 128.";
        return false;
    }

    if (!parseInteger(lines[1], result.firstNote) ||
        !parseInteger(lines[2], result.lastNote) ||
        !parseInteger(lines[3], result.middleNote) ||
        !parseInteger(lines[4], result.referenceNote) ||
        !parseDouble(lines[5], result.referenceFrequency) ||
        !parseInteger(lines[6], result.formalOctave)) {
        errorMessage = "The .kbm header contains an invalid number.";
        return false;
    }

    if (result.firstNote < 0 || result.firstNote > 127 ||
        result.lastNote < result.firstNote || result.lastNote > 127 ||
        result.middleNote < 0 || result.middleNote > 127 ||
        result.referenceNote < result.firstNote ||
        result.referenceNote > result.lastNote ||
        result.referenceFrequency <= 0.0 || result.referenceFrequency > 20000.0) {
        errorMessage = "The .kbm key range or reference frequency is outside the supported range.";
        return false;
    }

    if (mapSize == 0) {
        result.formalOctave = scaleDegreeCount;
        result.degrees.resize(static_cast<std::size_t>(scaleDegreeCount));
        for (int degree = 0; degree < scaleDegreeCount; ++degree)
            result.degrees[static_cast<std::size_t>(degree)] = degree;
        return true;
    }

    if (result.formalOctave <= 0 || lines.size() < static_cast<std::size_t>(7 + mapSize)) {
        errorMessage = "The .kbm file has an invalid formal octave or too few map entries.";
        return false;
    }

    result.degrees.reserve(static_cast<std::size_t>(mapSize));
    for (int index = 0; index < mapSize; ++index) {
        const auto entry = lines[static_cast<std::size_t>(7 + index)];
        if (entry == "x" || entry == "X") {
            result.degrees.push_back(std::numeric_limits<int>::min());
            continue;
        }

        int degree = 0;
        if (!parseInteger(entry, degree) || degree < -32768 || degree > 32767) {
            errorMessage = "The .kbm map entries must be scale degrees or x.";
            return false;
        }
        result.degrees.push_back(degree);
    }
    return true;
}

bool degreeForKey(const KeyboardMap& map, int midiNote, int& degree) {
    if (midiNote < map.firstNote || midiNote > map.lastNote || map.degrees.empty())
        return false;

    const int mapSize = static_cast<int>(map.degrees.size());
    const int offset = midiNote - map.middleNote;
    const int period = floorDivide(offset, mapSize);
    const int slot = positiveModulo(offset, mapSize);
    const int mappedDegree = map.degrees[static_cast<std::size_t>(slot)];
    if (mappedDegree == std::numeric_limits<int>::min())
        return false;

    degree = mappedDegree + period * map.formalOctave;
    return true;
}

double ratioForDegree(const std::vector<double>& intervals, int degree) {
    const int scaleSize = static_cast<int>(intervals.size());
    const int periods = floorDivide(degree, scaleSize);
    const int step = positiveModulo(degree, scaleSize);
    const double periodRatio = intervals.back();
    const double withinPeriod = step == 0
        ? 1.0
        : intervals[static_cast<std::size_t>(step - 1)];
    return std::pow(periodRatio, periods) * withinPeriod;
}

std::vector<std::vector<std::uint8_t>> buildMtsMessages(
    const std::array<double, midiNoteCount>& frequencies
) {
    std::vector<std::vector<std::uint8_t>> messages;
    for (int firstNote = 0; firstNote < midiNoteCount; firstNote += 127) {
        const int count = std::min(127, midiNoteCount - firstNote);
        std::vector<std::uint8_t> bytes{
            0xf0, 0x7f, 0x7f, 0x08, 0x02, 0x00, static_cast<std::uint8_t>(count)
        };
        bytes.reserve(static_cast<std::size_t>(8 + count * 4));
        for (int offset = 0; offset < count; ++offset) {
            const int key = firstNote + offset;
            const double frequency = frequencies[static_cast<std::size_t>(key)];
            double midiPitch = frequency > 0.0 && std::isfinite(frequency)
                ? 69.0 + 12.0 * std::log2(frequency / a4FrequencyHz)
                : static_cast<double>(key);
            midiPitch = std::max(0.0, std::min(127.99993896484375, midiPitch));
            int semitone = static_cast<int>(std::floor(midiPitch));
            int fraction = static_cast<int>(std::llround(
                (midiPitch - static_cast<double>(semitone)) * 16384.0
            ));
            if (fraction >= 16384) {
                if (semitone < 127)
                    ++semitone;
                fraction = 0;
            }
            fraction = std::max(0, std::min(16383, fraction));
            bytes.push_back(static_cast<std::uint8_t>(key & 0x7f));
            bytes.push_back(static_cast<std::uint8_t>(semitone & 0x7f));
            bytes.push_back(static_cast<std::uint8_t>((fraction >> 7) & 0x7f));
            bytes.push_back(static_cast<std::uint8_t>(fraction & 0x7f));
        }
        bytes.push_back(0xf7);
        messages.push_back(std::move(bytes));
    }
    return messages;
}

} // namespace

TuningTable makeEqualTemperament() {
    TuningTable result;
    result.name = "12-tone equal temperament";
    result.mapped.fill(true);
    for (int note = 0; note < midiNoteCount; ++note)
        result.frequencyHz[static_cast<std::size_t>(note)] =
            equalTemperamentFrequency(note);
    result.mtsMessages = buildMtsMessages(result.frequencyHz);
    return result;
}

bool parseScala(
    const std::string& scaleText,
    const std::string& keyboardMapText,
    TuningTable& result,
    std::string& errorMessage
) {
    const auto lines = dataLines(scaleText);
    if (lines.size() < 3) {
        errorMessage = "The .scl file must contain a description, degree count, and intervals.";
        return false;
    }

    int degreeCount = 0;
    if (!parseInteger(lines[1], degreeCount) ||
        degreeCount < 1 || degreeCount > maximumScaleDegrees ||
        lines.size() < static_cast<std::size_t>(degreeCount + 2)) {
        errorMessage = "The .scl file must define from 1 to 128 scale intervals.";
        return false;
    }

    std::vector<double> intervals;
    intervals.reserve(static_cast<std::size_t>(degreeCount));
    double previousRatio = 1.0;
    for (int index = 0; index < degreeCount; ++index) {
        std::istringstream intervalLine(lines[static_cast<std::size_t>(index + 2)]);
        std::string intervalText;
        intervalLine >> intervalText;
        double ratio = 0.0;
        if (!parseInterval(intervalText, ratio) || ratio <= previousRatio) {
            errorMessage = "The .scl intervals must be positive and strictly increasing.";
            return false;
        }
        intervals.push_back(ratio);
        previousRatio = ratio;
    }

    KeyboardMap keyboardMap;
    if (!parseKeyboardMap(keyboardMapText, degreeCount, keyboardMap, errorMessage))
        return false;

    int referenceDegree = 0;
    if (!degreeForKey(keyboardMap, keyboardMap.referenceNote, referenceDegree)) {
        errorMessage = "The .kbm reference key is unmapped.";
        return false;
    }

    TuningTable parsed;
    parsed.name = lines[0];
    parsed.isCustom = true;
    parsed.mapped.fill(false);
    for (int key = 0; key < midiNoteCount; ++key) {
        double frequency = equalTemperamentFrequency(key);
        int degree = 0;
        if (degreeForKey(keyboardMap, key, degree)) {
            const double scaleRatio = ratioForDegree(intervals, degree - referenceDegree);
            frequency = keyboardMap.referenceFrequency * scaleRatio;
            parsed.mapped[static_cast<std::size_t>(key)] = true;
        }
        if (!std::isfinite(frequency) || frequency <= 0.0 || frequency > 200000.0) {
            errorMessage = "The tuning maps a MIDI key outside the supported frequency range.";
            return false;
        }
        parsed.frequencyHz[static_cast<std::size_t>(key)] = frequency;
    }
    parsed.mtsMessages = buildMtsMessages(parsed.frequencyHz);
    result = std::move(parsed);
    errorMessage.clear();
    return true;
}

double playbackRateRatio(const TuningTable& table, int midiNote, int rootKey) {
    if (midiNote < 0 || midiNote >= midiNoteCount ||
        rootKey < 0 || rootKey >= midiNoteCount)
        return 1.0;
    const double noteFrequency = table.frequencyHz[static_cast<std::size_t>(midiNote)];
    const double rootFrequency = table.frequencyHz[static_cast<std::size_t>(rootKey)];
    if (!std::isfinite(noteFrequency) || !std::isfinite(rootFrequency) ||
        noteFrequency <= 0.0 || rootFrequency <= 0.0)
        return 1.0;
    return noteFrequency / rootFrequency;
}

} // namespace heretic::tuning
