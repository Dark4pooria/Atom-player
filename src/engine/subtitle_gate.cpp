#include "engine/subtitle_gate.h"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <memory>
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

bool take(std::string_view& text, std::string_view expected) {
    if (!text.starts_with(expected)) return false;
    text.remove_prefix(expected.size());
    return true;
}

void skipSpaces(std::string_view& text) {
    while (take(text, " ")) {}
}

// "0:01:02.50", or the plain number of a frame.
bool takeTime(std::string_view& text, double& time) {
    time = 0;
    do {
        double part;
        if (text.empty() || text[0] < '0' || text[0] > '9') return false;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), part, std::chars_format::fixed);
        if (error != std::errc()) return false;
        text.remove_prefix(end - text.data());
        time = time * 60 + part;
    } while (take(text, ":"));
    return true;
}

// Collects when cues begin and end, whatever the format: "0:01:02,500 --> 0:01:04,000", "Dialogue: 0,0:01:02.50,0:01:04.00,"
// "0:01:02.50,0:01:04.00", "{1500}{1600}" and "[15][16]".
class Timing {
public:
    void read(std::string line) {
        if (line.find("-->") != line.npos) std::ranges::replace(line, ',', '.');
        std::string_view text = line;
        skipSpaces(text);
        if (take(text, "Dialogue:")) text.remove_prefix(std::min(text.find(',') + 1, text.size()));
        skipSpaces(text);
        const bool frames = take(text, "{") || take(text, "[");
        double from, to;
        if (!takeTime(text, from)) return;
        skipSpaces(text);
        if (frames ? !take(text, "}{") && !take(text, "][") : !take(text, ",") && !take(text, "-->")) return;
        skipSpaces(text);
        if (!takeTime(text, to)) return;
        begins_.push_back(from);
        ends_.push_back(std::max(from, to));
    }

    size_t mostAtOnce() {
        std::ranges::sort(begins_);
        std::ranges::sort(ends_);
        size_t most = 0, ended = 0;
        for (size_t begun = 0; begun < begins_.size(); ++begun) {
            while (ends_[ended] < begins_[begun]) ++ended;
            most = std::max(most, begun + 1 - ended);
        }
        return most;
    }

private:
    std::vector<double> begins_, ends_;
};

class TextCheck {
public:
    bool add(std::string_view piece) {          // false: too long or too many lines
        for (const char c : piece) {
            if (c == '\n' || c == '\r') {
                if (!endLine()) return false;
            } else {
                if (++length_ > kMaxLine) return false;
                if (c && head_.size() < kHead) head_ += c;      // without the zeros of UTF-16
            }
        }
        return true;
    }
    bool finish() { return endLine() && timing_.mostAtOnce() <= kMaxAtOnce; }

private:
    bool endLine() {
        lines_ += length_ > 0;
        timing_.read(head_);
        head_.clear();
        length_ = 0;
        return lines_ <= kMaxLines;
    }

    Timing timing_;
    std::string head_;
    size_t lines_ = 0, length_ = 0;
};

bool isPictures(std::string_view start) {       // Blu-ray, DVD and Matroska files
    return start.starts_with("PG") || start.starts_with(std::string_view("\0\0\1\xBA", 4)) || start.starts_with("\x1A\x45\xDF\xA3");
}

using File = std::unique_ptr<void, decltype(&CloseHandle)>;

}  // namespace

SubtitleCheck checkSubtitle(const std::wstring& path) {
    const HANDLE opened = CreateFileW(longPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                      OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (opened == INVALID_HANDLE_VALUE) return SubtitleCheck::Unreadable;
    const File file(opened, &CloseHandle);
    LARGE_INTEGER size;
    if (!GetFileSizeEx(opened, &size)) return SubtitleCheck::Unreadable;
    if (static_cast<uint64_t>(size.QuadPart) > kMaxPictures) return SubtitleCheck::TooLarge;

    std::vector<char> buffer(1 << 18);
    TextCheck text;
    uint64_t total = 0;
    for (DWORD read = 1; read;) {
        if (!ReadFile(opened, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) return SubtitleCheck::Unreadable;
        const std::string_view piece(buffer.data(), read);
        if (total == 0 && isPictures(piece)) return SubtitleCheck::Fine;
        total += read;
        if (total > kMaxText || !text.add(piece)) return SubtitleCheck::TooLarge;
    }
    return text.finish() ? SubtitleCheck::Fine : SubtitleCheck::TooLarge;
}

}  // namespace atom
