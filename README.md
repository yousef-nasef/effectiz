# Effectiz — Drawable Vocal FX VST3 Plugin

**Effectiz** is a VST3 & Standalone vocal multi-effects plugin inspired by ToneDraw — draw vocal effects directly over your waveform instead of manually writing automation clips.

## Included FX Modules (7)
1. **THROW** (Red-Orange) — Tempo-synced stereo/ping-pong delay throws with interactive **4×6 Matrix** (`1/8`, `1/8.`, `1/4`, `1/2` × `TAPE`, `ANLG`, `DIGI`, `PHONE`, `SPACE`, `DARK`) + `SLAP`, `VERB`, and `SPECIAL` presets.
2. **REVERSE** (Sky Blue) — True lookahead reverse-reverb swells (plus real-time rolling fallback during first live DAW pass).
3. **STUTTER** (Golden Yellow) — Beat repeat with `1/8`, `1/16`, `Dry Stutter`, `Triplets`, `Ping Pong`, `Nintendo` (bitcrush), `Hall`, and `Accelerate`.
4. **TAPE** (Hot Pink) — Variable-speed `Stop 1/4`, `Stop 1/2`, `Stop 1 Bar`, `Spin-up 1/4`, `Slow Brake`, `Half 1 Bar`, `Half 2 Bars`, and `Cassette Wobble`.
5. **DEMON** (Electric Violet) — Deep pitch/formant drop (`Full`, `Light`, `Abyss`, `Build`, `Whisper Growl`, `Sub Choir`).
6. **DOUBLER** (Indigo Blue) — Stereo Haas & micro-detune vocal widener (`Wide`, `Tight`, `Lush`, `Octave`, `Haas`, `Lo-Fi Double`).
7. **RISER** (Emerald Mint) — Cinematic **Vocal Riser** (`Classic Swell`, `Pitch Climb`, `Reverse Lift`, `Freeze Tension`, `Gate Build`, `Drop Impact`).

## Dual Audio Input Workflow
- **Live DAW Capture:** Drop Effectiz onto a Vocal Mixer track in FL Studio and press Play. Effectiz automatically captures incoming audio synced to the DAW's BPM and bars.
- **Drag & Drop Audio Import:** Drag any `.wav`, `.mp3`, `.aiff`, `.flac`, `.ogg`, or `.m4a` file directly onto the Effectiz waveform canvas (or click `IMPORT`), preview with `PLAY`/`LOOP`, and export back to FL Studio.

## Exporting Back to FL Studio (`TO DAW`)
- **Drag** the `TO DAW` button straight onto FL Studio's Playlist to render and drop a 24-bit WAV with all effects and tails.
- **Click** the `TO DAW` button to save a 24-bit WAV anywhere on disk.

## Keyboard Shortcuts
- `Space` — Play / Stop preview
- `1` / `2` / `3` / `4` — Draw / Select / Erase / Pan tool
- `Delete` / `Backspace` — Delete selected FX region
- `Ctrl+Z` / `Ctrl+Y` (`Ctrl+Shift+Z`) — Undo / Redo

## Installation (FL Studio)
Run `install_vst3.bat` (or copy `dist\Effectiz.vst3` into `%LOCALAPPDATA%\Programs\Common\VST3\`).
Then in FL Studio: **Options → Manage Plugins → Find installed plugins**.
