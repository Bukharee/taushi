# WhatsApp Status Splitter

A small macOS app built with the taushi UI library (this repository) and
ffmpeg. Choose or drop a video, click **Split Video**, and it writes a folder of
H.264/AAC MP4 clips that each stay under a **size limit** (default 10 MB) and a
**length limit** (default 60 s), ready to post to WhatsApp Status one after
another.

## Quality-first split

A Mac screen recording is often 100+ MB per minute. Instead of crushing the
bitrate until a long clip fits, the app:

1. Picks a quality target (High 1080p/8 Mbps, Balanced 1080p/4.5 Mbps, Small
   720p/2.5 Mbps). High is the default.
2. Computes the longest clip that fits both limits at that target.
3. Splits the video into equal clips that fit, so a clip gets **shorter**
   before the bitrate is lowered. Bitrate is only reduced when even a 4 s clip
   would not fit the chosen size limit.
4. Encodes each part with two-pass x264 at the target bitrate (with AAC audio,
   30 fps, yuv420p, `+faststart`), then checks the actual file size and retries
   with a proportional bitrate cut if a part ever lands above the limit.

The two limits, quality preset, and output folder (next to the source file,
named `<video name>_whatsapp/`) are visible in the window. The plan card shows
the clip count, clip length and estimated size before encoding starts.

## WhatsApp limits

Research notes checked December 2026: sources disagree on the limits. The
current WhatsApp Help Center material says Status videos can be up to 90
seconds, while older guides cite 60 seconds and 16 MB, 30 MB or larger media
caps. On WhatsApp Web Status, the practical upload cap turned out to be
**10 MB**, so the default size limit is **10 MB** (with **60 seconds** as the
safe length default). Both limits remain editable in the UI for other
platforms or accounts.

References:
- https://faq.whatsapp.com/ (Status video duration limits)
- https://compressvid.io/blog/whatsapp-video-size-limit
- https://allplatforms.io/whatsapp

## Build and install the app

Requirements: macOS 13+, Xcode command line tools, CMake, Python 3 (for the
icon and ffmpeg bundling), and ffmpeg/ffprobe installed with Homebrew for the
build step. The installed `.app` bundles ffmpeg and its dylibs, so it does not
need Homebrew.

```sh
./tools/whatsapp_splitter/build_app.sh
```

The script quits any running copy, removes old installations and stale copies,
then installs exactly one app at:

- `/Applications/WhatsApp Splitter.app`

Identity:
- Bundle identifier: `com.taushi.whatsapp-splitter`
- Current version: `1.1` (build `2`, shown in the window footer)

No staging `.app` or DMG is left behind, so Spotlight/Launchpad only see the
installed copy. The app is ad-hoc code signed for local use and re-registered
with LaunchServices on every install.

## Use

- Open the app, then click the drop area / **Choose Video…**, or drag a video
  file into the window.
- Optionally change **Max file size (MB)**, **Max clip length (seconds)** and
  **Quality**.
- Click **Split Video**. Progress is shown per clip and per pass; **Cancel**
  stops the active ffmpeg process.
- Finished clips are written as `part_01.mp4`, `part_02.mp4`, ... in the shown
  output folder. Use **Open Folder** to reveal them in Finder.

You can also launch the built binary with a video path to prefill it:

```sh
"/Applications/WhatsApp Splitter.app/Contents/MacOS/WhatsApp Splitter" /path/to/video.mov
```

## Command line mode

The same binary has a `--cli` mode, useful for testing or scripting:

```sh
./build/whatsapp-splitter --cli input.mov \
  --size 10 --seconds 60 --quality high --out output-folder
```

## Source layout

- `media.c` / `media.h` — ffprobe wrapper, planning math, two-pass ffmpeg
  encoding, size verification and cancellation. Pure C, no UI dependency.
- `splitter_ui.c` / `splitter_ui.h` — taushi immediate-mode UI: input card,
  limits/quality controls, live plan, progress and results. No allocation in
  the frame path.
- `main.m` — AppKit/Metal host, text stack, file picker, drag and drop,
  background encoding queue and CLI entry point.
- `build_app.sh`, `make_icon.py`, `bundle_ffmpeg.py` — packaging helpers that
  produce a self-contained, signed `.app`, replace any old installation and
  register the single installed copy with LaunchServices.
