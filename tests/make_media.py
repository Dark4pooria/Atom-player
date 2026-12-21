"""Generates the test clips and media.json. Usage: python tests/make_media.py <outdir> [-k filter]

Every clip shows FFmpeg's moving test picture with the burned-in time and, where it is wide enough, the frame number as
a row of black and white cells (tests/e2e/oracle.py). Each new clip is decoded once with FFmpeg and compared with what
was asked for, so media.json holds checked facts. Clips that exist and were made by the same recipe are kept.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tests" / "e2e"))
import oracle  # noqa: E402
from image import Image  # noqa: E402

FFMPEG = ROOT / "tools" / "ffmpeg" / "bin" / "ffmpeg.exe"
FFPROBE = FFMPEG.with_name("ffprobe.exe")
QUIET = subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS   # somebody is using this PC
MIN_CODE_WIDTH = 256
USUAL_SECONDS = 24      # room for a skip of 10 s there and back
FONT = r"C\:/Windows/Fonts/consola.ttf"

X264 = "libx264 -preset veryfast -pix_fmt yuv420p"
X265 = "libx265 -preset ultrafast -pix_fmt {} -x265-params log-level=error"
HDR10 = (":hdr10=1:repeat-headers=1:colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc:max-cll=1000,400"
         ":master-display=G(13250,34500)B(7500,3000)R(34000,16000)WP(15635,16450)L(10000000,1)")
HLG = ":repeat-headers=1:colorprim=bt2020:transfer=arib-std-b67:colormatrix=bt2020nc"


@dataclass
class Clip:
    """One file to encode. video and audio are encoder names with their options; a tuple lists fallbacks."""
    name: str
    video: str | tuple[str, ...] | None = X264
    audio: str | None = "aac"
    size: tuple[int, int] = (640, 360)
    fps: str = "30"
    seconds: float = USUAL_SECONDS
    channels: int = 2
    rate: int = 48000
    filters: str = ""                   # appended to the picture chain
    source: str = "testsrc2"            # or a colour name
    options: str = ""                   # output options
    cover: bool = False
    code: bool | None = None            # frame number cells; default: when wide enough
    facts: dict = field(default_factory=dict)   # what differs from the obvious

    @property
    def coded(self) -> bool:
        return bool(self.video) and (self.size[0] >= MIN_CODE_WIDTH if self.code is None else self.code)


# ---------------------------------------------------------------------------------------------------- what to make

def matrix() -> list[Clip]:
    cif, pal = (352, 288), (720, 576)
    small = dict(size=(320, 240))      # for codecs that hardly compress
    x265 = X265.format
    vp9 = "libvpx-vp9 -deadline realtime -cpu-used 8 -b:v 800k -pix_fmt "
    vp8 = "libvpx -deadline realtime -cpu-used 8 -b:v 800k -pix_fmt "
    alpha = dict(filters="format=yuva420p,colorchannelmixer=aa=0.6", facts={"alpha": True})
    av1 = "libsvtav1 -preset 10 -crf 40"
    return [
        # H.264 in every container that carries it
        Clip("h264_aac.mp4"), Clip("h264_aac.mov"), Clip("h264_aac.m4v"), Clip("h264_aac.flv"), Clip("h264_aac.f4v"), Clip("h264_aac.3gp"),
        Clip("h264_mp3.mkv", audio="libmp3lame"), Clip("h264_mp3.avi", audio="libmp3lame"), Clip("h264_ac3.ts", audio="ac3"),
        Clip("h264_dts.m2ts", audio="dca -strict -2", options="-mpegts_m2ts_mode 1"),
        Clip("h264-baseline_aac.mp4", X264 + " -profile:v baseline"),
        Clip("h264-interlaced_ac3.ts", X264 + " -flags +ildct+ilme -x264-params tff=1", "ac3", pal, "25", filters="setfield=tff"),
        Clip("h264-interlaced-1080i_ac3.ts", X264 + " -flags +ildct+ilme -x264-params tff=1", "ac3", (1920, 1080), "30000/1001", filters="setfield=tff"),
        Clip("h264-23976_ac3.mkv", audio="ac3", fps="24000/1001"),
        Clip("h264-10bit_flac.mkv", "libx264 -preset veryfast -pix_fmt yuv420p10le", "flac"),
        Clip("h264-422-10bit_pcm.mov", "libx264 -preset veryfast -pix_fmt yuv422p10le", "pcm_s24le"),
        Clip("h264-422-10bit_pcm.mxf", "libx264 -preset veryfast -pix_fmt yuv422p10le -g 1", "pcm_s24le", (1280, 720), "25"),
        Clip("h264-444_aac.mp4", "libx264 -preset veryfast -pix_fmt yuv444p"),
        Clip("h264-rgb_flac.mkv", "libx264rgb -preset veryfast", "flac"),
        # HEVC, VVC, AV1
        Clip("hevc_aac.mp4", x265("yuv420p"), options="-tag:v hvc1"), Clip("hevc_ac3.ts", x265("yuv420p"), "ac3"),
        Clip("hevc-10bit_eac3.mkv", x265("yuv420p10le"), "eac3"), Clip("hevc-12bit_flac.mkv", x265("yuv420p12le"), "flac"),
        Clip("hevc-422-10bit_pcm.mov", x265("yuv422p10le"), "pcm_s24le", options="-tag:v hvc1"), Clip("hevc-444_flac.mkv", x265("yuv444p"), "flac"),
        Clip("hevc-hdr10_eac3.mkv", x265("yuv420p10le") + HDR10, "eac3", (1280, 720), facts={"hdr": "hdr10"}),
        Clip("hevc-hlg_aac.mp4", x265("yuv420p10le") + HLG, size=(1280, 720), options="-tag:v hvc1", facts={"hdr": "hlg"}),
        Clip("vvc_aac.mp4", "libvvenc -preset faster -qp 34 -pix_fmt yuv420p10le"),
        Clip("av1_opus.webm", av1, "libopus"), Clip("av1_aac.mp4", av1), Clip("av1-10bit_opus.mkv", av1 + " -pix_fmt yuv420p10le", "libopus"),
        # VP8, VP9, Theora
        Clip("vp8_vorbis.webm", vp8 + "yuv420p", "libvorbis"), Clip("vp9_opus.webm", vp9 + "yuv420p", "libopus"),
        Clip("vp9-10bit_opus.mkv", vp9 + "yuv420p10le -profile:v 2", "libopus"),
        Clip("vp8-alpha_vorbis.webm", vp8 + "yuva420p -auto-alt-ref 0", "libvorbis", **alpha),
        Clip("vp9-alpha_opus.webm", vp9 + "yuva420p -auto-alt-ref 0", "libopus", **alpha),
        Clip("theora_vorbis.ogv", "libtheora -q:v 6", "libvorbis"),
        # MPEG family
        Clip("mpeg1_mp2.mpg", "mpeg1video -b:v 1500k", "mp2", cif, "25"),
        Clip("mpeg2_ac3.mpg", "mpeg2video -b:v 3M", "ac3", pal, "25"),
        Clip("mpeg2-interlaced_ac3.vob", "mpeg2video -b:v 4M -flags +ildct+ilme", "ac3", pal, "25", filters="setfield=tff", options="-f vob"),
        Clip("mpeg2_mp2.ts", "mpeg2video -b:v 3M", "mp2", pal, "25"),
        Clip("mpeg2-422_pcm.mxf", "mpeg2video -b:v 10M -pix_fmt yuv422p", "pcm_s16le", (1280, 720), "25"),
        Clip("mpeg4_aac.mp4", "mpeg4 -q:v 5"), Clip("mpeg4_amr.3gp", "mpeg4 -q:v 5", "libopencore_amrnb", cif, channels=1, rate=8000),
        Clip("xvid_mp3.avi", "libxvid -q:v 5", "libmp3lame"), Clip("divx-tag_mp3.avi", "mpeg4 -q:v 5 -tag:v DX50", "libmp3lame"),
        Clip("h263_amr.3gp", "h263 -q:v 5", "libopencore_amrnb", cif, "30000/1001", channels=1, rate=8000),
        # Microsoft, Flash, Real
        Clip("msmpeg4v3_mp3.avi", "msmpeg4 -q:v 5", "libmp3lame"), Clip("msmpeg4v2_mp3.avi", "msmpeg4v2 -q:v 5", "libmp3lame"),
        Clip("wmv1_wmav1.asf", "wmv1 -q:v 5", "wmav1"), Clip("wmv2_wmav2.wmv", "wmv2 -q:v 5", "wmav2"),
        Clip("msvideo1_pcm.avi", "msvideo1", "pcm_u8", **small), Clip("flv1_mp3.flv", "flv -q:v 5", "libmp3lame", rate=44100),
        Clip("rv10_ac3.rm", "rv10 -q:v 5", "ac3", cif), Clip("rv20_ac3.rm", "rv20 -q:v 5", "ac3", cif),
        # Editing and legacy codecs
        Clip("prores422_pcm.mov", "prores_ks -profile:v 2 -pix_fmt yuv422p10le", "pcm_s16le"),
        Clip("prores4444_pcm.mov", "prores_ks -profile:v 4 -pix_fmt yuva444p10le", "pcm_s24le"),
        Clip("dnxhd_pcm.mov", "dnxhd -b:v 36M -pix_fmt yuv422p", "pcm_s16le", (1920, 1080), "25"),
        Clip("dnxhr_pcm.mxf", "dnxhd -profile:v dnxhr_sq -pix_fmt yuv422p", "pcm_s16le", (1280, 720), "25"),
        Clip("dnxhr_pcm.mov", "dnxhd -profile:v dnxhr_lb -pix_fmt yuv422p", "pcm_s16le"),
        Clip("cineform_pcm.mov", "cfhd -pix_fmt yuv422p10le", "pcm_s24le"), Clip("hap_pcm.mov", "hap", "pcm_s16le"),
        Clip("v210_pcm.mov", "v210 -pix_fmt yuv422p10le", "pcm_s24le", **small),
        Clip("dv_pcm.dv", "dvvideo -pix_fmt yuv420p", "pcm_s16le", pal, "25", filters="setsar=16/15"),
        Clip("jpeg2000_pcm.mxf", "jpeg2000 -q:v 8 -pix_fmt yuv422p", "pcm_s16le", fps="25"),
        Clip("mjpeg_pcm.avi", "mjpeg -q:v 4 -pix_fmt yuvj420p", "pcm_s16le"), Clip("mjpeg_pcm.mov", "mjpeg -q:v 4 -pix_fmt yuvj422p", "pcm_s16be"),
        Clip("ffv1_flac.mkv", "ffv1", "flac", **small), Clip("ffv1-10bit_flac.mkv", "ffv1 -pix_fmt yuv422p10le", "flac", **small),
        Clip("huffyuv_pcm.avi", "huffyuv", "pcm_s16le", **small), Clip("utvideo_pcm.avi", "utvideo -pix_fmt yuv420p", "pcm_s16le", **small),
        Clip("rawvideo_pcm.avi", "rawvideo -pix_fmt yuv420p", "pcm_s16le", **small),
        Clip("rawvideo_pcm.nut", "rawvideo -pix_fmt yuv420p", "pcm_s16le", **small),
        Clip("rawvideo.y4m", "wrapped_avframe -pix_fmt yuv420p", None, **small, options="-f yuv4mpegpipe"),
        Clip("cinepak_pcm.avi", "cinepak", "pcm_s16le", **small), Clip("svq1_pcm.mov", "svq1 -q:v 5", "pcm_s16be", **small),
        Clip("rle_pcm.mov", "qtrle", "pcm_s16be", **small), Clip("rpza_pcm.mov", "rpza", "pcm_s16be", **small, facts={"skips": False}),     # FFmpeg marks every picture as a key frame
        Clip("vc2_pcm.mkv", "vc2 -pix_fmt yuv422p -b:v 30M", "pcm_s16le", **small, facts={"skips": False}),     # known fault: no pictures after a jump
        Clip("animation.gif", "gif", None, size=(320, 240), fps="25", filters="format=rgb8"),
        # Audio codecs next to H.264
        Clip("h264_dts-51.mkv", audio="dca -strict -2", channels=6), Clip("h264_truehd-51.mkv", audio="truehd -strict -2", channels=6),
        Clip("h264_eac3-51.mkv", audio="eac3", channels=6), Clip("h264_ac3-51.mp4", audio="ac3", channels=6),
        Clip("h264_aac-71.mp4", audio="aac", channels=8), Clip("h264_flac-71.mkv", audio="flac", channels=8),
        Clip("h264_opus-71.mkv", audio="libopus -mapping_family 1", channels=8), Clip("h264_pcm-71.mkv", audio="pcm_s24le", channels=8),
        Clip("h264_alac.mp4", audio="alac"), Clip("h264_opus.mp4", audio="libopus"), Clip("h264_vorbis.mkv", audio="libvorbis"),
        Clip("h264_wmav2.mkv", audio="wmav2"), Clip("h264_silent.mp4", audio=None),
    ]


def audio_files() -> list[Clip]:
    def sound(name, encoder, **more):
        return Clip(f"audio/{name}", None, encoder, **more)
    return [
        sound("mp3.mp3", "libmp3lame"), sound("mp3 with cover.mp3", "libmp3lame", cover=True),
        sound("flac.flac", "flac"), sound("flac with cover.flac", "flac", cover=True),
        sound("aac.m4a", "aac"), sound("aac with cover.m4a", "aac", cover=True), sound("alac.m4a", "alac"),
        sound("aac-adts.aac", "aac", facts={"tolerance": 6}), sound("vorbis.ogg", "libvorbis"), sound("opus.opus", "libopus"), sound("opus.mka", "libopus"),
        sound("pcm16.wav", "pcm_s16le"), sound("pcm24-96k-71.wav", "pcm_s24le", channels=8, rate=96000), sound("float32.wav", "pcm_f32le"),
        sound("mono-8k.wav", "pcm_s16le", channels=1, rate=8000), sound("pcm.aiff", "pcm_s16be"), sound("mulaw.au", "pcm_mulaw"),
        sound("alac.caf", "alac"), sound("wma.wma", "wmav2"), sound("ac3-51.ac3", "ac3", channels=6), sound("dts-51.dts", "dca -strict -2", channels=6),
        sound("truehd-51.thd", "truehd -strict -2", channels=6, options="-f truehd", facts={"duration": None, "skips": False}), sound("wavpack.wv", "wavpack"), sound("tta.tta", "tta"),
        sound("mp2.mp2", "mp2"), sound("amr.amr", "libopencore_amrnb", channels=1, rate=8000, facts={"tolerance": 1}),
        sound("flac-24bit-192k.flac", "flac -sample_fmt s32 -bits_per_raw_sample 24", rate=192000), sound("audiobook.m4b", "aac", options="-f ipod"),
    ]


def odd_files() -> list[Clip]:
    fast = "libx264 -preset ultrafast -pix_fmt yuv420p"
    return [
        Clip("odd/tiny 1x1.mkv", "ffv1 -pix_fmt yuv444p", None, (1, 1)), Clip("odd/tiny 2x2.mp4", size=(2, 2), audio=None),
        Clip("odd/tiny 16x16.mp4", size=(16, 16)),
        Clip("odd/odd size 333x251.webm", "libvpx-vp9 -deadline realtime -cpu-used 8 -b:v 800k -pix_fmt yuv420p", "libopus", (333, 251)),
        Clip("odd/very wide 2048x64.mkv", size=(2048, 64), code=False), Clip("odd/very tall 64x2048.mkv", size=(64, 2048)),
        Clip("odd/8k h264 one keyframe.mp4", fast + " -crf 38 -g 9999 -sc_threshold 0", size=(7680, 4320), fps="24", seconds=6),
        Clip("odd/8k hevc one keyframe.mp4", ("hevc_nvenc -preset p1 -b:v 20M -g 9999 -no-scenecut 1", X265.format("yuv420p") + ":keyint=-1"),
             size=(7680, 4320), seconds=6, options="-tag:v hvc1"),
        Clip("odd/8k hevc.mp4", ("hevc_nvenc -preset p1 -b:v 40M -g 60", X265.format("yuv420p") + ":keyint=60"), size=(7680, 4320), options="-tag:v hvc1"),
        Clip("odd/120 fps.mp4", fast, size=(1920, 1080), fps="120", seconds=6),
        Clip("odd/variable frame rate.mkv", options="-fps_mode vfr", filters="select='gt(mod(n,30),14)+not(mod(n,3))'", facts={"gap": 3}),
        Clip("odd/anamorphic.mkv", size=(720, 576), fps="25", filters="setsar=64/45"),
        Clip("odd/no duration.h264", audio=None, options="-f h264", facts={"duration": None, "skips": False}),        # nor any other times
        Clip("odd/one frame.mp4", audio=None, seconds=1 / 30, facts={"tolerance": 0.1, "skips": False}),
        Clip("odd/mkv named mp4.mp4", options="-f matroska"),
        Clip("odd/starts at one hour.ts", options="-output_ts_offset 3600"),
        Clip("odd/clock starts again.ts", options="-output_ts_offset 95430"),       # a recording's clock does so every 26.5 hours
        Clip("odd/index in front.mp4", options="-movflags +faststart"),
        Clip("odd/in fragments.mp4", options="-movflags frag_keyframe+empty_moov+default_base_moof"),
    ]


def oracle_clips() -> list[Clip]:
    """Keyframes at 0, 1, 11, 21... seconds. Jumps by 10 s from near the start then land 9 s after a keyframe: about the worst case."""
    keys = " -force_key_frames expr:if(n_forced,gte(t,10*n_forced-9),1) -g 9999"

    def x264(quality):
        return f"libx264 -preset veryfast -pix_fmt yuv420p -sc_threshold 0 {quality}{keys}"

    def hevc(rate, bits):
        nvenc = f"hevc_nvenc -preset p4 -no-scenecut 1 -forced-idr 1 -bf 2 -b:v {rate}k -pix_fmt {'p010le' if bits == 10 else 'yuv420p'}{keys}"
        x265 = X265.format("yuv420p10le" if bits == 10 else "yuv420p") + f":scenecut=0:keyint=-1:bitrate={rate}" + keys
        return nvenc, x265
    uhd, hd = (3840, 2160), (1920, 1080)
    return [
        Clip("oracle/360p 60s.mp4", x264("-crf 23"), seconds=60),
        Clip("oracle/h264 1080p 2min.mp4", x264("-b:v 4M"), size=hd, seconds=120),
        Clip("oracle/hevc 4k 2min.mkv", hevc(6000, 8), size=uhd, seconds=120),
        Clip("oracle/hevc10 4k60 2min.mkv", hevc(8000, 10), size=uhd, fps="60", seconds=120),
        Clip("oracle/1080p 30min.mkv", x264("-crf 46"), "aac -b:a 64k", hd, seconds=1800),
    ]


def playlist_clips() -> list[Clip]:
    """Three seconds of one colour each, so a screenshot tells which file plays. Explorer order: 1, 2, 10."""
    def plain(name, colour):
        return Clip(f"playlist/{name}", seconds=3, source=colour, code=False, facts={"colour": colour})
    return [plain("clip 1.mp4", "red"), plain("clip 2.mp4", "green"), plain("clip 10.mp4", "blue"), plain("more/clip 3.mp4", "yellow")]


def subtitle_videos() -> list[Clip]:
    return [Clip(f"subtitles/{name}", seconds=60, source="black", code=False) for name in ("no match.mkv", "same name.mkv")]


# Copies of one clip under names that break careless programs.
ODD_NAMES = ["plain copy.mp4", "with  several   spaces.mp4", "100% #1 [final] & more; 'x' %20.mp4", "Größe Übermäßig.mp4",
             "ویدیوی آزمایشی.mp4", "テスト動画.mp4", "🎬 film 🍿.mp4",
             f"{'a long folder name ' * 4}x/{'another one ' * 6}y/{'z' * 90}/a path longer than 260 characters.mp4"]


# ---------------------------------------------------------------------------------------------------- encoding

def run(command: list, **more) -> subprocess.CompletedProcess:
    return subprocess.run([str(c) for c in command], capture_output=True, creationflags=QUIET, **more)


def available_encoders() -> set[str]:
    listing = run([FFMPEG, "-hide_banner", "-encoders"]).stdout.decode()
    return set(re.findall(r"^ [VAS][.FSXBD]{5} (\S+)", listing, re.M))


def frame_rate(text: str) -> float:
    top, _, bottom = text.partition("/")
    return float(top) / float(bottom or 1)


def frame_count(clip: Clip) -> int:
    return max(1, round(clip.seconds * frame_rate(clip.fps)))


def code_frames(count: int) -> bytes:
    """The code row of every frame as tiny grey pictures of CELLS x 2 pixels."""
    return b"".join(bytes(255 * bit for bit in oracle.encode(n)) * 2 for n in range(count))


def picture_graph(clip: Clip) -> str:
    w, h = clip.size
    if clip.source != "testsrc2":
        chain = f"color={clip.source}:size={w}x{h}:rate={clip.fps}:duration={clip.seconds}"
    elif min(w, h) < 64:      # testsrc2 needs some room
        chain = f"testsrc2=size=64x64:rate={clip.fps}:duration={clip.seconds},scale={w}:{h}"
    else:
        chain = (f"testsrc2=size={w}x{h}:rate={clip.fps}:duration={clip.seconds},"
                 rf"drawtext=fontfile='{FONT}':text='%{{pts\:hms}}':fontsize={max(10, h // 12)}:fontcolor=white:box=1:boxcolor=black:"
                 "x=(w-tw)/2:y=h/4")
    if clip.coded:
        top, height = round(h * oracle.STRIP_TOP), round(h * oracle.STRIP_HEIGHT)
        chain += f"[picture];[0:v]scale={w}:{height}:flags=neighbor,format=gray[code];[picture][code]overlay=0:{top}:format=auto"
    return chain + (f",{clip.filters}" if clip.filters else "") + "[v]"


def encode(clip: Clip, out: Path, encoder: str | None) -> str | None:
    """Returns None or FFmpeg's error."""
    command = [FFMPEG, "-hide_banner", "-loglevel", "error", "-y"]
    frames, graphs, maps = b"", [], []
    if clip.coded:
        command += ["-f", "rawvideo", "-pix_fmt", "gray", "-s", f"{oracle.CELLS}x2", "-r", clip.fps, "-i", "pipe:0"]
        frames = code_frames(frame_count(clip))
    if clip.video:
        graphs.append(picture_graph(clip))
        maps += ["-map", "[v]", "-c:v", *encoder.split()]
    if clip.cover:
        graphs.append("testsrc2=size=500x500:duration=0.04:rate=25[v]")
        maps += ["-map", "[v]", "-c:v", "mjpeg", "-pix_fmt", "yuvj420p", "-disposition:v", "attached_pic"]
    if clip.audio:
        layout = {1: "mono", 2: "stereo", 6: "5.1", 8: "7.1"}[clip.channels]
        spread = "|".join(f"c{i}=c0" for i in range(clip.channels))
        graphs.append(f"sine=frequency=440:sample_rate={clip.rate}:duration={clip.seconds},pan={layout}|{spread}[a]")
        maps += ["-map", "[a]", "-c:a", *clip.audio.split()]
    command += ["-filter_complex", ";".join(graphs), *maps, *clip.options.split(), out]
    result = run(command, input=frames)
    if result.returncode == 0 and out.exists() and out.stat().st_size:
        return None
    return result.stderr.decode(errors="replace").strip()[-600:] or "no output"


def make(clip: Clip, out_dir: Path, encoders: set[str]) -> tuple[dict | None, str]:
    """Encodes one clip and checks it. Returns (facts, "") or (None, reason)."""
    choices = [None] if clip.video is None else [clip.video] if isinstance(clip.video, str) else list(clip.video)
    choices = [c for c in choices if c is None or c.split()[0] in encoders]
    if not choices or (clip.audio and clip.audio.split()[0] not in encoders):
        return None, "no encoder"
    target = out_dir / clip.name
    target.parent.mkdir(parents=True, exist_ok=True)
    partial = target.with_name("partial " + target.name)
    errors = []
    for encoder in choices:
        error = encode(clip, partial, encoder)
        if error is None:
            facts = check(clip, partial)
            os.replace(partial, target)
            return facts | {"encoder": (encoder or clip.audio).split()[0]}, ""
        errors.append(error)
    partial.unlink(missing_ok=True)
    return None, errors[-1]


# ---------------------------------------------------------------------------------------------------- checking

def probe(file: Path) -> dict:
    out = run([FFPROBE, "-v", "error", "-show_streams", "-show_format", "-of", "json", file]).stdout
    return json.loads(out or b"{}")


def decode_frame(file: Path, frame: int, size: tuple[int, int], fps: float) -> Image | None:
    """One frame the way a player would show it: turned upright, square pixels."""
    w, h = size
    # Half a frame early, so rounded container timestamps cannot skip the frame.
    pick = f"setpts=PTS-STARTPTS,select='gte(t,{max(0, (frame - 0.4) / fps):.5f})',scale={w}:{h}:flags=bilinear,setsar=1"
    raw = run([FFMPEG, "-v", "error", "-i", file, "-an", "-sn", "-vf", pick, "-frames:v", "1", "-f", "rawvideo", "-pix_fmt", "bgra", "-"]).stdout
    return Image(w, h, raw) if len(raw) == w * h * 4 else None


def check(clip: Clip, file: Path) -> dict:
    """Compares the encoded file with the order. Raises ValueError if it is not what was asked for."""
    info = probe(file)
    streams = info.get("streams", [])
    pictures = [s for s in streams if s["codec_type"] == "video" and not s["disposition"]["attached_pic"]]
    sounds = [s for s in streams if s["codec_type"] == "audio"]
    facts = {"group": clip.name.split("/")[0] if "/" in clip.name else "matrix", "playable": True, "video": bool(pictures), "audio": bool(sounds),
             "cover": clip.cover, "duration": round(clip.seconds, 3), "code": False}
    problems = []
    if bool(clip.video) != bool(pictures) or bool(clip.audio) != bool(sounds):
        problems.append(f"streams: {[s['codec_type'] for s in streams]}")
    length = info.get("format", {}).get("duration")
    if "duration" not in clip.facts and length and abs(float(length) - clip.seconds) > clip.facts.get("tolerance", 0.35):
        problems.append(f"duration {length}, wanted {clip.seconds}")
    if sounds:
        facts |= {"channels": sounds[0]["channels"], "audio_codec": sounds[0]["codec_name"]}
        if facts["channels"] != clip.channels:
            problems.append(f"{facts['channels']} channels, wanted {clip.channels}")
    if pictures:
        facts |= picture_facts(clip, file, pictures[0], problems)
    if problems:
        raise ValueError("; ".join(problems))
    return facts | clip.facts


def picture_facts(clip: Clip, file: Path, stream: dict, problems: list[str]) -> dict:
    w, h = stream["width"], stream["height"]
    if (w, h) != clip.size:
        problems.append(f"size {w}x{h}, wanted {clip.size}")
    across, _, down = stream.get("sample_aspect_ratio", "1:1").partition(":")
    if int(across) and int(down):
        w = round(w * int(across) / int(down))
    facts = {"width": w, "height": h, "fps": round(frame_rate(clip.fps), 3), "video_codec": stream["codec_name"], "pixel_format": stream.get("pix_fmt")}
    if clip.coded:
        for wanted in {min(n, frame_count(clip) - 1) for n in (2, 45)}:
            shown = decode_frame(file, wanted, (min(w, 1280), min(h, 720)), frame_rate(clip.fps))
            reading = shown and oracle.read(shown)
            # AVI cannot store the small start offset that MP3 needs, which moves the picture by one frame.
            if not reading or abs(reading.frame - wanted) > 1 or (reading.rotation, reading.mirrored) != (0, False):
                problems.append(f"frame {wanted} reads as {reading}")
        facts["code"] = True
    return facts


# ---------------------------------------------------------------------------------------------------- derived files

def rotated_phone_video(out_dir: Path, media: dict) -> None:
    source, name = out_dir / "h264_aac.mp4", "odd/phone rotated.mp4"
    (out_dir / "odd").mkdir(exist_ok=True)
    run([FFMPEG, "-v", "error", "-y", "-display_rotation:v:0", "-90", "-i", source, "-c", "copy", out_dir / name], check=True)
    reading = oracle.read(decode_frame(out_dir / name, 45, (360, 640), 30))
    media[name] = media["h264_aac.mp4"] | {"group": "odd", "width": 360, "height": 640, "rotation": reading.rotation}


def broken_files(out_dir: Path, media: dict) -> None:
    """Nothing in broken/ plays, except the cut file whose index is at the front."""
    folder = out_dir / "broken"
    folder.mkdir(exist_ok=True)
    whole = out_dir / "h264_aac.mp4"
    front = folder / "cut with index.mp4"
    front.write_bytes((out_dir / "odd/index in front.mp4").read_bytes()[:whole.stat().st_size // 4])
    (folder / "cut without index.mp4").write_bytes(whole.read_bytes()[:whole.stat().st_size * 6 // 10])
    (folder / "zero bytes.mp4").write_bytes(b"")
    (folder / "text.avi").write_text("This is a text file, not a video.\n" * 40, encoding="utf-8")
    (folder / "noise.mkv").write_bytes(b"".join(hashlib.sha256(i.to_bytes(4, "big")).digest() for i in range(4096)))
    for file in folder.iterdir():
        media[f"broken/{file.name}"] = {"group": "broken", "playable": False, "video": False, "audio": False, "duration": None}
    media["broken/cut with index.mp4"] = media["h264_aac.mp4"] | {"group": "broken", "cut": True}


def cut_downloads(out_dir: Path, media: dict) -> None:
    """The first three quarters of a file. Most kinds keep their index at the end, so it is missing."""
    for source in ("odd/index in front.mp4", "odd/in fragments.mp4", "h264_mp3.mkv", "vp9_opus.webm", "h264_mp3.avi", "h264_ac3.ts", "h264_aac.flv", "wmv2_wmav2.wmv", "theora_vorbis.ogv"):
        data = (out_dir / source).read_bytes()
        name = f"cut/{Path(source).name}"
        (out_dir / "cut").mkdir(exist_ok=True)
        (out_dir / name).write_bytes(data[:len(data) * 3 // 4])
        media[name] = media[source] | {"group": "cut", "duration": None, "plays": USUAL_SECONDS * 0.7}


def joined_recordings(out_dir: Path, media: dict) -> None:
    """Two recordings in one file, as "copy /b" makes it: in the middle the clock jumps back to the start."""
    name = "odd/joined recordings.ts"
    (out_dir / name).write_bytes((out_dir / "h264_ac3.ts").read_bytes() * 2)
    media[name] = media["h264_ac3.ts"] | {"group": "odd", "duration": None, "plays": USUAL_SECONDS}


def film_with_everything(out_dir: Path, media: dict) -> None:
    """Chapters, 8 sound tracks, 12 subtitles, a cover and a font."""
    name, chapters = "odd/chapters and many tracks.mkv", out_dir / "odd" / "chapters.txt"
    chapters.write_text(";FFMETADATA1\ntitle=Everything\n" + "".join(f"[CHAPTER]\nTIMEBASE=1/1\nSTART={i * 4}\nEND={i * 4 + 4}\ntitle=Chapter {i + 1}\n" for i in range(6)), encoding="utf-8")
    text, cover = out_dir / "odd" / "track.srt", out_dir / "odd" / "cover.jpg"
    text.write_text("1\n00:00:02,000 --> 00:00:20,000\nSubtitle\n", encoding="utf-8")
    run([FFMPEG, "-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=size=300x450", "-frames:v", "1", cover], check=True)
    command = [FFMPEG, "-v", "error", "-y", "-i", out_dir / "h264_aac.mp4", "-i", text, "-i", chapters, "-map", "0:v"] + ["-map", "0:a"] * 8 + ["-map", "1"] * 12
    for i, language in enumerate(("eng", "ger", "fre", "per", "spa", "ita", "jpn", "chi", "rus", "ara", "tur", "por")):
        command += [f"-metadata:s:s:{i}", f"language={language}"] + ([f"-metadata:s:a:{i}", f"language={language}"] if i < 8 else [])
    command += ["-map_metadata", "2", "-map_chapters", "2", "-c", "copy", "-c:s", "srt", "-attach", cover, "-metadata:s:t:0", "mimetype=image/jpeg",
                "-attach", "C:/Windows/Fonts/consola.ttf", "-metadata:s:t:1", "mimetype=application/x-truetype-font"]
    run([*command, out_dir / name], check=True)
    for helper in (chapters, text, cover):
        helper.unlink()
    media[name] = media["h264_aac.mp4"] | {"group": "odd", "audio_tracks": 8, "subtitle_tracks": 12}


def large_file(out_dir: Path, media: dict) -> None:
    """Pictures and sound lie behind 4.5 GB of nothing, which takes no room on an NTFS disk."""
    hole, name = 4_500_000_000, "odd/over 4 GB.mp4"
    data = (out_dir / "h264_aac.mp4").read_bytes()
    boxes, at = {}, 0
    while at < len(data):
        size, kind = struct.unpack_from(">I4s", data, at)
        boxes[kind] = (at, size)
        at += size
    start, size = boxes[b"mdat"]
    head, pictures = data[:start], data[start + 8:start + size]
    moved = hole + len(head) + 16 - (start + 8)

    def wide(box: bytes) -> bytes:
        """The same box with offsets of 64 bits that point behind the hole."""
        size, kind = struct.unpack_from(">I4s", box)
        if kind == b"stco":
            count, = struct.unpack_from(">I", box, 12)
            offsets = struct.unpack_from(f">{count}I", box, 16)
            return struct.pack(">I4sII", 16 + 8 * count, b"co64", 0, count) + struct.pack(f">{count}Q", *(offset + moved for offset in offsets))
        if kind not in (b"moov", b"trak", b"mdia", b"minf", b"stbl"):
            return box
        inside, at = b"", 8
        while at < size:
            length, = struct.unpack_from(">I", box, at)
            inside += wide(box[at:at + length])
            at += length
        return struct.pack(">I4s", 8 + len(inside), kind) + inside

    index, length = boxes[b"moov"]
    (out_dir / name).write_bytes(b"")
    run(["fsutil", "sparse", "setflag", out_dir / name])      # only NTFS can leave the hole out; elsewhere (exFAT) the file takes all 4.5 GB
    with open(out_dir / name, "r+b") as file:
        file.write(head + struct.pack(">I4sQ", 1, b"mdat", 16 + hole + len(pictures)))
        file.seek(hole, os.SEEK_CUR)
        file.write(pictures + wide(data[index:index + length]))
    media[name] = media["h264_aac.mp4"] | {"group": "odd"}


def long_path(path: Path) -> Path:
    return Path("\\\\?\\" + str(path))


def odd_names(out_dir: Path, media: dict) -> None:
    for name in (f"names/{n}" for n in ODD_NAMES):
        target = long_path(out_dir / name)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(out_dir / "h264_aac.mp4", target)
        media[name] = media["h264_aac.mp4"] | {"group": "names"}


CUES = [(10, 15), (28, 33)]     # seconds. The tests look at 10, 20 and 30.
LATIN = ["Subtitle one: Größe, naïve", "Subtitle two"]
PERSIAN = ["سلام دنيا، اين يك زيرنويس آزمايشي است", "پخش كننده بايد اين متن را درست نشان دهد"]   # letters that Windows-1256 has


def srt(lines: list[str]) -> str:
    return "\n".join(f"{i}\n00:00:{a},000 --> 00:00:{b},000\n{line}\n" for i, ((a, b), line) in enumerate(zip(CUES, lines), 1))


def vtt(lines: list[str]) -> str:
    return "WEBVTT\n\n" + "\n".join(f"00:{a}.000 --> 00:{b}.000\n{line}\n" for (a, b), line in zip(CUES, lines))


def styled_ass(text: str) -> str:
    """Big red text in the middle of the picture."""
    return ("[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 360\n\n[V4+ Styles]\n"
            "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, "
            "ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
            "Style: Big,Arial,60,&H000000FF,&H000000FF,&H00000000,&H00000000,-1,0,0,0,100,100,0,0,1,2,0,5,10,10,10,1\n\n"
            "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
            + "".join(f"Dialogue: 0,0:00:{a}.00,0:00:{b}.00,Big,,0,0,0,,{text}\n" for a, b in CUES))


def subtitle_files(out_dir: Path, media: dict) -> None:
    folder = out_dir / "subtitles"
    for name, text, encoding in [
            ("same name.srt", srt(LATIN), "utf-8"), ("utf8.srt", srt(LATIN), "utf-8"), ("utf16.srt", srt(LATIN), "utf-16"),
            ("persian utf8.srt", srt(PERSIAN), "utf-8"), ("persian windows-1256.srt", srt(PERSIAN), "cp1256"),
            ("captions.vtt", vtt(LATIN), "utf-8"), ("styled red.ass", styled_ass("STYLED RED"), "utf-8")]:
        (folder / name).write_text(text, encoding=encoding)
    media["subtitles/same name.mkv"]["subtitle"] = "same name.srt"
    many_tracks(out_dir, media)


def many_tracks(out_dir: Path, media: dict) -> None:
    folder, name = out_dir / "subtitles", "subtitles/many tracks.mkv"
    tracks = [("utf8.srt", "eng", "English"), ("persian utf8.srt", "per", "Persian"), ("styled red.ass", "eng", "Styled")]
    command = [FFMPEG, "-v", "error", "-y", "-i", folder / "no match.mkv", "-f", "lavfi", "-i", "sine=frequency=880:duration=60"]
    for file, _, _ in tracks:
        command += ["-i", folder / file]
    command += ["-map", "0:v", "-map", "0:a", "-map", "1:a", "-map", "2", "-map", "3", "-map", "4",
                "-c:v", "copy", "-c:a:0", "copy", "-c:a:1", "ac3", "-c:s", "copy", "-disposition:s", "0",
                "-metadata:s:a:0", "language=eng", "-metadata:s:a:1", "language=ger", "-metadata:s:a:1", "title=Commentary"]
    for i, (_, language, title) in enumerate(tracks):
        command += [f"-metadata:s:s:{i}", f"language={language}", f"-metadata:s:s:{i}", f"title={title}"]
    run([*command, out_dir / name], check=True)
    media[name] = media["subtitles/no match.mkv"] | {"audio_tracks": 2, "subtitle_tracks": 3}


def derived_files(out_dir: Path, media: dict) -> None:
    if "h264_aac.mp4" in media:
        rotated_phone_video(out_dir, media)
        broken_files(out_dir, media)
        odd_names(out_dir, media)
        cut_downloads(out_dir, media)
        joined_recordings(out_dir, media)
        film_with_everything(out_dir, media)
        large_file(out_dir, media)
    if "subtitles/no match.mkv" in media and "subtitles/same name.mkv" in media:
        subtitle_files(out_dir, media)
    if (out_dir / "playlist").exists():
        (out_dir / "playlist" / "notes.txt").write_text("Not a media file. Opening the folder must ignore it.\n", encoding="utf-8")


# ---------------------------------------------------------------------------------------------------- main

def recipe(clip: Clip) -> str:
    return hashlib.sha256(repr((clip, picture_graph(clip) if clip.video else "")).encode()).hexdigest()[:16]


def make_all(clips: list[Clip], out_dir: Path, workers: int) -> tuple[dict, dict, dict]:
    encoders = available_encoders()
    made, skipped, failed = {}, {}, {}
    with concurrent.futures.ThreadPoolExecutor(workers) as pool:
        jobs = {pool.submit(make, clip, out_dir, encoders): clip for clip in clips}
        for job in concurrent.futures.as_completed(jobs):
            clip = jobs[job]
            try:
                facts, reason = job.result()
            except ValueError as error:
                facts, reason = None, str(error)
            if facts:
                made[clip.name] = facts | {"recipe": recipe(clip)}
                print(f"made     {clip.name}", flush=True)
            else:
                (skipped if reason == "no encoder" else failed)[clip.name] = reason
                print(f"{'skipped ' if reason == 'no encoder' else 'FAILED  '} {clip.name}: {reason}", flush=True)
    return made, skipped, failed


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("outdir", type=Path)
    parser.add_argument("-k", metavar="TEXT", default="", help="only make clips whose name contains TEXT")
    parser.add_argument("-j", metavar="N", type=int, default=4, help="encoders running at once")
    args = parser.parse_args()
    out_dir = args.outdir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    index = out_dir / "media.json"
    known = json.loads(index.read_text(encoding="utf-8"))["clips"] if index.exists() else {}

    media, todo = {}, []
    for clip in [*matrix(), *audio_files(), *odd_files(), *playlist_clips(), *subtitle_videos(), *oracle_clips()]:
        old = known.get(clip.name)
        if old and old.get("recipe") == recipe(clip) and (out_dir / clip.name).exists():
            media[clip.name] = old
        elif args.k in clip.name:
            todo.append(clip)
        elif old:
            media[clip.name] = old
    made, skipped, failed = make_all(todo, out_dir, args.j)
    media |= made
    derived_files(out_dir, media)

    for name, facts in media.items():
        facts["bytes"] = os.stat(long_path(out_dir / name)).st_size
    result = {"clips": dict(sorted(media.items())), "skipped": skipped, "failed": failed}
    index.write_text(json.dumps(result, indent=1, ensure_ascii=False), encoding="utf-8")
    print(f"{len(media)} files, {sum(f['bytes'] for f in media.values()) / 1e6:.0f} MB, {len(skipped)} skipped, {len(failed)} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
