# `qtape` — Terminal Audio Deck & Studio Monitor

Offline-first, zero-telemetry Winamp-inspired terminal audio player and real-time studio metering workbench using strictly the terminal's default palette (`"default"` + 16-color `"ansi:*"` indices).

Pairs a left-hand modular deck stack (**8-row Head Unit**, **10-band PCM Equalizer**, and **Playlist Editor**) with a right-hand **24-band FFT + EBU R128 LUFS / Phase Correlation** deck and a 7-mode **Scope / Goniometer / Spectrogram / Lyrics / Album Art** wing—or collapses into a **3-row Shade Mode** (`0`) built for `tmux` / `zellij` splits.

| Audio Source | Badge | Backend | Requirement |
| :--- | :--- | :--- | :--- |
| Media files / playlists / URLs | `FILE` / `LIVE` | `QMediaPlayer` → `QAudioBufferOutput` → `DspProcessor` → `QAudioSink` | Qt Multimedia (FFmpeg backend) |
| Live audio loopback / mic | `MON` | `QAudioSource` (`--monitor`, feedback-free bypass) | Qt Multimedia |
| Audible synth & focus album | `DEMO` | Deterministic 6-track C++ PCM synth (`--demo`, incl. Brownian focus noise) | None (audible with Qt Multimedia) |

## Usage

```sh
./build/apps/qtape/qmltui_qtape [--demo] [--monitor] [--device <name>] [--shade] [--skin <classic|amber|neon|tape>] [--volume <0-100>] [--no-state] [media...]

./build/apps/qtape/qmltui_qtape ~/Music/album/          # directory (recursive, sorted, background tag scan)
./build/apps/qtape/qmltui_qtape mix.m3u8 radio.pls      # M3U / M3U8 / PLS playlists
./build/apps/qtape/qmltui_qtape https://host/stream.mp3 # live stream URL
./build/apps/qtape/qmltui_qtape --monitor               # live system loopback / microphone studio monitor
./build/apps/qtape/qmltui_qtape --shade ~/Music         # 3-row Shade Mode strip for tmux / zellij
./build/apps/qtape/qmltui_qtape --demo                  # audible 6-track procedural synth & focus album
```

## Controls

| Key | Action |
| :--- | :--- |
| `Space` / `C` | Play or pause |
| `Z` / `X` / `C` / `V` / `B` | Previous (`Z`, respects shuffle history), Play (`X`), Pause (`C`), Stop (`V`), Next (`B`) |
| `←` / `→` | Seek ±5 s (`Shift+←/→` seeks ±30 s) |
| `+` / `-` / `M` | Volume ±5 % / Mute |
| `,` / `.` | Real stereo balance 10 % L/R (click `BAL` to center) |
| `;` / `'` / `\` | Playback speed `-0.1x` / `+0.1x` / reset `1.0x` |
| `I` / `O` / `U` | Set **A-B Loop** start (`I`), end (`O`), or clear (`U`) |
| `S` / `R` | Toggle Shuffle Bag (`SHUF`) or cycle Repeat (`OFF` → `ALL` → `ONE`) |
| `L` | Open **Load / Browse Media** dialog (live folder browser, `~` expansion, URL, Demo Album, Monitor) |
| `J` or `/` | Open **Jump to File** fuzzy playlist search (`Enter` play, `Ctrl+E` queue) |
| `↑` / `↓` / `Enter` / `E` | Navigate playlist, play (`Enter`), or toggle Play-Next Queue (`E`) |
| `Alt+↑` / `Alt+↓` / `Del` / `Ctrl+S` | Reorder track, remove track (`Del`), or save playlist (`qtape.m3u8`) |
| `0` | Toggle **3-row Shade Mode** (`tmux` / `zellij` compact bar) |
| `1` / `2` / `3` / `4` / `5` | Toggle Main Deck (`1`), Playlist (`2`), Spectrum/LUFS (`3`), Visualizer Wing (`4`), **10-Band EQ** (`5`) |
| `Y` | Cycle 10-band EQ preset (`FLAT`, `ROCK`, `ELECTRONIC`, `JAZZ`, `VOCAL`, `BASS BOOST`, `LATE NIGHT`) |
| `W` | Cycle Wing Mode (`Stereo Scope` → `Phosphor CRT` → `Radial Scope` → `XY Goniometer` → `Spectrogram` → `Synced Lyrics` → `Album Art`) |
| `F` / `G` | Freeze/Hold oscilloscope (`F`) · Toggle `L/R` vs `Mid/Side` (`G`) |
| `[` / `]` and `{` / `}` | Step oscilloscope Low-Pass Filter cutoff (`[`/`]`) and Timebase (`{`/`}`) |
| `A` / `T` / `K` | Braille dot color blend (`A`) · Elapsed/Remaining clock (`T`) · Cycle 4 ANSI skins (`K`: `CLASSIC`, `AMBER AMP`, `CYBER NEON`, `TAPE DECK`) |
| `?` / `H` / `Q` / `Esc` | Shortcut help (`?`/`H`) · Close open dialog or quit (`Q`/`Esc`) |
