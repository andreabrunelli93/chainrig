# Changelog

All notable changes to ChainRig. Versions follow [semantic versioning](https://semver.org): small improvements bump the last number (0.2.1), new major features the middle one.

## [Unreleased]

### Added
- Audio device window at startup: ChainRig opens silent and asks for the output, input, sample rate and buffer size, and plays only after you press **START**. Before, it reopened the last device or the system one, and on a laptop the built-in microphone and speakers could feed back straight away. **Don't ask again** skips the window next time, unless the saved device is missing (ChainRig no longer falls back to the system device silently) or is the computer's built-in microphone and speakers. Turn the question back on in **Settings → Ask for the audio device at startup**.
- Intro animation at startup (5.7 s): the pick spins in, the chainring rolls in and locks around it, CHAINRIG rises letter by letter over a cable, and the version types itself out. Tap to skip; turn it off in **Settings → Play the intro animation at startup**. Audio is not delayed by it.

## [0.6.0] - 2026-12-19

### Added
- **Acoustic Preamp**: stage preamp for an acoustic guitar with a piezo pickup, with body resonances for four body shapes, a feedback notch, a polarity switch, a piezo correction control, a light compressor and a five-band EQ, under **Built-in effects → Acoustic** (also as an AU/VST3 plugin).
- **Blues Driver**: discrete op-amp overdrive with Standard and Custom modes, under **Built-in effects → Distortion / Overdrive** (also as an AU/VST3 plugin).
- **Fuzz Face**: two-transistor fuzz with germanium and silicon versions, a Bias control and the guitar pickup and volume knob simulated in front of it (roll the guitar volume down to clean it up), under **Built-in effects → Fuzz** (also as an AU/VST3 plugin).
- **Uni-Vibe**: photocell phaser with a lamp-driven LFO, Chorus and Vibrato modes, Cancel switch and Speed from the MIDI expression pedal, under **Built-in effects → Modulation** (also as an AU/VST3 plugin).
- **Spectral Freeze**: freeze pedal that follows the guitar and holds each note or chord as a synth pad under what you play, with Gliss between chords and Latch, Momentary and Auto modes (also as an AU/VST3 plugin). On a footswitch in hold mode: each press adds a layer (Latch), hold to keep the pad while you play over it (Auto), double tap to turn it off.
- **Megaphone**: built-in voice pedal for a megaphone, radio, telephone or walkie-talkie voice, with eight factory presets (also as an AU/VST3 plugin).
- **Vocoder**: built-in 20-band vocoder for the voice board; the carrier is a synth played from a MIDI keyboard (any port and channel, sustain pedal) or the guitar. Also as an AU (MIDI-controlled effect) and VST3 plugin.
- **Wall of Fame**: studio reverb with nine modes (Hall, Room, Plate, Church, Spring, Mod, Lo-Fi, Shimmer, Plate 140), Long pre-delay switch, Duck and ten factory presets, under **Built-in effects → Reverb** (also as an AU/VST3 plugin).

### Changed
- HugeSky: Hall, Plate and Room retuned against reference impulse responses: wider stereo image, the Room fills in sooner and sounds less metallic, smoother Plate low end.
- Vocal Harmonizer: the harmony voices sound much less metallic, on sustained notes, with vibrato and on breathy singing.
- Pedal windows: selector labels shrink instead of overlapping when three selectors share a row.

## [0.5.0] - 2026-12-08

### Added
- Ableton Link (tempo only): turn on **LINK** in the Settings menu to share the tempo with other apps on the same computer or network (a sequencer, Ableton Live, a phone app). A tempo you set or tap, or a preset's tempo, goes to the other apps; a tempo changed in another app becomes ChainRig's BPM. No start/stop and no beat position. **LINK n** next to TAP shows how many apps are connected. Off by default; on macOS the first time it may ask for Local Network access.
- Voice board: a second chain for a microphone on another input, with its own 10 slots, 4 footswitches, input gain and MUTE, and its own presets (`Documents/ChainRig/Voice Presets`). **GUITAR | VOICE** in the top bar (where TAP was) switches the screen; both always play. The voice is off until you pick its input in **Settings → Voice input**, and goes mixed on outputs 1-2 or alone on 3-4 (**Settings → Voice output**). Tuner and kill act on the guitar only; REC records the whole mix. Setlist songs can also pick a voice preset. Voice footswitches, MUTE and preset changes can be mapped to MIDI CCs in the settings file.
- Vocal Tune: light live pitch correction for the voice (Speed, Amount, Key, Scale) that keeps vibrato and adds only a few milliseconds of delay, under **Built-in effects → Voice**.
- Vocal Doubler: double tracker for the voice with Double, Detune, Time and Width, under **Built-in effects → Voice**.
- Vocal Harmonizer: up to four harmony voices for the voice board, under **Built-in effects → Voice**. The harmonies follow the key and scale, or the chords you play on the guitar; **Learn the key from the guitar** listens while you play and sets Key and Scale. Each voice has its own interval, level, pan, detune, delay and formant; Tight, Humanize, Dry and Harmony are global. On a footswitch in **hold** mode the harmonies freeze into a pad while the voice carries on.
- Factory presets for built-in pedals: a **Preset** selector in the pedal window, where the footswitch was drawn (it did nothing there). Arrows step through the presets, the middle opens the list, and it shows "Edited" once you turn a knob. In the AU/VST3 plugins they are the plugin's presets in the DAW. Vocal Harmonizer comes with ten: Third & Fifth, Close Third, Low Third, Falsetto Octave, Octave Down, Open Fifths, Wide Doubles, Cabin Choir, Prism Stack, Distant Choir. They leave Key, Scale and Mode as they are.
- Presets: **Rename...** and **Duplicate...** in the preset menu, for both boards. A renamed preset stays selected and setlists that use it follow the new name.
- Rainbow Console: glitch pedal with bit crusher, stutter, reverse and tape faults in time with the preset BPM, under **Built-in effects → Glitch**.
- Hold mode for footswitches: the assigned slots play only while the footswitch is held (touch or MIDI). Rainbow Console glitches on every slice while held and fades back to clean on release.
- Shimmer MoonShine: reverb with a pitch shifter in its feedback loop (+Oct, +5th, +Oct +5th, -Oct), under **Built-in effects → Reverb**.
- Duck knob on DD-3 and HugeSky: the echoes or the reverb step back while you sing or play and come back in the pauses. At 0 (default) nothing changes.
- Double-click a slot (with a mouse) to open its plugin editor. A single click still opens the slot menu; with touch the menu opens right away as before.
- Hints: hold the mouse over buttons, slots, footswitches and meters to see what they do and their MIDI CC.
- Vocal Strip: channel strip for the voice board with Low Cut, a one-knob compressor, De-Ess and a four-band EQ (Low, Mid Freq, Mid, Presence, Air), under **Built-in effects → Voice**.

### Changed
- DD-3: in the tempo modes a tempo change crossfades to the new delay time in 60 ms instead of gliding, so the repeats no longer dive in pitch or click. Turning D.Time or changing Mode works as before.
- macOS: ChainRig tells the system it is a live audio app, so App Nap never slows down MIDI commands while its window is hidden (for example behind another full-screen app), and the Mac does not go to sleep while it is open. The screen can still turn off.
- MIDI commands that take more than 50 ms to be handled are written to `scan.log` (`MIDI  delay`).
- The NAM slot's file browser opens in the last folder you picked a capture or IR from (remembered across restarts), instead of your home folder.
- Footswitches with no slots assigned show their label dimmed and "tap EDIT to assign".
- TAP moved above the board, next to the chain summary.
- The output meter shows one bar per board (guitar, voice) instead of left/right.
- Latency alignment: a chain or a ringing tail that has latency (for example a built-in pedal with oversampling) no longer delays the other sounds at the output.

### Fixed
- Choose plugins: plugins you untick stay out of the list, also after a scan from the advanced list.
- Pedal windows with one row of knobs and a selector or switch below (Whammy, for example): the knob values were hidden under the selector.

## [0.4.1] - 2026-12-02

### Added
- Big Muff Pi: four-transistor fuzz ('73 values) with Volume, Tone and Sustain, under **Built-in effects → Fuzz**.
- EP Booster: JFET clean boost with Boost, +3dB and Bright, under **Built-in effects → Boost**.
- Cry Baby: inductor wah under **Built-in effects → Filter**, its treadle driven by the MIDI expression pedal (or the Treadle knob). An Auto switch turns it into an auto-wah that opens as you play harder (Sens, Decay).
- Phase 90: four-stage JFET phaser with Speed and a Block switch, under **Built-in effects → Modulation**.
- Mu-Tron III: optical envelope filter with Gain, Peak, Level, Mode, Range and Drive, under **Built-in effects → Filter**.
- RAT2: op-amp distortion with a slow op-amp, Distortion, Filter, Volume and a Clip selector (1N914, LED, Off), under **Built-in effects → Distortion / Overdrive**.
- GE-7: seven-band graphic EQ with a Level slider, under **Built-in effects → EQ**. Pedals can now have vertical sliders.
- M-117 Flanger: bucket-brigade flanger with Manual, Width, Speed and Regen, under **Built-in effects → Modulation**.
- Built-in pedals can be built as separate AU/VST3 plugins for a DAW (experimental, `-DCHAINRIG_PLUGINS=ON`, see the README). They are not in the downloads yet.

### Changed
- When a new version is out, the update dialog now opens by itself at startup instead of a line in the status bar.

### Fixed
- Whammy: the upward modes (octave up and the others) sound much less metallic with vibrato, bends and double stops, especially into a distortion.

## [0.4.0] - 2026-12-01

### Added
- Pedalboard view: the signal chain is drawn as a real pedalboard. Pedals sit on a dark board, a cable runs through them from **IN** to **OUT**, empty slots are pedal-shaped outlines with a **+**, and pedals that are off or bypassed turn grey. A small **SW** tag under a pedal shows which footswitch controls it.
- Built-in pedals are now upright, like real pedals (status light, knobs, switches, artwork, name, footswitch), in their window and on the board. Every pedal has its own original artwork.
- Slots that are not built-in pedals get their own picture: an amp head on a 2x12 cab for NAM and amp / IR slots, a capture cartridge for TONE3000, a box coloured by slot type for other plugins, with a paper-tape label showing the slot name.
- HugeSky: algorithmic reverb with Hall, Plate and Room modes, stereo out.
- Carbon Copy: analog bucket-brigade delay (20-600 ms) from a traced schematic, with Mod.
- DD-3: digital delay (12.5-800 ms) with tempo modes that follow the preset BPM and TAP.
- Echoplex EP-3: the echo of its sliding record head (65-750 ms, Sustain, Echo). With Echo at 0 it is the tape machine as before.
- Slow Gear: a Curve selector (Pedal, Linear, Log, Slow start, S-curve).

### Changed
- Slow Gear: longer Attack range (up to about 5 s).
- The slot name and type label are no longer shown on the board; rename and type are still in the slot menu.

## [0.3.0] - 2026-11-29

### Added
- Built-in NAM slot: plays Neural Amp Modeler captures (`.nam`, A1 and A2) and an optional cab IR without a separate plugin. Normalize, Lite (A2), input/output gain, IR on/off, crossfade when the capture changes, resampling for 48 kHz captures. Missing files are looked up by name in `Documents/ChainRig/Tones`. Choose it from the slot menu: **Built-in effects → Amp / Cab → NAM**.
- Built-in pedals, under **Built-in effects** in the slot menu, each with a pedal-style window and the same knobs as the real thing. Most are simulated from their schematics, so drive and compression react to how hard you play:
  - Distortion / Overdrive: Centurion Klone, Tube Screamer, ShredMaster.
  - Dynamics: Dyna Comp (with a Blend knob), Empress Compressor, Slow Gear, Noise Gate.
  - Modulation: Small Clone (with a Vintage switch), SCF Chorus (stereo), TR-2 Tremolo.
  - Delay and tape: Space Echo RE-201, Echoplex EP-3 (tape saturation).
  - Pitch: Whammy and Micro POG (original designs in the style of those digital pedals).
- Noise Gate with **Input Key**: it listens to the clean guitar at the start of the chain, so it can sit after a high-gain drive or amp and still separate notes from noise.
- Footswitch **kill** mode: mutes the guitar while held (touch or MIDI), with a 1.5 ms fade; delay and reverb tails keep ringing.
- MIDI expression pedal (CC 11 by default) for the Whammy treadle, read directly on the MIDI thread.
- New slot type **Tape**, with its own icon.

### Changed
- CI: read-only token by default; only the release job can write.

## [0.2.4] - 2026-11-26

### Changed
- Loading, replacing, moving or removing a plugin, and switching to a preset with a different chain, now fades the chain out and back in (about 8 ms out, 30 ms in) instead of cutting abruptly. The log shows a `FADE` line with the timings.
- Preset switching skips reloading the settings of plugins whose settings are already the same (faster, no glitch from amp captures reloading).

### Added
- Delay and reverb tails ring out on preset change (spillover): the old delays and reverbs keep playing without input for about 12 s and fade out. Can be turned off in Settings.
- Setlists: an ordered list of songs, each with its preset, edited from the preset menu. While a setlist is active, `<` / `>`, MIDI next/previous and Program Change follow the songs, and the preset area shows the song name and number.

## [0.2.3] - 2026-11-26

### Added
- Master output volume knob under the output meter (saved in the settings).
- Tap tempo: **TAP** button in the top bar (shows the BPM) and MIDI CC 87.
- The log (`scan.log`) lists the input/output channels of every plugin loaded.
- Buy Me a Coffee button under the output meter, also in the Settings menu ("Support ChainRig: buy me a coffee..."). It opens the donation page in the browser.

### Fixed
- A bypassed plugin with a mono input and stereo output no longer silences the right channel.
- Connecting or disconnecting a MIDI device no longer rebuilds the chain or stops the recorder.
- The status area has more room: peak load and xruns are no longer cut off. The tempo moved to the TAP button.
- Icon-only buttons (Settings) are now centred.

## [0.2.2] - 2026-11-26

### Added
- Footswitch scenes: each footswitch can be a switch (turns its slots on and off) or a scene (recalls which slots are on and off). Scenes are saved in the preset and can be recalled over MIDI.
- Screenshot in the README, a Buy Me a Coffee button and a GitHub Sponsor button (`.github/FUNDING.yml`).
- App icon: a bike chainring with a guitar pick at two o'clock, black on yellow (`assets/logo.svg`). Used for the Windows executable and taskbar, the macOS app and the README.

## [0.2.1] - 2026-11-26

### Added
- Update notice: a few seconds after launch ChainRig checks the latest GitHub release in the background. If a newer version exists, a tappable line in the status area offers Download, Skip this version or Later. It never shows a popup on its own.
- Settings menu: "Check for updates now", "Check for updates at startup", and the current version.

## [0.2.0] - 2026-11-26

First public release.

### Added
- 10-slot VST3 chain with drag-to-reorder, rename and slot types with icons.
- 4 footswitches that show the names of the slots they control, MIDI foot controller support.
- Gapless preset switching (plugins already loaded are reused).
- Tempo (BPM) per preset, sent to tempo-synced plugins.
- Input strip (level, gain, mute) and output meter with latching clip lights.
- Built-in recorder (24-bit WAV to Downloads).
- YIN tuner that mutes the output.
- Plugin chooser and crash-safe, out-of-process plugin scanning.
- Unsaved-changes indicator and crash recovery.
- Audio health diagnostics (peak block load, xruns).
- Windows (ASIO) and universal macOS builds on GitHub Releases.
