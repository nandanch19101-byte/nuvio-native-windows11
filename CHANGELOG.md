# Nuvio Native (Windows 11) — Changelog

## 2026-12-29 (v1.6)

### High Quality UI, Posters & Auth Privacy
- **High-Quality Defaults on Windows (`src/ajustes_ux_padrao.inc`, `src/tex_cache.c`, `src/artehero.c`):** Defaulted image quality to **Alta** (`2`), GPU effects to **Completos** (`1`), glass interface to **Ligado** (`0`), frosted glass to **Ligado** (`1`), glass quality to **Alta** (`2`), and switched Windows mipmap filtering to trilinear (`GL_LINEAR_MIPMAP_LINEAR`).
- **`original` Posters with Automatic Fallback (`src/artetamanho.c`, `src/tex_cache.c`):** When high image quality is enabled on Windows, TMDB images/posters request `original` by default (without downscaling metahub backgrounds/episode stills) and automatically fall back to the regular requested URL if downloading `original` fails.
- **TorBox / Debrid Logout Fix (`src/debrid.c`, `src/ajustes.c`, `src/ajustes.h`, `src/sync.c`):** Logging out now clears `chaveLocal`/`debLocal` and deletes `debrid.txt` plus the signed-out user's profile-scoped `debrid-<user>-p*.txt` files before `sessao_sair()`, preventing TorBox/debrid keys from persisting to other accounts on the same device.
- **Default Home Rows (`src/fileiras.h`):** Set `FIL_LIMITE_PADRAO` to `18` on Windows (`_WIN32`).
- **Washed-Out Video Color Fix (`src/video.c`):** Replaced `tone-mapping=bt.2446a` / `target-peak=auto` with explicit SDR GLES target settings (`target-prim=bt.709`, `target-trc=srgb`, `target-peak=203`, `tone-mapping=bt.2390`, `hdr-compute-peak=no`, `video-output-levels=full`).
- **Update Checker Version Bump (`src/main.c`):** Bumped release check threshold from `v1.5` to `v1.6` so `v1.5` users receive the update notification and `v1.6` users do not self-notify.

---

## 2026-12-24 (v1.5)

### Performance, Playback & UI Fixes
- **60 FPS UI During 24 FPS Playback:** Kept `SDL_GL_SetSwapInterval(1)` (VSync) on Windows during `playerUi` instead of switching to `SwapInterval(0)` + `SDL_Delay()`, and enabled `timeBeginPeriod(1)` (`-lwinmm`) for 1 ms timer precision.
- **Dynamic FBO Resolution:** Sized `libmpv`'s GL FBO dynamically to the smaller of video dimensions and drawable window size (`640x360`..`3840x2160`) instead of a hardcoded `1920x1080` fallback.
- **Subtitle Styling & HDR Tone Mapping:** Wired `video_legenda_estilo()` to `libmpv` subtitle properties (`sub-font-size`, `sub-color`, `sub-back-color`, `sub-border-size`, `sub-shadow-offset`, `sub-border-color`, `sub-pos`, `sub-delay`, `sub-bold`) and enabled `tone-mapping=bt.2446a` + `target-peak=auto`.
- **Clean Shutdown:** Added `video_encerrar()` on exit after `app_encerrar()`.

### New Features
- **Full/Windowed Toggle (`F11` / `Alt+Enter`):** Switch cleanly between borderless fullscreen and a centered `1280x720` resizable window.
- **P2P Peer & Speed HUD:** Displays `<N> peers · <X.X> MB/s` in the player OSD during active P2P playback, and lifted the 128-file cap on torrent file lists.
- **Windows Media Keys:** Added `SDLK_AUDIOSTOP`, `SDLK_AUDIOPREV`, and `SDLK_AUDIONEXT` handling in `player.c`.
- **In-App Update Checker:** Async startup check against GitHub Releases (`releases/latest`) with an in-app toast when a newer version is available.

---

## 2026-12-23

### Video Compatibility & Smoothness Fixes
- **Hybrid-GPU Adapter Hints (`win32/win_sys.c`):** Exported `NvOptimusEnablement = 1` and `AmdPowerXpressRequestHighPerformance = 1` so Windows + ANGLE target the discrete GPU on Optimus / AMD PowerXpress laptops.
- **ANGLE OpenGL ES 3.0 Upgrade (`src/main.c`):** Requests ANGLE GLES 3.0 first on Windows with automatic fallback to GLES 2.0, adds optional `NUVIO_ANGLE_PLATFORM` env var (`ANGLE_DEFAULT_PLATFORM`), and logs `GL_VENDOR | GL_RENDERER | GL_VERSION` at startup.
- **`libmpv` Hardening & Diagnostics (`src/video.c`):** Narrowed `hwdec-codecs` to `h264,hevc,vp9,av1`, set `opengl-pbo=no`, `vd-lavc-dr=no`, `fbo-format=rgba8`, passed `internal_format = 0` in `mpv_opengl_fbo`, checked FBO completeness and throttled `mpv_render_context_render()` errors, reset `GL_PIXEL_UNPACK_BUFFER` / unpack row/skip state (GLES3) + `GL_UNPACK_ALIGNMENT = 4`, avoided `0x0` FBO reallocations, and logged `hwdec-current` / `video-codec` / `pixelformat` / `hw-pixelformat` on file load and change (plus a hint for `NUVIO_HWDEC=cuda-copy` / `no` on error).
- **Complete GL State Restoration (`src/gfx.c`):** `gfx_restaurar_gl()` now also restores `glColorMask`, `GL_ELEMENT_ARRAY_BUFFER = 0`, `GL_UNPACK_ALIGNMENT = 4`, and `glBindTexture(GL_TEXTURE_2D, 0)`.
- **Frame Pacing & Smoothness (`src/main.c`, `src/video.c`):** Kept `SDL_GL_SetSwapInterval(1)` constant on Windows (no mid-playback VSync toggling), skipped manual `SDL_Delay` in `player_frame_wait()` on Windows, and configured `video-sync=audio`, `interpolation=no`, `bilinear` scalers, `dither-depth=auto`, and `demuxer-readahead-secs=20`.
- **Scanline / Interlaced Corruption Fix:** Switched `libmpv` hardware decoding default from zero-copy `d3d11va` to `"d3d11va-copy,dxva2-copy,auto-copy"` (with optional `NUVIO_HWDEC` override) and reset `GL_UNPACK_ALIGNMENT` to `4` before `mpv_render_context_render()`, fixing horizontal scanline artifacts on affected Windows GPUs/drivers.

---

## 2026-12-07

### P2P Streaming, Auth & Performance
- **Embedded P2P Torrent Streaming (`libsbengine.dll`):** Ported `libsbengine.dll` (`0.1.5 / libtorrent 2.0.12.0`) from `stremio-origin-win11` via an `NV_P2P_SBENGINE` `P2pmOps` adapter in `src/p2pmotor_motor.c`, with non-zero `windowBytes` and `uploadBps` defaults in `sb_criar()`. Verified live peer discovery, metadata resolution, and local HTTP streaming.
- **QR Login Fix:** Updated `TV_LOGIN_WEB_BASE_URL` and `deploy/app/art/nuvem.txt` to `https://nuvio.tv/tv-login` so `start_tv_login_session` returns valid QR login codes and URLs.
- **Auto Memory Profile (Free System RAM):** Replaced the fixed 2 GB memory cap with dynamic scaling from `GlobalMemoryStatusEx` (`ullAvailPhys`) for both `tex_cache.c` (48–256 MB texture budget) and `video.c` (`libmpv` demuxer buffer 24–150 MiB, back-buffer 8–50 MiB, 2–8 decoder threads), plus FBO cleanup on stop.
- **Live RAM Usage Meter:** Fixed `rssMB()` in `src/main.c` using `GetProcessMemoryInfo` (`-lpsapi`) so the top-right performance meter displays actual working-set RAM instead of `0 MB`.

### Playback, UI & Privacy
- **Video Crop / Stretch Fix:** Returned `0` from `video_recorte_fonte()` in `src/video.c` to prevent recursive `video-crop` / `dwidth` feedback loops, letting `player.c` handle aspect fitting cleanly.
- **Internal Player Only:** Removed external player support and startup prompt (`src/main.c`, `src/extplayer.c`, `src/ajustes.c`) to standardize on the built-in `libmpv` player.
- **Cast Click Browser Search:** Clicking or pressing `Enter` on an actor in `detail.c` opens their IMDb search (`https://www.google.com/search?q=<actor>+imdb`) in the default browser via `ShellExecuteA` (with Cinemeta fallback in `src/pessoa.c`).
- **Remote Log & Crash Uploads Disabled:** Disabled `ajustes_envio_auto()`, hid log-upload settings, and guarded `avisos_enviar_*()` under `NV_WINDOWS`.
- **Documentation:** Added `HANDOFF_WIN11.md` (Why / What Changed / How It Works).

---

## 2026-12-04

### Playback & Video Engine (`libmpv`)
- **Built-in `libmpv` Video Player:** Integrated `libmpv` (`vo=libmpv`, ANGLE OpenGL ES 3.0 FBO texture rendering) as the default built-in native player at startup.
- **Hardware Acceleration Enabled by Default:** Enabled hardware-accelerated decoding (`d3d11va,d3d11va-copy,auto-safe` with `hwdec-codecs=all`).
- **Upright Video Orientation:** Fixed inverted video rendering (`MPV_RENDER_PARAM_FLIP_Y = 0`) so playback renders right-side up.
- **Pause / Unpause Fix:** Fixed a freeze/stuck-pause bug where `video_tocando()` ignored `g_mpv_pausado`; `video_tocando()` now checks `!g_mpv_pausado` and `video_pausar()` updates state synchronously.
- **Aspect Ratio & Crop Fix:** Disabled `libmpv`'s internal letterboxing (`keepaspect=no`) and switched observed video dimensions to display size (`dwidth` / `dheight`).

### Windowing, UI & Utilities
- **Borderless Fullscreen Launch & Auto-Hide Controls:** Borderless fullscreen (`SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_BORDERLESS`) with auto-hiding top-right macOS-style Minimize and Exit buttons.
- **Application Icon & Cloud Keys:** Added `win32/nuvio.ico` (`win32/app.rc`), Nuvio Cloud API keys, and `add-addons.bat`.
