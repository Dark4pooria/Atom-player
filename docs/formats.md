# Formats

Tested on 20 and 21 December 2026 with the real `AtomPlayer.exe`: `python tests/e2e/run.py <exe> <media> -k formats:` on the clips that
`python tests/make_media.py <media>` makes (FFmpeg on this PC, mostly 24 s each). For every clip the test checks that it opens with
the right length, that the picture moves and has the right shape (the frame number is read off the screen), that every 10 s skip
forward and back lands on the right frame while paused, and that it plays on afterwards. Files with sound play a second time with
the sound written to a file: a 440 Hz tone at the expected level. **All 153 passed** with the player that is in the 1.0.0 installer.
Five clips are tested without the skips: raw TrueHD, VC-2 and raw H.264 because of the known faults below, RPZA because FFmpeg marks
its key frames wrongly, and a film of a single frame.

| | Tested |
|---|---|
| Containers | MP4, M4V, M4A, M4B, MOV, MKV, MKA, WebM, AVI, MPEG-TS, M2TS, MPEG-PS (.mpg, .vob), MXF, FLV, F4V, 3GP, ASF/WMV/WMA, RealMedia, Ogg/OGV/Opus, NUT, Y4M, DV, CAF, AIFF, AU, WAV, GIF, raw AAC/AC-3/DTS/TrueHD/MP2/MP3/FLAC/AMR/WavPack/TTA/H.264 |
| Video | H.264 (8 and 10-bit; 4:2:0, 4:2:2, 4:4:4, RGB; baseline; interlaced 480i and 1080i; 23.976, 120 fps; 8K), HEVC (8, 10, 12-bit; 4:2:2, 4:4:4; HDR10, HLG; 8K), AV1 (8, 10-bit), VP8 and VP9 (also 10-bit and with alpha), VVC in MP4, MPEG-1, MPEG-2 (4:2:2, interlaced), MPEG-4 Part 2 (Xvid, DivX), MS-MPEG4 v2 and v3 (DivX 3), WMV 1 and 2, H.263, Sorenson FLV1, RealVideo 1 and 2, Theora, ProRes 422 and 4444, DNxHD, DNxHR, CineForm, HAP, DV, FFV1, HuffYUV, UtVideo, v210, uncompressed, MJPEG, JPEG 2000, Cinepak, MS Video 1, QuickTime RLE, RPZA, Sorenson SVQ1, GIF, VC-2 |
| Sound | AAC (up to 7.1), MP3, MP2, AC-3 5.1, E-AC-3 5.1, DTS 5.1, TrueHD 5.1, FLAC (24-bit 192 kHz, 7.1), ALAC, Opus (7.1), Vorbis, WMA 1 and 2, AMR-NB, PCM (8, 16, 24-bit, float, mu-law; 96 kHz 7.1), WavPack, TTA; cover pictures in MP3, FLAC and M4A |
| Cut-off downloads | MP4 (index at the end lost, index in front, in fragments), MKV, WebM, AVI, FLV, TS, WMV, OGV: they play what is there and skip exactly within it |
| Odd files | over 4 GB (MP4 with 64-bit offsets), MKV named .mp4, TS whose clock starts at one hour or starts again, two recordings joined, variable frame rate, anamorphic, rotated phone video, 1x1, 2x2, 16x16, 333x251, 64x2048, 2048x64, a single frame, raw H.264 without any times, 8K with one key frame, 8 sound and 12 subtitle tracks with chapters, cover and font |

The engine tests (`player_tests`) add subtitles beside the film (SRT shown on the picture; ASS, WebVTT, MicroDVD, LRC and VobSub
found and checked before they are loaded), MPEG-TS with far key frames, cut-off AVI without an index and hostile files.

**Refused on purpose**: subtitle files with more than 5,000 lines on the screen at the same moment (a film has about 2,000 in all),
because they would freeze the picture; times that are not written in the usual way count as "always on the screen". SubViewer 1 and
TED caption files are refused too: hardly anybody has them, and they are not checked.

**Known faults**

- Raw TrueHD (`.thd`, without a container): skips land about 0.2 s off, and right after a skip while paused the position can show
  a wrong place (2.4 s instead of 11 s) until it plays on. TrueHD in MKV is exact.
- VVC in MKV: after a skip the picture is one second (31 frames) past the target. VVC in MP4 is exact.
- VC-2 (Dirac): plays, but shows no picture after any jump.
- Raw video streams without times (`.h264`, `.hevc`, `.266`, raw MJPEG): they play from start to end; the arrow keys only bring the message "This file cannot be skipped in".
- Two recordings joined into one `.ts`: the length shown is that of the first one, and skips stay inside it. What happens at the
  join was not examined.

**Not tested**, because this PC has no encoder or sample for them: VC-1 (WMV3, WVC1), WMA Pro and Lossless, RealVideo 3 and 4, Cook,
HE-AAC, AC-4, MPEG-H, DTS-HD MA, Dolby Vision, PGS subtitles, DVD and Blu-ray folders, Bink, Indeo. VVC in MKV and VC-2 above were
tested; skipping was also tried at 0.25x and 4x speed, turned and mirrored, near the end, while files open, and with random keys
(`tests/e2e/test_skipping.py`).
