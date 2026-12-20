// Volume boost + equalizer as an mpv audio filter chain. Pure logic.
#pragma once
#include <array>
#include <string>
#include <vector>

namespace atom {

inline constexpr int kEqBands = 10;
inline constexpr std::array<int, kEqBands> kEqFrequencies{60, 170, 310, 600, 1000, 3000, 6000, 12000, 14000, 16000};
inline constexpr int kMaxVolume = 200;          // percent
inline constexpr double kEqRangeDb = 20.0;      // sliders go from -20 to +20 dB

struct AudioSettings {
    int volume = 100;                           // 0..200
    bool eqEnabled = false;
    double preampDb = 0;
    std::array<double, kEqBands> bandsDb{};
    bool operator==(const AudioSettings&) const = default;
};

struct EqPreset { const wchar_t* name; double preampDb; std::array<double, kEqBands> bandsDb; };
const std::vector<EqPreset>& eqPresets();       // first is L"Flat"

int engineVolume(const AudioSettings&);         // value for mpv's "volume": min(volume, 100)
// Linear gain applied before the limiter: (volume/100)^3 above 100 %, times the preamp when the equalizer is on.
double boostGain(const AudioSettings&);
bool needsChain(const AudioSettings&);          // volume > 100 or equalizer on

struct FilterCommand { std::string target, command, argument; };   // af-command atom <command> <argument> <target>

// Full "af" value, label @atom, instances equalizer@b0..b9 and alimiter@lim. Numbers always use '.' decimals.
std::string buildChain(const AudioSettings&);
// Live updates from one setting to another once the chain is installed (empty if nothing changed).
std::vector<FilterCommand> chainUpdates(const AudioSettings& from, const AudioSettings& to);

}  // namespace atom
