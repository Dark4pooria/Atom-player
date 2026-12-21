#include "engine/subtitle_gate.h"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <climits>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "core/media_types.h"

namespace atom {

namespace {

// Measured with the engine on a 1080p window. A film has about 2,000 cues and 0.1 MB.
constexpr uint64_t kMaxPictures = 500'000'000;      // subtitles made of pictures: 217 MB, four times a long film, take no time at all
constexpr uint64_t kMaxText = 100'000'000;          // effects for every syllable reach 73 MB (1.1 GB of memory), a large font inside 51 MB
constexpr size_t kMaxLines = 1'500'000;             // that font has 620,000 of them; 1,000,000 lines of text take 0.5 GB
constexpr size_t kMaxLine = 256 * 1024;             // 0.2 s and 0.35 GB; 1 MB takes 1.5 s, 8 MB for ever
constexpr size_t kMaxAtOnce = 5'000;                // 10,000 cues at the same moment stop the picture for 0.3 s, 30,000 for 18 s

constexpr size_t kHead = 80;                        // the times are at the start of a line
constexpr std::string_view kDigits = "0123456789", kSpaces = " \t\v\f";

bool isDigit(char c) { return c >= '0' && c <= '9'; }

bool take(std::string_view& text, std::string_view expected) {
    if (!text.starts_with(expected)) return false;
    text.remove_prefix(expected.size());
    return true;
}

void skip(std::string_view& text, std::string_view characters) {
    text.remove_prefix(std::min(text.find_first_not_of(characters), text.size()));
}

bool takeNumber(std::string_view& text, int& number) {
    constexpr size_t kMaxDigits = 7;
    const size_t digits = std::min(text.find_first_not_of(kDigits), text.size());
    if (digits == 0 || digits > kMaxDigits) return false;
    std::from_chars(text.data(), text.data() + digits, number);
    text.remove_prefix(digits);
    return true;
}

// "0:01:02.50", or the plain number of a frame. What is behind the point counts in `fraction`, as in the engine: ".5" may be 5 ms.
bool takeTime(std::string_view& text, double fraction, double& time) {
    int part = 0;
    time = 0;
    do {
        if (!takeNumber(text, part)) return false;
        time = time * 60 + part;
    } while (take(text, ":"));
    if (!take(text, ".")) return true;
    if (!takeNumber(text, part)) return false;
    time += part * fraction;
    return true;
}

// Finds out how many cues there are at the same moment, whatever the format. The engine reads times in many more ways than
// programs write them: signs, spaces, any number of digits. Cues that are not written in the usual way therefore count as
// being there all the time.
class Timing {
public:
    void read(std::string line) {
        if (line.size() >= kHead) line += "00000000";      // the rest of a number may be missing: now it is too long for one
        if (readFrameMark(line)) return;
        readTimeUnit(line);
        const bool arrow = line.find("-->") != line.npos;
        if (arrow) std::ranges::replace(line, ',', '.');
        std::string_view text = line;
        const bool script = take(text, "Dialogue:");
        if (script) text.remove_prefix(std::min(text.find(',') + 1, text.size()));
        double from, to;
        if (takeCue(text, arrow ? .001 : .01, from, to)) {
            add(from, to);
        } else if (!arrow && !script && takeJacosubCue(line, from, to)) {
            ++jacosub_;
            add(from, to);
        } else if (arrow || script || (startsWithTwoNumbers(line) && !isWaitAndLength(line))) {
            ++unclear_;
        }
    }
    void addUnclear() { ++unclear_; }

    size_t mostAtOnce() {
        std::ranges::sort(begins_);
        std::ranges::sort(ends_);
        size_t most = 0, ended = 0;
        for (size_t begun = 0; begun < begins_.size(); ++begun) {
            while (ends_[ended] < begins_[begun]) ++ended;
            most = std::max(most, begun + 1 - ended);
        }
        return most + unclear_ + (unitDoubtful_ ? jacosub_ : 0);
    }

private:
    void add(double from, double to) {
        begins_.push_back(from);
        ends_.push_back(std::max(from, to));
    }

    // AQTitle: "-->> 1500", the text, "-->> 1600". Every mark ends one cue and begins the next.
    bool readFrameMark(std::string_view line) {
        int frame = 0;
        if (!take(line, "-->> ") || !takeNumber(line, frame) || (!line.empty() && isDigit(line[0]))) return false;
        if (frameMark_) add(*frameMark_, frame);
        frameMark_ = frame;
        return true;
    }

    // JACOsub: "#TIMERES 100" or "#T100" tells how many units a second has, for the whole file wherever it stands.
    void readTimeUnit(std::string_view line) {
        if (line.size() < 2 || line[0] != '#' || (line[1] | 0x20) != 't') return;
        constexpr std::string_view kName = "timeres";
        size_t name = 1;
        while (name < kName.size() && name + 1 < line.size() && (line[name + 1] | 0x20) == kName[name]) ++name;
        line.remove_prefix(1 + (name == kName.size() ? name : 1));
        skip(line, kSpaces);
        int units = 0;
        if (jacosub_ || unclear_ || !takeNumber(line, units) || units == 0) unitDoubtful_ = true;
        else unitsPerSecond_ = units;
    }

    // "0:01:02.15 0:01:04.00 D text" with units behind the point, or "@1865 @1920 D text" in units.
    bool takeJacosubCue(std::string_view text, double& from, double& to) const {
        const auto takeOne = [&](double& time) {
            int units = 0;
            if (!take(text, "@")) return takeTime(text, 1.0 / unitsPerSecond_, time);
            time = takeNumber(text, units) ? static_cast<double>(units) / unitsPerSecond_ : -1;
            return time >= 0;
        };
        if (text.find_first_of(":@") == text.npos || !takeOne(from)) return false;
        skip(text, kSpaces);
        return takeOne(to) && std::max(from, to) * unitsPerSecond_ < INT_MAX;       // beyond that the engine starts at 0 again
    }

    // MPSub: "1.5 3" waits 1.5 s after the end of the cue before and stays for 3 s, so there is never more than one.
    static bool isWaitAndLength(std::string_view text) {
        double wait, length;
        if (!takeTime(text, 1, wait) || !text.starts_with(' ')) return false;
        skip(text, kSpaces);
        if (!takeTime(text, 1, length)) return false;
        skip(text, kSpaces);
        return text.empty();
    }

    // "0:01:02,500 --> 0:01:04,000", "0:01:02.50,0:01:04.00", "{1500}{1600}" and "[15][16]".
    static bool takeCue(std::string_view text, double fraction, double& from, double& to) {
        skip(text, kSpaces);
        const bool frames = take(text, "{") || take(text, "[");
        if (!takeTime(text, fraction, from)) return false;
        skip(text, kSpaces);
        if (frames ? !take(text, "}{") && !take(text, "][") : !take(text, ",") && !take(text, "-->")) return false;
        skip(text, kSpaces);
        return takeTime(text, fraction, to);
    }

    static bool startsWithTwoNumbers(std::string_view text) {
        const bool cut = text.size() >= kHead;          // what is missing may be the second one
        skip(text, " \t\v\f+-@{[");
        if (text.empty() || !isDigit(text[0])) return false;
        skip(text, "0123456789:.");
        skip(text, " \t\v\f+-@{}[],");
        return text.empty() ? cut : isDigit(text[0]);
    }

    std::vector<double> begins_, ends_;
    size_t unclear_ = 0, jacosub_ = 0;
    std::optional<int> frameMark_;
    int unitsPerSecond_ = 30;
    bool unitDoubtful_ = false;
};

// Lyrics: "[00:12.00][00:47.30]Text". The engine keeps a copy of the text for every time in front of it.
class Copies {
public:
    void add(char c) {
        if (!inFront_) return;
        if (c == '[') opened_ = true;
        else if (kSpaces.find(c) == kSpaces.npos && !(opened_ && (isDigit(c) || c == ']' || c == ':' || c == '.' || c == '-'))) inFront_ = false;
        times_ += inFront_ && c == ':';
    }
    bool inFront() const { return inFront_; }
    size_t count() const { return std::max<size_t>(times_, 1); }

private:
    bool inFront_ = true, opened_ = false;
    size_t times_ = 0;
};

class TextCheck {
public:
    explicit TextCheck(SubtitleText used) : used_(used) {}

    bool add(std::string_view piece) {          // false: too long, too many lines or too much text
        for (const char c : piece) {
            if (c == '\n' || c == '\r') {
                if (!endLine()) return false;
                continue;
            }
            if (++length_ > kMaxLine) return false;
            if (!c) continue;                   // half of UTF-16
            if (head_.size() < kHead && (!head_.empty() || kSpaces.find(c) == kSpaces.npos)) head_ += c;
            copies_.add(c);
            repeated_ += !copies_.inFront();
            readTag(c);
        }
        return true;
    }
    bool finish() { return endLine() && timing_.mostAtOnce() <= kMaxAtOnce; }
    SubtitleText used() const { return used_; }

private:
    bool endLine() {
        const size_t more = copies_.count() - 1;
        used_.bytes += length_ + 1 + more * repeated_;
        used_.lines += length_ ? 1 + more : 0;
        timing_.read(head_);
        head_.clear();
        copies_ = {};
        length_ = repeated_ = 0;
        return used_.lines <= kMaxLines && used_.bytes <= kMaxText;
    }

    // RealText: <time begin="0:01:02.5" end="0:01:04"/>, any number of them in a line.
    void readTag(char c) {
        constexpr std::string_view kTag = "<time";
        if (c == '<') tagRead_ = 1;
        else if (tagRead_) tagRead_ = (c | 0x20) == kTag[tagRead_] ? tagRead_ + 1 : 0;
        if (tagRead_ < kTag.size()) return;
        tagRead_ = 0;
        timing_.addUnclear();
    }

    Timing timing_;
    SubtitleText used_;
    std::string head_;
    Copies copies_;
    size_t length_ = 0, repeated_ = 0, tagRead_ = 0;
};

// Blu-ray, DVD and Matroska files. Behind a false signature the engine still finds text, but only up to the first zero.
bool isPictures(std::string_view start) {
    constexpr size_t kMatroskaHead = 2048;
    if (start.starts_with("PG")) return start.size() > 11 && start[10] == 0x16 && start[11] == 0;      // how every picture begins
    if (start.starts_with(std::string_view("\0\0\1\xBA", 4))) return true;
    if (!start.starts_with("\x1A\x45\xDF\xA3")) return false;
    const std::string_view front = start.substr(0, std::min(start.find('\0'), start.size()));
    return front.size() < kMatroskaHead && front.find("START SCRIPT") == front.npos && front.find("FORMAT=") == front.npos;
}

using File = std::unique_ptr<void, decltype(&CloseHandle)>;

}  // namespace

SubtitleCheck checkSubtitle(const std::wstring& path, SubtitleText& used) {
    const HANDLE opened = CreateFileW(longPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                      OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (opened == INVALID_HANDLE_VALUE) return SubtitleCheck::Unreadable;
    const File file(opened, &CloseHandle);
    LARGE_INTEGER size;
    if (!GetFileSizeEx(opened, &size)) return SubtitleCheck::Unreadable;
    if (static_cast<uint64_t>(size.QuadPart) > kMaxPictures) return SubtitleCheck::TooLarge;

    std::vector<char> buffer(1 << 18);
    TextCheck text(used);
    bool first = true;
    for (DWORD read = 1; read; first = false) {
        if (!ReadFile(opened, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) return SubtitleCheck::Unreadable;
        const std::string_view piece(buffer.data(), read);
        if (first && isPictures(piece)) return SubtitleCheck::Fine;
        if (!text.add(piece)) return SubtitleCheck::TooLarge;
    }
    if (!text.finish()) return SubtitleCheck::TooLarge;
    used = text.used();
    return SubtitleCheck::Fine;
}

}  // namespace atom
