// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace heretic::tuning {

struct TuningTable {
    std::array<double, 128> frequencyHz{};
    std::array<bool, 128> mapped{};
    std::string name;
    std::vector<std::vector<std::uint8_t>> mtsMessages;
    bool isCustom = false;
};

TuningTable makeEqualTemperament();

bool parseScala(
    const std::string& scaleText,
    const std::string& keyboardMapText,
    TuningTable& result,
    std::string& errorMessage
);

double playbackRateRatio(const TuningTable& table, int midiNote, int rootKey);

} // namespace heretic::tuning
