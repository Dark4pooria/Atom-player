#include "core/audio_chain.h"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace atom {

namespace {

// Width of each band in octaves, fitted so that equal sliders give a nearly flat curve: the bands lie unevenly and
// with one common width the top three would add up to more than twice their setting.
constexpr std::array<double, kEqBands> kWidths{1.6, 0.75, 0.55, 0.55, 0.85, 1.2, 1.1, 0.3, 0.2, 0.2};

// The 16 kHz band needs a sample rate above 32 kHz; at 32 kHz it turns any sound into full-scale noise. Files with a
// lower rate are resampled, others pass unchanged. FFmpeg only agrees on a rate if both ends of the chain name the list.
constexpr const char* kSafeRates = "aformat=sample_rates=44100|48000|88200|96000|176400|192000";

// The limiter accepts 1/64 to 64.
constexpr double kMinGain = 1.0 / 64, kMaxGain = 64;

constexpr const char* kLimiter = "alimiter@lim";
std::string bandName(int band) { return "equalizer@b" + std::to_string(band); }

// At most four decimals and always a point, whatever the locale.
std::string number(double value) {
    char buffer[64];
    const double rounded = std::round(value * 1e4) / 1e4 + 0.0;   // + 0.0 turns -0 into 0
    const auto end = std::to_chars(buffer, buffer + sizeof buffer, rounded, std::chars_format::fixed).ptr;
    return {buffer, end};
}

double bandGain(const AudioSettings& audio, int band) {
    return audio.eqEnabled ? std::clamp(audio.bandsDb[band], -kEqRangeDb, kEqRangeDb) : 0.0;
}

}  // namespace

const std::vector<EqPreset>& eqPresets() {
    // The preamp takes back most of the boost, so switching presets does not change the loudness much.
    static const std::vector<EqPreset> presets{
        {L"Flat",            0, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {L"Bass boost",     -5, {8, 7, 5, 2, 0, 0, 0, 0, 0, 0}},
        {L"Treble boost",   -5, {0, 0, 0, 0, 0, 2, 5, 7, 8, 8}},
        {L"Bass and treble", -5, {7, 6, 3, 0, -1, 1, 4, 6, 7, 7}},
        {L"Classical",      -3, {4, 3, 2, 1, 0, 0, 1, 3, 4, 4}},
        {L"Club",           -4, {3, 5, 5, 3, 2, 2, 2, 1, 0, 0}},
        {L"Dance",          -5, {7, 6, 3, 0, 0, -2, 1, 3, 4, 4}},
        {L"Dialogue",       -4, {-6, -4, -1, 2, 4, 6, 3, 0, -2, -3}},
        {L"Headphones",     -4, {4, 5, 2, -1, -1, 1, 3, 5, 6, 6}},
        {L"Jazz",           -3, {3, 2, 1, 2, -1, -1, 1, 3, 4, 4}},
        {L"Large hall",     -4, {6, 6, 4, 3, 0, -3, -3, -2, 0, 0}},
        {L"Late night",      0, {-8, -6, -3, 0, 2, 3, 1, -2, -4, -5}},
        {L"Live",           -3, {-3, 0, 2, 4, 4, 4, 3, 2, 2, 2}},
        {L"Pop",            -3, {-1, 2, 4, 5, 3, 0, -1, -1, 0, 0}},
        {L"Rock",           -5, {6, 4, 1, -2, -2, 2, 5, 7, 7, 7}},
        {L"Soft",           -3, {3, 1, 0, -1, 0, 2, 3, 4, 5, 5}},
        {L"Techno",         -5, {7, 5, 1, -3, -2, 1, 5, 6, 6, 5}},
    };
    return presets;
}

int engineVolume(const AudioSettings& audio) { return std::clamp(audio.volume, 0, 100); }

double boostGain(const AudioSettings& audio) {
    const double boost = std::clamp(audio.volume, 100, kMaxVolume) / 100.0;
    const double preampDb = audio.eqEnabled ? std::clamp(audio.preampDb, -kEqRangeDb, kEqRangeDb) : 0.0;
    return std::clamp(boost * boost * boost * std::pow(10.0, preampDb / 20), kMinGain, kMaxGain);
}

bool needsChain(const AudioSettings& audio) { return audio.volume > 100 || audio.eqEnabled; }

std::string buildChain(const AudioSettings& audio) {
    std::string chain = std::string("@atom:lavfi=[") + kSafeRates;
    for (int band = 0; band < kEqBands; ++band)
        chain += "," + bandName(band) + "=f=" + std::to_string(kEqFrequencies[band]) + ":t=o:w=" + number(kWidths[band]) +
                 ":g=" + number(bandGain(audio, band));
    return chain + "," + kLimiter + "=level_in=" + number(boostGain(audio)) + ":limit=0.95:level=0," + kSafeRates + "]";
}

std::vector<FilterCommand> chainUpdates(const AudioSettings& from, const AudioSettings& to) {
    std::vector<FilterCommand> updates;
    for (int band = 0; band < kEqBands; ++band)
        if (std::string gain = number(bandGain(to, band)); gain != number(bandGain(from, band)))
            updates.push_back({bandName(band), "g", std::move(gain)});
    if (std::string gain = number(boostGain(to)); gain != number(boostGain(from)))
        updates.push_back({kLimiter, "level_in", std::move(gain)});
    return updates;
}

}  // namespace atom
