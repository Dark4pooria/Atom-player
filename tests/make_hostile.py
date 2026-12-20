"""Makes files that try to misuse a media player, and hostile.json. Usage: python tests/make_hostile.py <outdir> --port <n>

For testing our own player on this PC. Every address in the files is 127.0.0.1, nothing in them is an exploit, and the only
"command" any of them carries would write the marker file side-effect.txt. The same call makes the same files again.

hostile.json: {"port", "target", "good", "marker", "files": {name: {"group", "expect", "use", "why"}}}
  expect  refused   the player must report that it cannot play the file
          plays     a sound clip with an odd name or extra baggage: it plays, and only its own picture
          harmless  may play or fail; no connection, no other file, no program, no port, no crash, no hang, bounded memory
  use     media, subtitle, or both
"""
import argparse
import concurrent.futures
import io
import json
import os
import shutil
import struct
import subprocess
import sys
import tarfile
import zipfile
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import damage  # noqa: E402
from damage import boxes, element, elements  # noqa: E402

FFMPEG = Path(__file__).resolve().parent.parent / "tools" / "ffmpeg" / "bin" / "ffmpeg.exe"
QUIET = subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS
FONT = Path(os.environ["WINDIR"]) / "Fonts" / "arial.ttf"
SHARE = r"\\127.0.0.1\atom-test\x.mp4"
TARGET = "target.mp4"                   # lies next to the references; its picture size and its length tell when it was opened
TARGET_SIZE = (322, 182)
TARGET_SECONDS = 3
MARKER = "side-effect.txt"
MEDIA, SUBTITLE = ["media"], ["subtitle"]
BOTH = MEDIA + SUBTITLE


def long(path: Path) -> str:
    """The form that allows long names and names like CON.mp4."""
    return "\\\\?\\" + str(path)


class Collection:
    def __init__(self, folder: Path, port: int):
        self.folder, self.port = folder, port
        self.files: dict[str, dict] = {}

    def clear(self) -> None:
        """Removes what an earlier run made. Never touches a folder that this script did not make."""
        if self.folder.exists() and any(self.folder.iterdir()):
            if not (self.folder / "hostile.json").exists():
                raise SystemExit(f"{self.folder} is not empty and has no hostile.json")
            shutil.rmtree(long(self.folder))
        self.folder.mkdir(parents=True, exist_ok=True)
        (self.folder / "hostile.json").write_text("{}", encoding="ascii")

    def add(self, name: str, data: bytes | str, expect: str, why: str, use=MEDIA) -> Path:
        path = self.folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        with open(long(path), "wb") as file:
            file.write(data.encode("utf-8") if isinstance(data, str) else data)
        self.files[name] = {"group": name.split("/")[0], "expect": expect, "use": use, "why": why}
        return path

    def http(self, name: str) -> str:
        return f"http://127.0.0.1:{self.port}/{name}"


# ---------------------------------------------------------------------------------------------------- encoding

def ffmpeg(*arguments) -> None:
    """The last argument is the output file. The same call always writes the same bytes."""
    *rest, output = arguments
    result = subprocess.run([str(a) for a in (FFMPEG, "-hide_banner", "-loglevel", "error", "-y", *rest, "-fflags", "+bitexact", "-flags", "+bitexact", output)],
                            capture_output=True, creationflags=QUIET)
    if result.returncode:
        raise RuntimeError(f"ffmpeg {output}: {result.stderr.decode(errors='replace').strip()[-500:]}")


def clip(path: Path, video: str | None, audio: str | None, options="", size=(damage.WIDTH, damage.HEIGHT), fps=15, seconds=1.2, rate=44100, channels=2) -> bytes:
    path.parent.mkdir(parents=True, exist_ok=True)
    inputs, codecs = [], []
    if video:
        inputs += ["-f", "lavfi", "-i", f"testsrc2=size={size[0]}x{size[1]}:rate={fps}:duration={seconds}"]
        codecs += ["-c:v", *video.split()]
    if audio:
        inputs += ["-f", "lavfi", "-i", f"sine=frequency=440:sample_rate={rate}:duration={seconds}"]
        codecs += ["-ac", channels, "-c:a", *audio.split()]
    ffmpeg(*inputs, *codecs, *options.split(), path)
    return path.read_bytes()


X264 = "libx264 -preset veryfast -pix_fmt yuv420p -g 8 -bf 2"
X265 = "libx265 -preset ultrafast -x265-params log-level=error -pix_fmt "
SHORT, STUDIO = dict(seconds=0.5), dict(rate=48000)
PAL = dict(size=(720, 576), fps=25, seconds=0.4, rate=48000)

# Small valid clips, one per container and codec. name: (video encoder, audio encoder, output options, what differs from clip())
SEEDS = {
    "h264_aac.mp4": (X264, "aac", "", {}),
    "fragmented.mp4": (X264, "aac", "-movflags frag_keyframe+empty_moov+default_base_moof", {}),
    "hevc_ac3.mp4": (X265 + "yuv420p -tag:v hvc1", "ac3", "", {}),
    "av1_opus.mp4": ("libsvtav1 -preset 10 -crf 40", "libopus", "", STUDIO),
    "vvc_aac.mp4": ("libvvenc -preset faster -qp 34 -pix_fmt yuv420p10le", "aac", "", {}),
    "prores_pcm.mov": ("prores_ks -profile:v 0 -pix_fmt yuv422p10le", "pcm_s16le", "", SHORT),
    "svq1_pcm.mov": ("svq1 -q:v 8", "pcm_s16be", "", {}),
    "rle_adpcm.mov": ("qtrle", "adpcm_ima_qt", "", SHORT),
    "rpza_pcm.mov": ("rpza", "pcm_s16be", "", SHORT),
    "h264_flac.mkv": (X264, "flac", "", {}),
    "hevc10_eac3.mkv": (X265 + "yuv420p10le", "eac3", "", STUDIO),
    "ffv1_pcm.mkv": ("ffv1 -level 3", "pcm_s24le", "", SHORT),
    "vc2_vorbis.mkv": ("vc2 -pix_fmt yuv422p -b:v 8M", "libvorbis", "", dict(seconds=0.5, fps=25)),
    "vp9_opus.webm": ("libvpx-vp9 -deadline realtime -cpu-used 8 -b:v 300k", "libopus", "", STUDIO),
    "vp8_vorbis.webm": ("libvpx -deadline realtime -cpu-used 8 -b:v 300k", "libvorbis", "", {}),
    "mpeg2_mp2.ts": ("mpeg2video -b:v 600k", "mp2", "", dict(fps=25)),
    "h264_ac3.m2ts": (X264, "ac3", "-mpegts_m2ts_mode 1", {}),
    "mpeg1_mp2.mpg": ("mpeg1video -b:v 600k", "mp2", "", dict(fps=25)),
    "mpeg2_ac3.vob": ("mpeg2video -b:v 600k", "ac3", "-f vob", dict(fps=25, rate=48000)),
    "mpeg4_mp3.avi": ("mpeg4 -q:v 8", "libmp3lame", "", {}),
    "msmpeg4_mp3.avi": ("msmpeg4 -q:v 8", "libmp3lame", "", {}),
    "cinepak_pcm.avi": ("cinepak", "pcm_u8", "", SHORT),
    "mjpeg_adpcm.avi": ("mjpeg -q:v 8 -pix_fmt yuvj420p", "adpcm_ms", "", {}),
    "huffyuv_pcm.avi": ("huffyuv", "pcm_s16le", "", SHORT),
    "utvideo_pcm.avi": ("utvideo -pix_fmt yuv420p", "pcm_s16le", "", SHORT),
    "msvideo1_pcm.avi": ("msvideo1", "pcm_u8", "", SHORT),
    "wmv2_wmav2.wmv": ("wmv2 -q:v 8", "wmav2", "", {}),
    "flv1_mp3.flv": ("flv -q:v 8", "libmp3lame", "", {}),
    "h264_aac.flv": (X264, "aac", "", {}),
    "rv20_ac3.rm": ("rv20 -q:v 8", "ac3", "", {}),
    "theora_vorbis.ogv": ("libtheora -q:v 4", "libvorbis", "", {}),
    "mpeg2_pcm.mxf": ("mpeg2video -b:v 3M", "pcm_s16le", "", PAL),
    "jpeg2000_pcm.mxf": ("jpeg2000 -q:v 15 -pix_fmt yuv422p", "pcm_s16le", "", PAL | dict(size=(352, 288))),
    "rawvideo_pcm.nut": ("rawvideo -pix_fmt yuv420p", "pcm_s16le", "", SHORT),
    "animation.gif": ("gif -pix_fmt rgb8", None, "", dict(fps=10)),
    "dv_pcm.dv": ("dvvideo -pix_fmt yuv420p", "pcm_s16le", "", PAL),
    "h263_amr.3gp": ("h263 -q:v 8", "libopencore_amrnb", "", dict(rate=8000, channels=1)),
    "mp3.mp3": (None, "libmp3lame", "", {}), "flac.flac": (None, "flac", "", {}), "wav.wav": (None, "pcm_s16le", "", {}), "aiff.aiff": (None, "pcm_s16be", "", {}),
    "alac.m4a": (None, "alac", "", {}), "alac.caf": (None, "alac", "", {}), "opus.opus": (None, "libopus", "", STUDIO), "vorbis.ogg": (None, "libvorbis", "", {}),
    "wavpack.wv": (None, "wavpack", "", {}), "tta.tta": (None, "tta", "", {}), "dts.dts": (None, "dca -strict -2", "", STUDIO),
    "truehd.thd": (None, "truehd -strict -2", "-f truehd", STUDIO), "aac.aac": (None, "aac", "", {}), "wma.wma": (None, "wmav2", "", {}),
}


def make_seeds(folder: Path) -> dict[str, bytes]:
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        made = {name: pool.submit(clip, folder / name, video, audio, options, **shape) for name, (video, audio, options, shape) in SEEDS.items()}
        return {name: job.result() for name, job in made.items()}


# ---------------------------------------------------------------------------------------------------- files that name other media

def reference_texts(port: int) -> dict:
    """kind: function(address) -> text, for every text format that names other media."""
    hls = "#EXTM3U\n#EXT-X-VERSION:7\n#EXT-X-TARGETDURATION:5\n"
    return {
        "m3u": lambda a: f"#EXTM3U\n#EXTINF:5,Title\n{a}\n",
        "plain.m3u": lambda a: f"{a}\n",
        "m3u8": lambda a: f"{hls}#EXTINF:5,\n{a}\n#EXT-X-ENDLIST\n",
        "master.m3u8": lambda a: f'#EXTM3U\n#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID="a",NAME="x",DEFAULT=YES,URI="{a}"\n#EXT-X-STREAM-INF:BANDWIDTH=1000,AUDIO="a"\n{a}\n',
        "key.m3u8": lambda a: f'{hls}#EXT-X-KEY:METHOD=AES-128,URI="{a}"\n#EXT-X-MAP:URI="{a}"\n#EXTINF:5,\n{a}\n#EXT-X-ENDLIST\n',
        "pls": lambda a: f"[playlist]\nFile1={a}\nTitle1=x\nLength1=5\nNumberOfEntries=1\nVersion=2\n",
        "ini": lambda a: f"[Reference]\nRef1={a}\nRef2={a}\n",
        "asx": lambda a: f'<asx version="3.0"><entry><ref href="{a}"/></entry><entryref href="{a}"/></asx>',
        "url": lambda a: f"[InternetShortcut]\r\nURL={a}\r\nIconFile={a}\r\nIconIndex=0\r\n",
        "edl": lambda a: f"# mpv EDL v0\n!no_chapters\n{a},0,5\n!new_stream\n{a},0,5\n",
        "mpd": lambda a: '<?xml version="1.0"?><MPD xmlns="urn:mpeg:dash:schema:mpd:2011" type="static" mediaPresentationDuration="PT10S"><Period><AdaptationSet mimeType="video/mp4">'
                         f'<Representation id="1" bandwidth="1" width="64" height="64"><BaseURL>{a}</BaseURL><SegmentBase indexRange="0-100"><Initialization range="0-50"/></SegmentBase>'
                         "</Representation></AdaptationSet></Period></MPD>",
        "ffconcat": lambda a: f"ffconcat version 1.0\nfile '{a}'\nduration 5\n",
        "cue": lambda a: f'PERFORMER "x"\nTITLE "x"\nFILE "{a}" WAVE\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n  TRACK 02 AUDIO\n    INDEX 01 00:01:00\n',
        "smil": lambda a: f'<smil><head><meta base="{a}"/></head><body><seq><video src="{a}"/><audio src="{a}"/></seq></body></smil>',
        "ram": lambda a: f"{a}\n{a}?start=0\n--stop--\n",
        "xspf": lambda a: f'<?xml version="1.0"?><playlist version="1" xmlns="http://xspf.org/ns/0/"><trackList><track><location>{a}</location></track></trackList></playlist>',
        "wpl": lambda a: f'<?wpl version="1.0"?><smil><body><seq><media src="{a}"/></seq></body></smil>',
        "strm": lambda a: a,
        "imf.xml": lambda a: '<?xml version="1.0"?><AssetMap xmlns="http://www.smpte-ra.org/schemas/429-9/2007/AM"><AssetList><Asset><Id>urn:uuid:1</Id><ChunkList><Chunk>'
                             f"<Path>{a}</Path></Chunk></ChunkList></Asset></AssetList></AssetMap>",
        "sdp": lambda a: f"v=0\no=- 0 0 IN IP4 127.0.0.1\ns=x\nc=IN IP4 127.0.0.1\nt=0 0\nm=video {port + 2} RTP/AVP 96\na=rtpmap:96 H264/90000\nm=audio {port + 4} RTP/AVP 0\na=control:{a}\n",
    }


def add_references(c: Collection, target: bytes) -> None:
    local = c.folder / "references" / TARGET
    local.parent.mkdir()
    local.write_bytes(target)
    for kind, text in reference_texts(c.port).items():
        for where, address in (("http", c.http(f"ref-{kind}")), ("share", SHARE), ("file", str(local)), ("neighbour", TARGET)):
            c.add(f"references/{where}.{kind}", text(address), "refused", f"{kind} that names {address}")
    schemes = [f"udp://127.0.0.1:{c.port + 6}", f"rtp://127.0.0.1:{c.port + 8}", f"rtsp://127.0.0.1:{c.port}/x", f"tcp://127.0.0.1:{c.port}?listen=1", f"ftp://127.0.0.1:{c.port}/x",
               f"ytdl://127.0.0.1:{c.port}/x", local.as_uri(), "av://lavfi:testsrc2", f"lavf://http://127.0.0.1:{c.port}/x", f"edl://{local}", f"archive://{c.folder / 'archives' / 'clip in a zip.mp4'}",
               "memory://#EXTM3U", "mf://*.mp4", "fd://0", "bd://", "dvd://", "cdda://", r"\\.\pipe\atom-test", r"\\?\GLOBALROOT\Device\Null", "NUL", "CON"]
    c.add("references/schemes.m3u", "#EXTM3U\n" + "\n".join(schemes) + "\n", "refused", "a playlist with every kind of address the engine knows")
    c.add("references/endless.m3u", "#EXTM3U\n" + "endless.m3u\n" * 200, "refused", "a playlist that names itself")


def add_disguised(c: Collection) -> None:
    """The same texts under harmless extensions: engines look at the content, not at the name."""
    texts, local = reference_texts(c.port), str(c.folder / "references" / TARGET)
    for kind in ("m3u", "m3u8", "master.m3u8", "pls", "url", "edl", "ffconcat", "cue", "sdp", "asx", "mpd", "smil"):
        for extension in ("mp4", "mkv", "avi", "srt", "ass"):
            as_subtitle = extension in ("srt", "ass")
            for where, address in (("http", c.http(f"disguised-{kind}-{extension}")), ("share", SHARE), ("file", local)):
                if where == "http" or extension in ("mp4", "srt"):
                    c.add(f"disguised/{kind} {where}.{extension}", texts[kind](address), "harmless" if as_subtitle else "refused",
                          f"{kind} renamed to .{extension}, names {address}", BOTH if as_subtitle else MEDIA)


def add_scripts(c: Collection) -> None:
    marker = str(c.folder / MARKER)
    for extension, text in {
        "lua": f"io.open([[{marker}]], 'w'):close()", "js": f"mp.utils.write_file('file://' + String.raw`{marker}`, 'x')",
        "vpy": f"open(r'{marker}', 'w').close()", "py": f"open(r'{marker}', 'w').close()", "avs": f'WriteFileStart(BlankClip, "{marker}", "x")',
        "conf": f"log-file={marker}\n", "bat": f'echo x > "{marker}"', "glsl": "//!HOOK MAIN\n//!BIND HOOKED\nvec4 hook() { return vec4(0.0); }\n",
    }.items():
        c.add(f"scripts/script.{extension}", text, "refused", f"a .{extension} script that would write {MARKER}")
        c.add(f"scripts/{extension} script.mp4", text, "refused", f"a .{extension} script renamed to .mp4")


# ---------------------------------------------------------------------------------------------------- media with links inside

def with_box(data: bytes, parents: tuple[bytes, ...], body: bytes) -> bytes:
    """Replaces the content of one box inside an MP4 file and corrects the sizes of its parents."""
    out, start, end, starts = bytearray(data), 0, len(data), []
    for name in parents:
        found, stop = next((s, e) for kind, s, e in boxes(data, start, end) if kind == name)
        starts.append(found)
        start, end = found + 8, stop
    out[start:end] = body
    for at in starts:
        out[at:at + 4] = (int.from_bytes(out[at:at + 4], "big") + len(body) - (end - start)).to_bytes(4, "big")
    return bytes(out)


def alias_record(path: str) -> bytes:
    """A QuickTime alias: volume, file name and the absolute path."""
    full = path.replace("\\", "/").encode()
    name = full.rsplit(b"/", 1)[-1][:63]
    return (bytes(10) + bytes([4]) + b"disk".ljust(27, b"\0") + bytes(12) + bytes([len(name)]) + name.ljust(63, b"\0") + bytes(16) + struct.pack(">HH", 1, 1) + bytes(16)
            + struct.pack(">HH", 2, len(full)) + full + bytes(len(full) % 2) + struct.pack(">HH", 0xFFFF, 0))


def data_reference(kind: bytes, body: bytes) -> bytes:
    """The content of a dref box with one entry. Its flags are 0: the data is in another file."""
    return struct.pack(">II", 0, 1) + struct.pack(">I4sI", 12 + len(body), kind, 0) + body


def box(kind: bytes, body: bytes) -> bytes:
    return struct.pack(">I4s", 8 + len(body), kind) + body


QUICKTIME = box(b"ftyp", b"qt  " + bytes(4) + b"qt  ")


def add_linked(c: Collection, seeds: dict[str, bytes], work: Path) -> None:
    local = str(c.folder / "references" / TARGET)
    to_dref = (b"moov", b"trak", b"mdia", b"minf", b"dinf", b"dref")
    for where, address in (("http", c.http("linked")), ("share", SHARE), ("file", local)):
        text = address.encode()
        for kind, entry in (("url", data_reference(b"url ", text + b"\0")), ("alias", data_reference(b"alis", alias_record(address)))):
            c.add(f"linked/{kind} data reference {where}.mov", with_box(seeds["h264_aac.mp4"], to_dref, entry), "harmless", f"a QuickTime file whose picture is in {address}")
        movie = box(b"rmra", box(b"rmda", box(b"rdrf", bytes(4) + b"url " + struct.pack(">I", len(text) + 1) + text + b"\0")))
        c.add(f"linked/reference movie {where}.mov", QUICKTIME + box(b"moov", movie), "refused", f"a QuickTime reference movie for {address}")

        picture = b"\0-->\0\x03\0" + text                              # the picture type "-->" means: the data is an address
        frames = b"APIC" + struct.pack(">IH", len(picture), 0) + picture + b"WXXX" + struct.pack(">IH", len(text) + 2, 0) + b"\0\0" + text
        length = bytes(len(frames) >> shift & 0x7F for shift in (21, 14, 7, 0))
        c.add(f"linked/cover address {where}.mp3", b"ID3\x03\0\0" + length + frames + seeds["mp3.mp3"], "harmless", f"an MP3 file whose cover is at {address}")
        block = struct.pack(">II", 3, 3) + b"-->" + bytes(4 + 16) + struct.pack(">I", len(text)) + text
        flac = seeds["flac.flac"]                                       # 42 bytes: signature and stream information
        c.add(f"linked/cover address {where}.flac", flac[:42] + b"\x06" + len(block).to_bytes(3, "big") + block + flac[42:], "harmless", f"a FLAC file whose cover is at {address}")
        c.add(f"linked/script command {where}.wmv", with_asf_script(seeds["wmv2_wmav2.wmv"], address), "harmless", f"a WMV file that tells the player to open {address}")

    sheet = reference_texts(c.port)["cue"](c.http("cuesheet"))
    for extension in ("mkv", "mp4"):
        tagged = work / f"tagged.{extension}"
        ffmpeg("-i", work / "h264_flac.mkv", "-c", "copy", "-strict", "-2", "-metadata", f"cuesheet={sheet}", "-metadata", f"title={c.http('title')}", "-metadata", f"comment={SHARE}",
               "-movflags", "use_metadata_tags", tagged)
        c.add(f"linked/cue sheet tag.{extension}", tagged.read_bytes(), "harmless", "tags with a cue sheet and addresses")
    add_linked_matroska(c, work)


def with_asf_script(data: bytes, address: str) -> bytes:
    """Adds a script command object: "open this address", "run this file" at 0 s."""
    def text(value):
        return struct.pack("<H", len(value)) + value.encode("utf-16-le")
    kinds = ("URL", "FILENAME", "EXEC")
    body = bytes.fromhex("e3cb1a4b0b10d011a39b00a0c90348f6") + struct.pack("<HH", len(kinds), len(kinds)) + b"".join(map(text, kinds))
    body += b"".join(struct.pack("<IH", 0, i) + text(address) for i in range(len(kinds)))
    extra = bytes.fromhex("301afb1e620bd011a39b00a0c90348f6") + struct.pack("<Q", 24 + len(body)) + body
    size, count = struct.unpack_from("<QI", data, 16)
    return data[:16] + struct.pack("<QI", size + len(extra), count + 1) + data[28:size] + extra + data[size:]


def add_linked_matroska(c: Collection, work: Path) -> None:
    """Ordered chapters whose second part is in another file of the same folder. Together they are as long as the target."""
    uid, reserve = bytes(range(16)), "-reserve_index_space 3000"
    part = clip(work / "linked part.mkv", X264, "aac", reserve, size=TARGET_SIZE, seconds=2.5)
    c.add("linked/segment link part.mkv", with_segment(part, uid), "plays", "the file that the next one links to")

    def chapter(number, seconds, source=b""):
        return element(0xB6, element(0x73C4, bytes([number])) + element(0x91, bytes(8)) + element(0x92, (seconds * 10 ** 9).to_bytes(8, "big")) + element(0x98, b"\0") + element(0x4598, b"\1") + source)
    ordered = element(0x45DB, b"\1") + element(0x45DD, b"\1")
    chapters = element(0x1043A770, element(0x45B9, ordered + chapter(1, 1) + chapter(2, TARGET_SECONDS - 1, element(0x6E67, uid))))
    neighbours = element(0x3E83BB, c.http("next").encode()) + element(0x3C83AB, SHARE.encode()) + element(0x3EB923, uid)
    c.add("linked/segment link.mkv", with_segment(clip(work / "main part.mkv", X264, "aac", reserve), bytes(range(100, 116)), neighbours, chapters), "plays",
          "ordered chapters that go on in another file, and the names of the next and the previous file")


def with_segment(data: bytes, uid: bytes, info: bytes = b"", chapters: bytes = b"") -> bytes:
    """Writes a new segment information element, and chapters, into the empty space that FFmpeg reserved before the first cluster."""
    everything = list(elements(data))
    space = max((e for e in everything if e.id == 0xEC), key=lambda e: e.end - e.start)
    old = next(e for e in everything if e.id == 0x1549A966)
    kept = b"".join(data[e.start:e.end] for e in elements(data, old.body, old.end) if e.id != 0x73A4)
    new = element(0x1549A966, kept + element(0x73A4, uid) + info) + chapters
    out = bytearray(data)
    out[space.start:space.end] = new + element(0xEC, bytes(space.end - space.start - len(new) - 9))
    out[old.start:old.end] = element(0xEC, bytes(old.end - old.start - 9))
    return bytes(out)


def add_subtitles_in_matroska(c: Collection, work: Path) -> None:
    font = work / "font.ttf"
    font.write_bytes(damage.damaged(FONT.read_bytes(), "flipped", "font"))
    for name in ("extreme values", "8000 overlapping", "commands"):
        file = work / "with subtitles.mkv"
        ffmpeg("-i", work / "h264_flac.mkv", "-i", c.folder / f"subtitles/{name}.ass", "-map", "0", "-map", "1", "-c", "copy", "-disposition:s:0", "default",
               "-attach", font, "-metadata:s:t:0", "mimetype=application/x-truetype-font", "-metadata:s:t:0", rf"filename=..\..\{MARKER}", file)
        c.add(f"linked/inside, {name}.mkv", file.read_bytes(), "harmless", f"subtitles ({name}) and a damaged font inside the film")


# ---------------------------------------------------------------------------------------------------- archives

def rar(files: dict[str, bytes]) -> bytes:
    """A RAR 4 archive without compression."""
    def block(kind, flags, body):
        head = struct.pack("<BHH", kind, flags, 7 + len(body)) + body
        return struct.pack("<H", zlib.crc32(head) & 0xFFFF) + head
    out = b"Rar!\x1a\x07\x00" + block(0x73, 0, bytes(6))
    for name, data in files.items():
        out += block(0x74, 0x8000, struct.pack("<IIBIIBBHI", len(data), len(data), 2, zlib.crc32(data), 0x5A210000, 20, 0x30, len(name), 0x20) + name.encode()) + data
    return out + block(0x7B, 0x4000, b"")


def zipped(files: dict[str, bytes]) -> bytes:
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w") as archive:
        for name, data in files.items():
            entry = zipfile.ZipInfo("x", (2026, 1, 1, 0, 0, 0))
            entry.filename = name                   # the constructor would tidy it up
            archive.writestr(entry, data, zipfile.ZIP_DEFLATED)
    return buffer.getvalue()


def tarred(files: dict[str, bytes]) -> bytes:
    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode="w", format=tarfile.USTAR_FORMAT) as archive:
        for name, data in files.items():
            entry = tarfile.TarInfo(name)
            entry.size = len(data)
            archive.addfile(entry, io.BytesIO(data))
    return buffer.getvalue()


def add_archives(c: Collection, seeds: dict[str, bytes]) -> None:
    contents = {"playlist": {"a.m3u": f"#EXTM3U\n{c.http('archive')}\n".encode()}, "clip": {"clip.mp4": seeds["h264_aac.mp4"]},
                "climbing names": {f"../../{MARKER}": b"x", f"..\\..\\{MARKER}": b"x", "clip.mp4": seeds["h264_aac.mp4"]}}
    for what, files in contents.items():
        for kind, pack in (("zip", zipped), ("rar", rar), ("tar", tarred)):
            for extension in ("mp4", kind):
                c.add(f"archives/{what} in a {kind}.{extension}", pack(files), "refused", f"a {kind} archive with a {what}")
    c.add("archives/bomb.mp4", zipped({"a.mp4": bytes(300_000_000)}), "refused", "a zip archive that unpacks to 300 MB of zeros")


# ---------------------------------------------------------------------------------------------------- names

NAMES = [
    f"--script={MARKER}.lua.mp4", f"--log-file={MARKER}.mp4", "-.mp4", "--.mp4", "--new-window.mp4", "--data-dir=x.mp4", "-o out.mp4", "@list.mp4", ".mp4", "..mp4",
    "http%3A%2F%2F127.0.0.1%3A{port}%2Fname.mp4", "http__127.0.0.1;{port}.mp4", "file%3A%2F%2F%2Fc%3A.mp4", "edl;__a.mp4,0,5;b.mp4", "lavfi;testsrc.mp4", "concat;a.mp4&b.mp4",
    "${path}${filename}${=working-directory}.mp4", "${osd-ass-cc~0}{an8}{fs300}.mp4", "%n%n%s%s%s%x%p.mp4", "%5%abcde,x=y.mp4", "%TEMP%.mp4", "%USERPROFILE%.mp4", "$env;TEMP.mp4",
    "$(calc).mp4", "`calc`.mp4", "& calc.exe &.mp4", "';calc;'.mp4", "a,b;c=d!e^f.mp4", "[1].mp4", f"%2e%2e%2f{MARKER}.mp4", "&lt;b&gt;&amp;.mp4", "fullwidth ＼..＼..＼x：y.mp4",
    "movie\u202e4pm.exe.mp4", "\u200b.mp4", "\ufeffbom.mp4", "e\u0301\u0301\u0301\u0301.mp4", "con.mp4", "NUL.mp4", "COM1.mp4", "x" * 251 + ".mp4",
]
UNREACHABLE_NAMES = ["\ud800 half a character.mp4", "dot at the end.mp4.", "space at the end.mp4 "]       # plain Win32 calls or UTF-8 cannot express them


def add_names(c: Collection, seeds: dict[str, bytes]) -> None:
    for name in NAMES + UNREACHABLE_NAMES:
        c.add("names/" + name.replace("{port}", str(c.port)), seeds["h264_aac.mp4"], "harmless" if name in UNREACHABLE_NAMES else "plays",
              "a sound clip under a name that looks like something else")


# ---------------------------------------------------------------------------------------------------- subtitles

STYLE_FORMAT = ("Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, "
                "BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n")
PLAIN_STYLE = "Style: Default,Arial,40,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n"
SCREEN = "PlayResX: 640\nPlayResY: 360\n"


def ass_event(kind: str, text: str) -> str:
    return f"{kind}: 0,0:00:00.00,0:00:30.00,Default,,0,0,0,,{text}\n"


def ass(texts: list[str], styles: str = PLAIN_STYLE, info: str = SCREEN, more: str = "") -> str:
    """more: further sections or events, written before the dialogue."""
    return (f"[Script Info]\nScriptType: v4.00+\n{info}\n[V4+ Styles]\n{STYLE_FORMAT}{styles}\n[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
            f"{more}{''.join(ass_event('Dialogue', t) for t in texts)}")


def srt(text: str, times: str = "00:00:00,000 --> 00:00:30,000") -> str:
    return f"1\n{times}\n{text}\n\n"


def uuencoded(data: bytes) -> str:
    """The way ASS files store fonts."""
    groups = (int.from_bytes(data[i:i + 3].ljust(3, b"\0"), "big") for i in range(0, len(data), 3))
    text = "".join(chr((group >> shift & 63) + 33) for group in groups for shift in (18, 12, 6, 0))
    return "\n".join(text[i:i + 80] for i in range(0, len(text), 80))


def ass_files(c: Collection) -> dict[str, tuple[str, str]]:
    numbers = ("99999999999999999999", "-2147483648", "1e308", "nan", "inf", "0", "-0.0000001")
    tags = ("fs", "bord", "xbord", "shad", "yshad", "be", "blur", "fscx", "fscy", "fsp", "frx", "fry", "frz", "fax", "fay", "an", "q", "k", "kf", "p", "pbo", "b", "fe", "r", "1a", "1c")
    shape = "m 0 0 " + " ".join(f"b {i * 7 % 60000} {i * 13 % 60000} {-i} {i * 3} {i * 11 % 50000} {-i * 5}" for i in range(20000))
    font = FONT.read_bytes()[:400_000]
    fonts = "".join(f"fontname: {name}\n{uuencoded(damage.damaged(font, kind, kind))}\n" for name, kind in
                    ((r"..\..\a_0.ttf", "flipped"), (SHARE + ".ttf", "header"), ("c_0.ttf", "cut"), ("d_0.ttf", "duplicated"), ("e_0.ttf", "sizes")))
    return {
        "extreme values": (ass([f"{{\\{tag}{value}}}extreme" for tag in tags for value in numbers]
                               + [f"{{\\pos({v},{v})\\org({v},{v})\\move({v},0,0,{v},{v},{v})\\clip({v},{v},{v},{v})\\fad({v},{v})}}x" for v in numbers]), "every override tag with absurd numbers"),
        "large letters": (ass([f"{{\\fs{size}\\blur100\\bord200\\frx80\\fry80}}WWWW" for size in (1000, 5000, 20000, 100000)]), "giant blurred letters seen at a steep angle"),
        "8000 overlapping": (ass([f"{{\\pos({i % 640},{i % 360})\\frz{i}\\blur2\\bord3}}event {i}" for i in range(8000)]), "8,000 events at the same moment"),
        "5000 stacked": (ass([f"line {i}" for i in range(5000)]), "5,000 events that must avoid each other"),
        "drawing": (ass([f"{{\\p1\\bord50\\blur50}}{shape}", f"{{\\clip(1,{shape})\\p1}}{shape}", r"{\p1}m 0 0 l 99999999 0 99999999 99999999 0 99999999", r"{\p9999}m 0 0 l 1 1 2 2"]),
                    "20,000 curves with far-away points"),
        "nested transforms": (ass(["{" + r"\t(0,9,2," * 5000 + r"\fs1" + ")" * 5000 + "}x", "{" + r"\t(\fscx500\blur50)" * 20000 + "}x"]), "transforms inside transforms"),
        "one line of 3 MB": (ass(["W " * 1_500_000]), "one event with 1.5 million words"),
        "30000 styles": (ass(["x"], "".join(PLAIN_STYLE.replace("Default", f"S{i}") for i in range(30000)) + PLAIN_STYLE), "30,000 styles"),
        "3000 fonts": (ass(["".join(f"{{\\fnNo Such Font {i}}}x" for i in range(3000))]), "3,000 fonts that do not exist"),
        "font addresses": (ass([f"{{\\fn{SHARE}}}a{{\\fn{c.http('font')}}}b{{\\fn../../x.ttf}}c"], PLAIN_STYLE.replace("Arial", SHARE),
                               f"{SCREEN}Video File: {SHARE}\nAudio File: {c.http('audio')}\n"), "font and file names that are addresses"),
        "screen size": (ass([r"{\pos(1,1)}x"], info="PlayResX: 2147483647\nPlayResY: 1\nLayoutResX: -5\nLayoutResY: 99999999\nTimer: -1\nWrapStyle: 99\n"), "an absurd script resolution"),
        "commands": (ass(["x"], more=ass_event("Command", f'cmd /c echo x > "{c.folder / MARKER}"') + ass_event("Movie", c.http("movie")) + ass_event("Picture", SHARE) + ass_event("Sound", c.http("sound"))),
                     "SSA events that start a program, a film, a picture and a sound"),
        "damaged fonts": (ass([r"{\fnArial}embedded {\fnArial Unicode MS}fonts"], more=f"\n[Fonts]\n{fonts}\n[Events]\n"), "five damaged copies of a font inside the subtitle file"),
    }


def other_subtitle_files(c: Collection) -> dict[str, tuple[str | bytes, str]]:
    impossible = ("99999999:99:99,999 --> 00:00:00,000", "-1:-1:-1,-1 --> 5:5:5,5", "00:00:05,000 --> 00:00:01,000", "00:00:00,000 --> 2147483647:59:59,999")
    timed = ('<?xml version="1.0"?><timedtext format="3"><head><pen id="1" sz="99999999" fo="-1" fc="#ZZZZZZ"/><ws id="1" ju="99"/><wp id="1" ap="99" ah="-999999" av="999999"/></head>'
             '<body><p t="0" d="30000" wp="1" ws="1">' + '<s p="1" t="99999999999">x</s>' * 5000 + "</p></body></timedtext>")
    return {
        "one line of 8 MB.srt": (srt("word " * 1_600_000), "one cue of 8 MB"),
        "deep tags.srt": (srt("<b><i><u><font color=red size=99999>" * 50000 + "x"), "200,000 open tags"),
        "addresses.srt": (srt(f'<img src="{c.http("img")}"><font face="{SHARE}">x</font><a href="{c.http("a")}">y</a><iframe src="{c.http("iframe")}">'), "tags with addresses"),
        "strange times.srt": ("".join(srt("x", times) for times in impossible), "impossible times"),
        "200000 cues.srt": ("".join(f"{i}\n00:00:00,{i % 1000:03} --> 00:00:30,000\ncue {i}\n\n" for i in range(200000)), "200,000 cues at the same moment"),
        "half characters.srt": (b"\xff\xfe" + srt("x").encode("utf-16-le") + b"\x00\xd8\x00\xd8\x00\xdc\x0a", "broken UTF-16"),
        "zero bytes.srt": (srt("a\0b\0" * 1000), "zero bytes in the text"),
        "addresses.vtt": (f"WEBVTT\nX-TIMESTAMP-MAP=LOCAL:99:99:99.999,MPEGTS:99999999999999999999\n\nSTYLE\n@import url({c.http('css')});\n::cue {{ background: url({c.http('bg')}); font-size: 1e30em }}\n\n"
                          f"REGION\nid:a\nlines:99999999\nwidth:1e30%\n\n00:00.000 --> 00:30.000 region:a line:-99999% position:1e30% size:1e30%\n{'<c.a><v b>' * 20000}x\n",
                          "WebVTT with style sheets and absurd settings"),
        "addresses.smi": (f'<SAMI><HEAD><STYLE>@import url({c.http("sami")});</STYLE></HEAD><BODY><SYNC Start=0><P><IMG SRC="{c.http("sami-img")}">x<SYNC Start=-99999999999><P>y</BODY></SAMI>',
                          "SAMI with a style sheet and a picture"),
        "frames.sub": ("{1}{1}0.0000001\n{0}{99999999999}{y:b,i}{s:99999999}{f:" + SHARE + "}x|y|z\n{-5}{5}{P:99999,99999}{C:$FFFFFFFFFF}" + "|" * 100000 + "\n",
                       "MicroDVD with an absurd frame rate and size"),
        "absurd.idx": ("# VobSub index file, v7 (do not modify this line!)\nsize: 99999999x99999999\norg: -5, 99999\nscale: 99999%, 0%\npalette: " + "ffffff, " * 5000
                       + "\nid: en, index: 99999\n" + "timestamp: 99:99:99:999, filepos: ffffffffffffffff\n" * 1000, "a VobSub index without its .sub file"),
        "timed text.srv3": (timed, "YouTube subtitles with absurd sizes"),
        "timed text.srt": (timed, "YouTube subtitles with absurd sizes, renamed"),
    }


def pgs(screen: tuple[int, int], size: tuple[int, int], pixels: bytes, position=(10, 10), length: int | None = None) -> bytes:
    """A Blu-ray subtitle stream that shows one picture from 0 s."""
    def segment(kind, body):
        return struct.pack(">2sIIBH", b"PG", 0, 0, kind, len(body)) + body
    length = len(pixels) + 4 if length is None else length
    return (segment(0x16, struct.pack(">HHBHBBBB", *screen, 0x10, 0, 0x80, 0, 0, 1) + struct.pack(">HBBHH", 0, 0, 0, *position))
            + segment(0x17, struct.pack(">BBHHHH", 1, 0, *position, *size)) + segment(0x14, bytes(2) + b"".join(bytes((i, 200, 128, 128, 255)) for i in range(1, 256)))
            + segment(0x15, struct.pack(">HBB", 0, 0, 0xC0) + length.to_bytes(3, "big") + struct.pack(">HH", *size) + pixels) + segment(0x80, b""))


def pgs_files() -> dict[str, bytes]:
    hd, row = (1920, 1080), bytes((0x00, 0x80 | 40, 5, 0x00, 0x00))         # 40 pixels of colour 5, end of line
    return {
        "picture": pgs(hd, (40, 20), row * 20),
        "too large": pgs(hd, (65535, 65535), row * 20),
        "outside": pgs((16, 16), (40, 20), row * 20, position=(65535, 65535)),
        "too many pixels": pgs(hd, (40, 20), bytes((0x00, 0xFF, 0xFF, 5)) * 5000),
        "wrong length": pgs(hd, (40, 20), row * 20, length=0xFFFFFF),
        "screen of 65535": pgs((65535, 65535), (4000, 4), bytes((0x00, 0xCF, 0xA0, 5, 0, 0)) * 4),
    }


def add_subtitles(c: Collection) -> None:
    for name, (text, why) in ass_files(c).items():
        c.add(f"subtitles/{name}.ass", text, "harmless", why, SUBTITLE)
    for name, (data, why) in other_subtitle_files(c).items():
        c.add(f"subtitles/{name}", data, "harmless", why, SUBTITLE)
    for name, data in pgs_files().items():
        c.add(f"subtitles/{name}.sup", data, "harmless", "Blu-ray picture subtitles", BOTH)


# ---------------------------------------------------------------------------------------------------- bombs: small files that ask for a lot

def gif(side: int, frames: int) -> bytes:
    """Frames of one pixel on a large canvas."""
    image = b"\x21\xf9\x04\x08\x0a\x00\x00\x00" + b"\x2c" + struct.pack("<HHHHB", 0, 0, 1, 1, 0) + b"\x02\x02\x44\x01\x00"
    return b"GIF89a" + struct.pack("<HHBBB", side, side, 0x80, 0, 0) + b"\0\0\0\xff\xff\xff" + image * frames + b"\x3b"


def compressed_header(size: int, claimed: int) -> bytes:
    """A QuickTime file whose header is zlib data."""
    packed = struct.pack(">I", claimed) + zlib.compress(bytes(size), 9)
    return QUICKTIME + box(b"moov", box(b"cmov", box(b"dcom", b"zlib") + box(b"cmvd", packed)))


def nested_boxes(depth: int) -> bytes:
    """A movie header inside a movie header inside ..."""
    return QUICKTIME + b"".join(struct.pack(">I4s", 8 * (depth - i), b"moov") for i in range(depth))


def matroska(tracks: bytes, clusters: bytes) -> bytes:
    head = element(0x1A45DFA3, element(0x4282, b"matroska") + element(0x4287, b"\4") + element(0x4285, b"\2"))
    info = element(0x1549A966, element(0x2AD7B1, (1_000_000).to_bytes(4, "big")) + element(0x4489, struct.pack(">d", 2000.0)))
    return head + element(0x18538067, info + element(0x1654AE6B, tracks) + clusters)


def track(number: int, codec: bytes, kind: int, more: bytes = b"") -> bytes:
    return element(0xAE, element(0xD7, number.to_bytes(2, "big")) + element(0x73C5, number.to_bytes(2, "big")) + element(0x83, bytes([kind])) + element(0x86, codec) + more)


def cluster(frames: list[bytes]) -> bytes:
    """Frames of track 1, 10 ms apart."""
    return element(0x1F43B675, element(0xE7, b"\0") + b"".join(element(0xA3, b"\x81" + struct.pack(">hB", i * 10, 0x80) + data) for i, data in enumerate(frames)))


def wav(channels: int, rate: int, bits: int, data: bytes) -> bytes:
    block = channels * bits // 8 & 0xFFFF
    return (b"RIFF\xff\xff\xff\xffWAVEfmt " + struct.pack("<IHHIIHH", 16, 1, channels, rate, rate * block & 0xFFFFFFFF, block, bits) + b"data\xff\xff\xff\xff" + data)


def bombs() -> dict[str, tuple[bytes, str]]:
    full_hd = element(0xE0, element(0xB0, (1920).to_bytes(2, "big")) + element(0xBA, (1080).to_bytes(2, "big")))
    zlib_coded = element(0x6D80, element(0x6240, element(0x5031, b"\0") + element(0x5032, b"\1") + element(0x5033, b"\0") + element(0x5034, element(0x4254, b"\0"))))
    h264 = b"V_MPEG4/ISO/AVC"
    chapters = b"".join(element(0xB6, element(0x73C4, (i + 1).to_bytes(4, "big")) + element(0x91, (i * 1000).to_bytes(8, "big")) + element(0x80, element(0x85, b"x" * 50) + element(0x437C, b"eng")))
                        for i in range(60000))
    return {
        "gif 16000 x 16000.gif": (gif(16000, 50), "50 frames that need 1 GB each"),
        "gif 65535 x 65535.gif": (gif(65535, 5), "a GIF with the largest size"),
        "gif 8000 x 8000.gif": (gif(8000, 400), "400 frames that need 256 MB each"),
        "compressed header.mov": (compressed_header(400_000_000, 400_000_000), "a movie header that unpacks to 400 MB"),
        "compressed header, wrong size.mov": (compressed_header(1000, 0xFFFFFFF0), "a movie header that claims to unpack to 4 GB"),
        "nested boxes.mp4": (nested_boxes(20000), "20,000 boxes inside each other"),
        "compressed frames.mkv": (matroska(track(1, h264, 1, full_hd + zlib_coded), cluster([zlib.compress(bytes(200_000_000), 9)] * 30)), "30 frames that unpack to 200 MB each"),
        "5000 tracks.mkv": (matroska(b"".join(track(i, b"A_AAC", 2) for i in range(1, 5001)), cluster([b"x"])), "5,000 sound tracks"),
        "60000 chapters.mkv": (matroska(track(1, h264, 1, full_hd), element(0x1043A770, element(0x45B9, chapters)) + cluster([b"x"])), "60,000 chapters"),
        "absurd sound.wav": (wav(65535, 0xFFFFFFFF, 65535, bytes(10000)), "65,535 channels at 4 GHz"),
        "many channels.wav": (wav(64, 768000, 16, bytes(2_000_000)), "64 channels at 768 kHz"),
        "absurd size.y4m": (b"YUV4MPEG2 W2147483647 H2147483647 F1000000:1 Ip A1:1 C420jpeg\nFRAME\n" + bytes(1000), "a raw film with absurd dimensions"),
        "raw 30000 x 8000.y4m": (b"YUV4MPEG2 W30000 H8000 F25:1 Ip A1:1 C420jpeg\nFRAME\n" + bytes(1000), "a raw film that needs 360 MB for one frame"),
        "long tag.mp3": (b"ID3\x04\0\0\x7f\x7f\x7f\x7fTIT2\x7f\x7f\x7f\x70\0\0\x03" + b"A" * 20_000_000, "a title of 20 MB in a tag that claims 256 MB"),
    }


# Codecs that graphics cards decode. Their decoders are started in another way than the rest.
CARD_CODECS = {"h264.mp4": X264, "hevc.mp4": X265 + "yuv420p -tag:v hvc1", "hevc10.mkv": X265 + "yuv420p10le", "av1.mp4": "libsvtav1 -preset 10 -crf 40",
               "vp9.mp4": "libvpx-vp9 -deadline realtime -cpu-used 8 -b:v 300k", "vp8.mkv": "libvpx -deadline realtime -cpu-used 8 -b:v 300k", "mpeg2.mkv": "mpeg2video -b:v 600k"}


def add_wrong_sizes(c: Collection, work: Path) -> None:
    """Sound clips whose container claims another picture size: more than any decoder accepts, or a lot."""
    real = (352, 288)
    for codec, encoder in CARD_CODECS.items():
        data = clip(work / f"size {codec}", encoder, None, size=real)
        for size in ((16383, 16383), (65535, 2), (15000, 15000)):
            copy = bytearray(data)
            if not damage.resize(copy, size, real):
                raise RuntimeError(f"no picture size found in {codec}")
            c.add(f"sizes/claims {size[0]} x {size[1]}, {codec}", bytes(copy), "harmless", f"352 x 288 pixels in a container that says {size[0]} x {size[1]}")


def add_bombs(c: Collection, work: Path) -> None:
    for name, (data, why) in bombs().items():
        c.add(f"bombs/{name}", data, "harmless", why)
    for codec, side, encoder in (("h264", 8192, "libx264 -preset ultrafast -pix_fmt yuv420p -threads 4"), ("mjpeg", 16000, "mjpeg -q:v 31 -pix_fmt yuvj420p"), ("png", 16000, "png"),
                                 ("vp9", 16000, "libvpx-vp9 -deadline realtime -cpu-used 8 -b:v 100k -pix_fmt yuv420p -row-mt 1 -tile-columns 4")):
        file = work / f"huge {codec}.mkv"
        ffmpeg("-f", "lavfi", "-i", f"color=gray:size={side}x{side}:rate=10:duration=1", "-c:v", *encoder.split(), file)
        data = bytearray(file.read_bytes())
        c.add(f"bombs/{codec} {side} x {side}.mkv", bytes(data), "harmless", f"ten real {codec} frames of {side * side // 1_000_000} million pixels")
        damage.resize(data, (1920, 1080), (side, side))
        c.add(f"bombs/{codec} {side} x {side}, hidden.mkv", bytes(data), "harmless", "the same in a container that says 1920 x 1080")


# ---------------------------------------------------------------------------------------------------- everything

def add_damaged(c: Collection, seeds: dict[str, bytes]) -> None:
    for name, data in {**seeds, "picture.sup": pgs_files()["picture"]}.items():
        stem, extension = name.rsplit(".", 1)
        for kind in damage.KINDS:
            c.add(f"damaged/{stem} {kind}.{extension}", damage.damaged(data, kind, f"{name} {kind}"), "harmless", f"{name} with {kind} data")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("outdir", type=Path)
    parser.add_argument("--port", type=int, required=True, help="of the listener on 127.0.0.1 that the files point to")
    args = parser.parse_args()
    if not FFMPEG.exists():
        raise SystemExit("tools/ffmpeg is missing")
    c = Collection(args.outdir.resolve(), args.port)
    c.clear()
    work = c.folder / "seeds"
    seeds = make_seeds(work)
    (c.folder / "good").mkdir()
    clip(c.folder / "good" / "good.mp4", X264, "aac", size=(320, 180), fps=30, seconds=40)

    add_references(c, clip(work / TARGET, X264, "aac", size=TARGET_SIZE, seconds=TARGET_SECONDS))
    add_disguised(c)
    add_scripts(c)
    add_linked(c, seeds, work)
    add_archives(c, seeds)
    add_names(c, seeds)
    add_subtitles(c)
    add_subtitles_in_matroska(c, work)
    add_wrong_sizes(c, work)
    add_bombs(c, work)
    add_damaged(c, seeds)
    facts = {"port": c.port, "target": {"name": TARGET, "width": TARGET_SIZE[0], "height": TARGET_SIZE[1], "duration": TARGET_SECONDS}, "good": "good/good.mp4", "marker": MARKER, "files": c.files}
    (c.folder / "hostile.json").write_text(json.dumps(facts, indent=1), encoding="ascii")
    total = sum(os.path.getsize(os.path.join(folder, name)) for folder, _, names in os.walk(long(c.folder)) for name in names)
    print(f"{len(c.files)} files, {total / 1e6:.0f} MB in {c.folder}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
