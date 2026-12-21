#include "engine/engine_options.h"

#include <algorithm>
#include <cmath>

namespace atom {

namespace {

constexpr EngineOption kRequired[] = {
    {"access-references", "no"},                        // playlists, archives, linked files, disc folders
    {"demuxer-lavf-o", "protocol_whitelist=[file]"},    // the same inside FFmpeg; strictFormats() replaces it
};

constexpr EngineOption kOptions[] = {
    // Nothing that can be scripted, configured from outside or remote-controlled.
    {"config", "no"},
    {"load-scripts", "no"},
    {"ytdl", "no"},
    {"osc", "no"},
    {"load-console", "no"},
    {"load-stats-overlay", "no"},
    {"load-select", "no"},
    {"load-commands", "no"},
    {"load-positioning", "no"},
    {"load-context-menu", "no"},
    {"load-auto-profiles", "no"},
    {"input-ipc-server", ""},
    {"input-ipc-client", ""},
    {"curl-enabled", "no"},
    {"clipboard-backends", ""},
    {"terminal", "no"},
    {"input-terminal", "no"},

    // No other file than the one that was opened.
    {"autocreate-playlist", "no"},
    {"load-unsafe-playlists", "no"},
    {"cover-art-auto", "no"},
    {"audio-file-auto", "no"},
    {"ordered-chapters", "no"},
    {"use-filedir-conf", "no"},                         // "film.mkv.conf" beside the film
    {"resume-playback", "no"},

    // Nothing about opened files is written to disk.
    {"save-position-on-quit", "no"},
    {"save-watch-history", "no"},
    {"cache-on-disk", "no"},

    // Colour profiles inside media files: one more parser for hostile data, no use for films.
    {"use-embedded-icc-profile", "no"},
    {"icc-cache", "no"},

    // The window belongs to Atom Player: no input, no buttons, no media keys.
    {"input-default-bindings", "no"},
    {"input-builtin-bindings", "no"},
    {"input-builtin-dragging", "no"},
    {"input-builtin-drag-and-drop", "no"},
    {"input-vo-keyboard", "no"},
    {"input-cursor", "no"},
    {"input-media-keys", "no"},
    {"media-controls", "no"},
    {"drag-and-drop", "no"},
    {"cursor-autohide", "no"},
    {"taskbar-progress", "no"},
    {"focus-on", "never"},
    {"title", "Atom Player"},                           // default: the name of the file

    // Playback.
    {"idle", "yes"},
    {"force-window", "yes"},
    {"keep-open", "always"},
    {"keep-open-pause", "no"},
    {"audio-display", "no"},                            // cover art: the program shows its own screen for sound files
    {"audio-client-name", "Atom Player"},
    {"audio-fallback-to-null", "yes"},                  // no sound device must not stop the picture
    {"stop-screensaver", "yes"},
    {"sub-auto", "no"},                                 // the player finds them itself and checks them first
    {"sub-codepage", "auto"},

    // Picture. "fast" alone shimmers when a large film is shown in a small window; hermite with correct downscaling
    // fixes that for next to nothing. Peak detection tone-maps HDR right even if the file states its brightness wrongly.
    {"vo", "gpu-next,gpu"},
    {"gpu-api", "d3d11,opengl"},                        // Direct3D falls back to software rendering by itself
    {"gpu-context", "d3d11,win"},                       // "auto" crashes this engine when it gets to OpenGL
    {"hwdec", "auto-safe"},                             // the player sets it again for every file
    {"hwdec-threads", "1"},                             // the default 4 only costs 70 MB more at 4K
    {"vd-lavc-o", "max_pixels=70000000"},               // 8192 x 8192, as some 360 degree films have; larger ones take 10 GB
    {"profile", "fast"},
    {"scale", "spline36"},
    {"cscale", "bilinear"},
    {"dscale", "hermite"},
    {"correct-downscaling", "yes"},
    {"dither", "ordered"},
    {"hdr-compute-peak", "yes"},
    {"background", "color"},                            // default: a chequerboard behind transparent video
    {"background-color", "#FF000000"},

    // Read-ahead is one second for local files; these limits only matter on network shares.
    {"demuxer-max-bytes", "100MiB"},
    {"demuxer-max-back-bytes", "32MiB"},

    // Messages on the picture: top left, light text on a translucent dark box. Their size comes from messageStyle().
    {"osd-level", "1"},
    {"osd-bar", "no"},
    {"osd-on-seek", "no"},
    {"osd-font", "Segoe UI"},
    {"osd-scale-by-window", "no"},                      // it would make them too small to read in a small window
    {"osd-color", "#FFF2F2F2"},
    {"osd-border-style", "background-box"},
    {"osd-back-color", "#B3181818"},
    {"osd-outline-size", "0"},
    {"sub-font", "Segoe UI"},
};

// Demuxers that open what a file names (lists, streams, scripts), that are no files at all (screen, camera), or whose cues
// subtitle_gate.cpp does not count: rare kinds of subtitles, which the engine knows by their content whatever they are called.
constexpr std::string_view kRefusedFormats[] = {
    "concat", "dash", "hls", "imf", "image2", "rtp", "rtsp", "sap", "sdp", "webm_dash_manifest", "avisynth", "vapoursynth",
    "dshow", "gdigrab", "lavfi", "openal", "vfwcap",
    "subviewer1", "tedcaptions",
};

}  // namespace

std::span<const EngineOption> requiredOptions() { return kRequired; }
std::span<const EngineOption> engineOptions() { return kOptions; }

double messageSize(int pictureHeight, double monitorScale) {
    const double height = pictureHeight, readable = 24 * monitorScale;     // 18 for the letters, a little more than in the menus
    return std::max(height / 24, std::clamp(height / 6, readable / 2, readable));       // less only in the preview beside the list
}

std::vector<std::pair<const char*, std::string>> messageStyle(double size) {
    const auto part = [size](double of) { return std::to_string(std::max(1L, std::lround(size * of))); };
    return {{"osd-font-size", part(1)}, {"osd-shadow-offset", part(0.3)},   // the margin of the box around the text
            {"osd-margin-x", part(0.93)}, {"osd-margin-y", part(0.87)}};
}

std::string strictFormats(std::string_view formats) {
    std::string allowed;
    while (!formats.empty()) {
        const size_t end = std::min(formats.find(','), formats.size());
        const std::string_view name = formats.substr(0, end);
        if (std::ranges::find(kRefusedFormats, name) == std::end(kRefusedFormats))
            allowed.append(allowed.empty() ? "" : ",").append(name);
        formats.remove_prefix(std::min(end + 1, formats.size()));
    }
    return "protocol_whitelist=[file],format_whitelist=[" + allowed + "]";
}

}  // namespace atom
