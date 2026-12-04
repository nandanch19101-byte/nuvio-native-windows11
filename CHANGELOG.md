# Nuvio Native (Windows 11) — Changelog

## 2026-12-04

### Playback & Video Engine (`libmpv`)
- **Built-in `libmpv` Video Player:** Integrated `libmpv` (`vo=libmpv`, ANGLE OpenGL ES 3.0 FBO texture rendering) as the default built-in native player at startup (`Native Player (Built-in libmpv)`).
- **Hardware Acceleration Enabled by Default:** Enabled hardware-accelerated decoding (`d3d11va,d3d11va-copy,auto-safe` with `hwdec-codecs=all`).
- **Upright Video Orientation:** Fixed inverted video rendering (`MPV_RENDER_PARAM_FLIP_Y = 0`) so playback renders right-side up.
- **Pause / Unpause Fix:** Fixed a freeze/stuck-pause bug where `video_tocando()` ignored `g_mpv_pausado` and `player.c` reset `tocando = 1` on the next frame, causing subsequent clicks/Space presses to keep sending `pause = 1`. `video_tocando()` now checks `!g_mpv_pausado` and `video_pausar()` updates state synchronously.
- **Aspect Ratio & Crop Fix:** Disabled `libmpv`'s internal letterboxing (`keepaspect=no`) so `player.c`'s `aspectoVisivel()` handles aspect ratios cleanly without double black bars; switched observed video dimensions to display size (`dwidth` / `dheight`); and wired `video_janela_fonte()` to `mpv`'s `video-crop` property for zoom/fill modes.

### Windowing, UI & Controls
- **Borderless Fullscreen Launch:** Updated SDL window creation to launch in borderless fullscreen (`SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_BORDERLESS`).
- **Auto-Hiding Top-Right Window Controls:** Added macOS-style Minimize and Exit buttons at the top-right corner that automatically hide during video playback and reappear on mouse movement or keyboard input.
- **Application Icon:** Added `win32/nuvio.ico` and embedded it via `win32/app.rc` for both `nuvio-native.exe` and `installer.exe`.

### Nuvio Cloud, Auth & Utilities
- **Nuvio Cloud API Keys:** Configured `win32/client_secrets.json` and `art/nuvem.txt` with `https://api.nuvio.tv`, Supabase publishable key, and `https://nuvio.tv` for Nuvio Cloud login and sync.
- **Addon Installer Helper:** Included `add-addons.bat` in the release package.
