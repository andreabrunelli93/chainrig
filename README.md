<p align="center"><img src="assets/logo.svg" width="128" alt="ChainRig logo"></p>

# ChainRig

A live-performance host for guitarists: a 10-slot VST3 chain, 4 large touch footswitches,
a tuner, MIDI foot controller support, presets, an output meter and a built-in recorder.
Built with JUCE 9 and C++20 for Windows (ASIO) on touch tablets. It also runs on macOS and Linux.

![ChainRig: the guitar board with ten built-in pedals, the GUITAR and VOICE switch and four footswitches](docs/screenshot.png)

## Download

Get the latest version from the **[Releases page](https://github.com/andreabrunelli93/chainrig/releases/latest)**:

- **Windows** (64-bit): `ChainRig-Windows-x64.zip`. Unzip it and run `ChainRig.exe`. No installer and no extra runtime needed. The app is not code-signed, so Windows SmartScreen may warn you: choose *More info → Run anyway*.
- **macOS** (Apple Silicon and Intel): `ChainRig-macOS.zip`. Unzip it and move `ChainRig.app` to *Applications*. The app is not notarized, so the first time right-click it and choose *Open*, or run `xattr -dr com.apple.quarantine /Applications/ChainRig.app`.

ChainRig checks GitHub for a newer release a few seconds after launch (read-only, no data is sent). When one is available, the status area shows "Update vX.Y.Z available · tap": tap it to open the release page, postpone it, or skip that version. It never interrupts you with a popup. Turn it off or check manually from the Settings menu.

You also need your own VST3 plugins and, on Windows, your audio interface's ASIO driver.

## Features

- **Guitar and voice.** Two pedalboards in one app, for an interface with two inputs: one for the guitar, one for a microphone. **GUITAR | VOICE** in the top bar switches the screen; both always play. Each board has its own 10 slots, 4 footswitches, input gain and MUTE, and its own presets, so the same voice preset can stay loaded while you change guitar presets. The voice board is blue. It is off until you pick its input in **Settings → Voice input**, and it goes either mixed with the guitar on outputs 1-2 or alone on outputs 3-4 (**Settings → Voice output**, if your interface has them). The tuner and kill switches act on the guitar only, and a Noise Gate on the voice listens to the microphone. **VOICE** shows MUTED while the microphone is muted, also from the guitar screen.
- **10-slot serial chain.** Tap a slot to pick a plugin from your list. The same menu opens the plugin's editor, bypasses, replaces, moves or removes it. With a mouse, double-click a slot to open its editor straight away. Empty slots are skipped.
- **Built-in NAM slot.** Plays [Neural Amp Modeler](https://www.neuralampmodeler.com) captures (`.nam`, A1 and A2) without a separate plugin, followed by an optional cab IR (`.wav`, `.aif`, `.flac`). Pick **Built-in effects → Amp / Cab → NAM** from the slot menu. The window shows the capture's name, gear and author, and has **Normalize** (brings captures to a similar volume, from the loudness stored in the file), **Lite** for A2 captures (the smaller model inside the file, for slower computers), input and output gain, and an IR on/off switch. Switching capture crossfades, so it doesn't click. Captures recorded at 48 kHz are resampled when the interface runs at another rate. The slot shows the capture's name. If a preset refers to a capture or IR that isn't at its saved path (for example a preset copied from another computer), ChainRig looks for a file with the same name in `Documents/ChainRig/Tones` and its subfolders.
- **Hints.** With a mouse or trackpad, hold the pointer over a button, a slot, a footswitch or a meter to see what it does and its MIDI CC.
- **Drag to reorder.** Drag a slot onto an empty slot to move it there, or onto an occupied slot to insert it and shift the others. Footswitch assignments follow the plugins.
- **Built-in pedals.** Analog pedals and a tape machine that run inside ChainRig, with the same knobs as the real thing, under **Built-in effects** in the slot menu. See [Built-in pedals](#built-in-pedals) below.
- **Slot name and type.** From the slot menu: **Rename...** (leave empty to go back to the plugin name) and **Type**: amp, cab/IR, drive, compressor, EQ, modulation, delay, reverb, tape, other. The type sets the slot's icon and tag. "Automatic" guesses it from the plugin's category and name. Name and type are stored in the preset.
- **4 large footswitches: switch, scene, kill or hold.** In **switch** mode a footswitch turns its assigned slots on and off and shows their names (for example "DRIVE + DELAY"). A slot assigned to a switch only plays while that switch is on. A footswitch with no slots does nothing and says "tap EDIT to assign".
  In **scene** mode it recalls a snapshot of which slots are on and which are off (for example CLEAN, CRUNCH, LEAD). Only one scene is lit at a time. In edit mode, tap the footswitch and choose **Mode**, then **Save current on/off to this scene**. Scenes are stored in the preset, so every rig has its own.
  In **kill** mode it mutes the guitar for as long as you hold it (touch or MIDI), like a kill switch on the guitar: the cut is at the input, so delay and reverb tails keep ringing. The fade is about 1.5 ms, so rhythmic stutters stay tight without clicking.
  In **hold** mode its slots play only while you hold it (touch or MIDI), and stop as soon as you let go. A pedal made for it, such as Rainbow Console, stays loaded and glitches only while held: on release it fades back to the clean signal in about 8 ms, and every slice while held is a glitch. Any other plugin on a hold footswitch is simply on while held and bypassed otherwise.
- **Tuner** (YIN). It works on the guitar input, before the chain, and mutes the guitar while you tune (the voice keeps playing). It shows the note, octave, cents, frequency and the nearest standard-tuning string.
- **Gapless preset switching.** Plugins already in the chain are kept (even if they move to another slot) and only receive the new settings. New plugins are created while the old chain keeps playing, then the chain is swapped in one step with a short fade (about 8 ms out, 30 ms in), so loading, moving or removing a plugin never clicks. Delay and reverb tails are not affected by the fade.
- **Delay and reverb tails ring out.** When you change preset, delays and reverbs that were playing keep ringing with their old settings (they get no new input) for about 12 seconds and then fade out, while the new preset already plays. If the new preset uses the same delay or reverb with the same settings, it simply carries on. Turn it off in **Settings → Let delay and reverb tails ring out on preset change**. A slot counts as delay or reverb by its type (set it from the slot menu if "Automatic" guesses wrong).
- **Presets.** One readable JSON file (`.chainrig`) per preset, in `Documents/ChainRig/Preset` (guitar) and `Documents/ChainRig/Voice Presets` (voice). A preset stores every plugin with its full state, the bypass states, slot names and types, footswitch modes, assignments and scenes, and (guitar only) the tempo. `<` / `>` and the preset menu act on the board on screen. **Rename...** renames the current preset (setlists that use it follow the new name); **Duplicate...** saves a copy of it under a new name and stays on the current one.
- **Setlists.** An ordered list of songs for the gig, each with its preset (the same preset can be used by several songs). Create one from the preset menu: **Setlist → New setlist...**, add songs, name them and pick their presets. While a setlist is active, `<` / `>`, the MIDI next/previous pedals and Program Change follow the songs, and the preset area shows the song name, its number and the preset. The setlist stops at the first and last song instead of wrapping around. A song can also pick a voice preset (**Voice: no change** leaves the voice as it is). Setlists are small JSON files (`.chainset`) in `Documents/ChainRig/Setlists` that refer to presets by name, so they work on any computer with the same presets. **Setlist → No setlist** goes back to all presets.
- **Unsaved changes.** An amber dot and "UNSAVED" next to the preset name show changes since the last save: plugins loaded, moved or removed, bypass, names, types, footswitch assignments, tempo, and parameter changes inside a plugin. Turning footswitches on and off does not count. Switching preset from the touch screen asks whether to save first. Switching from a MIDI controller never asks, so it cannot block you on stage.
- **Crash recovery.** Every 10 s, if something changed, the full chain is written to a recovery file next to the settings. A clean exit deletes it. If ChainRig closed unexpectedly, the next launch restores the chain as it was and tells you. If restoring itself crashes (for example a plugin that crashes on load), the following launch skips it and opens the last preset instead.
- **Tempo (BPM).** Each guitar preset sends a tempo to the plugins of both boards, so tempo-synced delays and reverbs behave. Set it from the preset menu (**Tempo: 120 BPM...**), or tap it: the **TAP** button above the board (or a MIDI pedal) averages your last taps. Tapping counts as live use, not as an unsaved change.
- **Ableton Link (tempo only).** Turn on **LINK** in the Settings menu (off by default) to share the tempo with other apps on the same network or the same computer: a sequencer, Ableton Live, a phone app. There is no master: a tempo you set or tap in ChainRig, or a preset's tempo, goes to the other apps, and a tempo changed in another app becomes ChainRig's BPM (like a tap, not an unsaved change). Only the tempo is shared: no start/stop and no beat position. The **LINK n** tag next to TAP shows how many apps are connected. On macOS the first time it may ask for **Local Network** access: allow it, or turn it on later in System Settings > Privacy & Security > Local Network. A preset without a tempo keeps the shared one. The DD-3's tempo modes crossfade to the new delay time when the tempo changes.
- **Plugin chooser.** Tick only the plugins you use live. The others are never loaded, which matters if you have hundreds of plugins installed.
- **Crash-safe plugin scan.** Each plugin is scanned in a separate process. If one hangs for more than 30 s or crashes, it is excluded and ChainRig carries on.
- **Input strip** (left): input level after gain of the board on screen (guitar or microphone), with a latching **CLIP** light, an input **gain** knob (-24 to +24 dB, double-tap for 0 dB, saved in the settings) and an input **MUTE**. Muting the input lets delay and reverb tails ring out.
- **Output meter** (right) with one bar per board (**G** guitar, **V** voice), peak hold, a latching **CLIP** light for the real output and a master **volume** knob (-60 dB = muted, up to +12 dB, double-tap for 0 dB, saved in the settings). The meter and the recorder follow the volume. Tap either meter to reset it.
- **Recorder.** **REC** writes the whole mix (guitar and voice, also when the voice goes out on 3-4) to a 24-bit stereo WAV file in your Downloads folder.
- **Low latency.** ASIO on Windows, Core Audio on macOS. The top bar shows the estimated latency, the CPU load, the peak load of a single audio block and the xrun count.

## Built-in pedals

Pick them from the slot menu: **Built-in effects → category → pedal**. They load like any plugin, save into presets, and open a pedal-style window with the knobs. Most are simulated from their schematics: the circuit is solved sample by sample (nodal DK method), so the drive and compression react to how hard you play, unlike an impulse response. Pedal names refer to the circuits they model; the window artwork is original.

| Menu | Pedal | What it is | Controls |
|---|---|---|---|
| Distortion / Overdrive | **Centurion Klone** | Transparent overdrive: the clean signal blended with a germanium-diode clipped path through a dual-gang gain control, active treble, 18 V headroom. The Gain curve is measured against calibrated captures of a hardware unit. | Gain, Treble, Output |
| Distortion / Overdrive | **Tube Screamer** | Op-amp overdrive with silicon diodes in the feedback loop: a 720 Hz high-pass ahead of the clipping keeps the bass tight, the clean signal passes under the soft clipping, then a 723 Hz low-pass and an active tone control. Drive curve and diodes matched to calibrated captures. | Drive, Tone, Level |
| Distortion / Overdrive | **ShredMaster** | High-gain op-amp distortion: two gain stages (up to about 65 dB) that clip on the op-amp rails, silicon diodes to ground, a passive bass/treble stack and a Contour control that scoops the mids (down to about -23 dB around 700 Hz). The original 1 nF filter in the last stage makes it dark. | Gain, Bass, Contour, Treble, Volume |
| Distortion / Overdrive | **RAT2** | Op-amp distortion from schematics of the reference pedal and DIY builds: a non-inverting stage with up to 67 dB of gain and two high-pass legs (60 Hz and 1.5 kHz) that keep the lows cleaner, hard clipping to ground, a passive low-pass Filter and a JFET output buffer. The op-amp is not ideal: its slow slew rate (0.3 V/µs) and limited bandwidth are simulated, so at high gain it rounds off the treble and the pick attack, as the original chip does. Filter and Volume are linear pots, as measured on captures of a hardware unit (DIY documents list log pots); the RAT is loud, so Volume around 2 matches the bypass level. | Distortion, Filter (clockwise = darker, about 32 kHz … 475 Hz), Volume; Clip selector: 1N914 (stock silicon diodes), LED (red LEDs, as in the Turbo version: louder and more open), Off (no diodes: only the op-amp clips) |
| Fuzz | **Big Muff Pi** | Four-transistor sustaining fuzz ('73 "Violet" values from DIY builds of the reference circuit): an input stage, two clipping stages with silicon diodes between collector and base, a passive tone control that scoops the mids around 1 kHz (never flat, like the original), and an output stage. The transistors are simulated with their bias from the 9 V supply, so the clipping is slightly asymmetric. It distorts even at low Sustain (about 22% THD for a -40 dBFS note with Sustain at 2). | Volume, Tone (10 = bright), Sustain |
| Boost | **EP Booster** | Discrete JFET clean boost from schematics of DIY builds of the reference pedal, which is based on a tape-echo preamp: a JFET stage whose source is bypassed by the Boost control, then an emitter follower. About +6.6 dB at minimum and +19 dB at maximum (the maker quotes +3 and +20 dB); the Boost curve is measured on captures of a hardware unit. The JFET is simulated with its square law, so pushed hard it adds mostly second harmonic and clips first on the upper side, as the hardware does. | Boost (little change in the first quarter, most of the gain between 4 and 5, as on the captured unit); +3dB and Bright switches (the original's internal DIP switches, both on by default; Bright off rolls the highs off from about 2 kHz instead of 5 kHz) |
| Filter | **Cry Baby** | Inductor wah from its schematic (classic two-transistor circuit with a 660 mH inductor): the treadle sets how much signal the second transistor feeds back through a 10 nF capacitor, which moves the LC resonance from about 350 Hz (heel) to 1.7 kHz (toe), with a peak about 19 dB above the input. The transistors are simulated, so a strong signal saturates them at the peak. The treadle range and curve follow ten positions measured on captures of a hardware unit (about 800 Hz in the middle); that unit has 5-6 dB more low end than the model. The input buffer of the hardware is left out: the audio interface already provides one. Auto (a ChainRig addition, not on the hardware): a level detector on the input opens the wah from the heel up to the Treadle position as you play harder (Treadle at 10 = the full sweep), an auto-wah on the same circuit. | Treadle (or the MIDI expression pedal; with Auto on, how far the sweep goes), Sens (Auto threshold: -20 dBFS at 0 … -60 dBFS at 10; Treadle position reached 30 dB above it), Decay (Auto return time: 50 ms … 2 s); Auto switch |
| Filter | **Mu-Tron III** | Envelope filter from schematics of DIY builds and the original manual: an input stage whose Gain sets both level and sensitivity, a state-variable filter tuned by two light-dependent resistors, and an envelope follower (precision rectifier, fast attack, slow decay) driving the LED. The original's optocoupler is undocumented: its response (resistance versus LED current, 2.5 ms on, slower off) is modelled on the type used in DIY builds, so the sweep range (Low about 180 Hz-2.8 kHz, High about 400 Hz-6.3 kHz) is an estimate. | Gain, Peak (resonance), Level (added: 10 = original); Mode LP / BP / HP, Range Low / High, Drive Down / Up |
| EQ | **GE-7** | Seven-band graphic EQ from the reference pedal's circuit: each slider sits between the two inputs of a summing op-amp and feeds a series resonance to ground (simulated inductors, gyrators, at 100, 200, 400, 800 Hz, 1.6 and 3.2 kHz; a shelf at 6.4 kHz), so up is a boost and down a cut of about 15 dB. A Level slider (±15 dB), treble emphasis before the EQ and de-emphasis after it (for less hiss), as on the hardware. The scale is the slider position, as printed on the pedal: the real boost or cut is close to it, not exact. | Sliders 100, 200, 400, 800, 1.6k, 3.2k, 6.4k and Level (-15 … +15; double-click = 0) |
| Voice | **Vocal Tune** | Light live pitch correction, an original design. It finds the pitch of your voice (YIN), takes its average over about 180 ms (one vibrato cycle) and pulls that centre to the nearest note of the scale, so a flat or sharp note is corrected while vibrato, slides and phrasing stay as you sing them. The shift is made on a short delay line that jumps exactly one period of your voice at a time, so it has no audible splices and adds only 1.5 ms plus up to one period of delay (about 2-7 ms for most voices, up to 12 ms on a low male note). Put it first on the voice board. Not a robotic effect. | Speed (how fast the note is pulled in: 0 about 1 s, 3 about 0.2 s, 10 within a few tens of ms), Amount, Key, Scale: Chromatic, Major, Minor |
| Voice | **Vocal Strip** | Channel strip for a microphone on the voice board, an original design (not a model of a circuit): a 12 dB/octave low cut, a four-band EQ (low shelf at 120 Hz, a sweepable mid, presence at 4 kHz, air shelf at 10 kHz, each ±12 dB), a one-knob 3:1 soft-knee compressor that keeps a voice around -20 dBFS at the same level, and a de-esser that turns down only what is above 5 kHz when an "s" puts most of the energy up there, so loud vowels pass untouched. | Low Cut (20 … 300 Hz), Comp, De-Ess, Level; Low, Mid Freq (150 Hz … 3 kHz), Mid, Presence, Air |
| Voice | **Vocal Doubler** | Double tracker, an original design in the manner of the studio tape doubler: two copies of the voice, each with a pitch that wanders slowly and at random (like a second take sung again), so its timing drifts by a few milliseconds too. Not a chorus (no regular LFO) and not a pitch shifter (no splices). Stereo out: Width 0 (default) puts both copies on both outputs, because built-in pedals after it read only the left channel; turn Width up only if it is last in the chain or followed by stereo plugins. | Double (copies' level), Detune (up to about ±25 cents), Time (copies around 8-40 ms), Width |
| Voice | **Megaphone** | Lo-fi voice, an original design: megaphone, old radio, telephone or walkie-talkie. A leveller first brings the voice to a steady level (so Drive sounds the same on soft and loud lines), then a band-pass around Tone with the colour of the mode (horn resonances, the 300-3400 Hz phone line with 8-bit mu-law, a narrow walkie band), the mode's saturation, and a small-speaker filter. Noise (hiss, radio crackle) plays only while you sing; in Walkie mode a short squelch burst follows the end of each phrase. A 3:1 expander below -45 dBFS keeps the room and the monitors down in the pauses. Eight factory presets. | Drive, Tone (moves the band one octave down or up), Band (half to twice as wide), Noise, Mix (with the dry voice), Level; Mode: Megaphone, Radio, Telephone, Walkie |
| Voice | **Vocoder** | 20-band channel vocoder, an original design: your voice shapes a carrier band by band. The carrier is a polyphonic synth (8 voices, saw or square, two detuned oscillators per voice) played from a **MIDI keyboard** on any port and channel, sustain pedal included, or the **guitar** itself (the guitar board's input, flattened band by band so the result follows your voice). With no keys held the synth is silent. Sibilance lets the "s" of the voice through on top, and a 3:1 expander below -45 dBFS keeps the room from breathing through the carrier in the pauses. Eight factory presets. As an AU it is a MIDI-controlled effect: insert it on the vocal track and route a keyboard or a software-instrument track to it as its MIDI input. In the plugins there is no guitar, so From Guitar plays the synth. | Level, Dry (the plain voice under it), Sibilance, Response (how fast the bands follow the voice), Formant (shifts the voice's character down or up), Release, Ensemble (detune); From: Synth, Guitar; Wave: Saw, Square; Octave -1/0/+1 |
| Voice | **Vocal Harmonizer** | Harmonies for the voice, an original design: up to four voices made from your own voice, with its formants kept (they sound like you singing a third higher, not like a chipmunk). The notes come from the key and scale (**Harmony from the scale**: each voice a third, fourth, fifth, sixth or octave above or below, inside the scale) or from the chord you are playing on the guitar (**Harmony from guitar chords**: each voice moves to the nearest note of the chord in that direction). The chord is read from the guitar input about 0.2 s after you strum (major, minor and power chords). **Learn the key from the guitar**: play the song for a few seconds (up to 8, or until you close the window) and it sets Key and Scale, which are then saved in the voice preset. Tight 0 lets the voices follow your vibrato and slides, 10 sets them straight on the note. Humanize adds slow, small pitch and timing drift to each voice, like real backing singers. The harmonies come about 4-25 ms after the voice, like a double. On a footswitch in **hold** mode the voices hold the last note as a pad while you keep singing. Stereo out; with Pan in the centre (default) a voice is at full level on both outputs. The per-voice controls are in a panel beside the pedal in its window. **Preset** at the bottom of the pedal picks one of ten starting points (Third & Fifth, Close Third, Low Third, Falsetto Octave, Octave Down, Open Fifths, Wide Doubles, Cabin Choir, Prism Stack, Distant Choir); presets never change Key, Scale or Mode. | Harmony (level of all voices), Dry, Tight, Humanize; Mode, Learn, Key, Scale: Major, Minor, Dorian, Mixolydian, Harmonic minor. Per voice: Interval (Off, ±3rd … ±Oct, Unison), Level, Pan, Detune (±25 cents), Delay (0-60 ms), Formant (±3 semitones) |
| Dynamics | **Dyna Comp** | OTA compressor modelled from its circuit, with treble pre-emphasis, a two-transistor full-wave detector, a fast attack (and its click) and a release of about 1.5 s. Like the hardware it is a bit dark and has little output. | Sustain, Level, Blend (clean signal mixed in for the pick attack; 10 = original) |
| Dynamics | **Empress Compressor** | Studio-style VCA compressor with feedback detection: an original design with the reference pedal's controls (its schematic is not public), transparent, no tone change from the compression. | Input, Output, Mix, Attack (50 µs – 50 ms), Release (50 ms – 1 s), Tone (tilt around 500 Hz); Ratio 2:1 / 4:1 / 10:1, SC HPF |
| Dynamics | **Slow Gear** | Auto swell: each note starts silent and fades in, like a volume pedal. The audio path follows the schematic (a JFET shunting the signal to ground, opened by its gate voltage); the trigger reacts mostly to the pick attack. Like the original, legato notes don't retrigger it: mute the strings and leave about 0.3-0.4 s of silence for the next note to swell again. Put it first in the chain: after a high-gain drive the amplified noise keeps the trigger on and it stops swelling. Built from a redrawn schematic; the exact attack network is simplified. | Sens (threshold: a note peaking at -39 dBFS at 2 … -72 dBFS at 10), Attack (swell of about 50 ms at 0, 0.5 s at 5, 1.7 s at 7.5, 5 s at 10; the swell only keeps rising while the note is above the Sens threshold), Curve: Pedal (the circuit's JFET law, about even in dB), Linear (in amplitude: fast at first, slow at the end), Log (even in dB from -60 dB), Slow start (cubic), S-curve; all take the same Attack time |
| Dynamics | **Noise Gate** | Original design. Silences the hiss and hum between notes. With Input Key on (default), it listens to the clean guitar at the start of the chain instead of the signal reaching its slot, like the send/return loop of a pedal noise suppressor: place it after a high-gain drive or amp and it still opens on the note and closes on the noise. Opens in about 1 ms, holds 40 ms before closing (no chatter on low notes). Mono: place it before stereo effects and before delays and reverbs, or it cuts their tails. | Threshold (-90 … -30 dBFS, 6 dB per step; with Input Key off, set it above the noise of the slot's own input), Decay (time to close, 20 ms … 2 s), Reduction (how much it cuts: 10 = silence), Input Key switch |
| Modulation | **Small Clone** | Bucket-brigade chorus: treble pre-emphasis, anti-aliasing and reconstruction filters around a 1024-stage delay line, a clock swept by a triangle LFO, de-emphasis mixed with the dry signal. The Vintage switch selects the original 1980s values (shorter delay, less wet signal, darker) instead of the 2002 reissue. Made to sit before the amp: the wet path peaks around 5 kHz, as in the circuit. | Rate (0.4 – 9.5 Hz), Depth, Vintage switch |
| Modulation | **SCF Chorus** | Stereo bucket-brigade chorus with compander noise reduction (2:1 before the delay line, 1:2 after it), a linear clock oscillator swept by a comparator LFO. Chorus mode only. | Speed (0.1 – 10 Hz), Width, Intensity, Gain; Stereo |
| Modulation | **TR-2 Tremolo** | VCA tremolo from its schematic: a triangle LFO (90 – 900 ms period) that the Wave control squares off by clipping, and a 10 ms filter on the VCA control so even the square wave doesn't click. | Rate, Wave (triangle → square), Depth |
| Modulation | **Phase 90** | Four-stage JFET phaser from schematics of DIY builds of the reference pedal: four all-pass stages, each with a JFET as a variable resistor, mixed half and half with the dry signal for two moving notches (about 500-1800 Hz and 3-10 kHz). The LFO (0.13-14 Hz) is the original Schmitt-trigger circuit; at high speeds its 47 nF gate filter makes the sweep shallower, as on the hardware. The JFETs are simulated, so they add a touch of distortion, and the output stage clips on hot signals. JFET values are from measured transistors; the internal trimmer is set by choice (centred sweep). About +4.7 dB above bypass, like the circuit. | Speed; Block switch (adds the feedback resistor of the later "block logo" version: one deeper, resonant notch) |
| Modulation | **M-117 Flanger** | Bucket-brigade flanger from schematics of a DIY build of the reference pedal (converted to the MN3007 chip): treble emphasis, a summing stage with a soft diode limiter, a 1024-stage delay line, two reconstruction filters and a mixer that adds the delayed signal to the dry one, for a comb of moving notches. Regen feeds the delayed signal back in phase, for sharper peaks; at maximum it is trimmed just below self-oscillation, as the builder's calibration describes. The clock law (exponential, about 35 kHz … 1 MHz, 15 ms … 0.5 ms of delay) is an approximation: the clock circuit is not simulated. | Manual (delay with Width at 0), Width (sweep depth; above halfway it takes over from Manual), Speed (0.09 … 9.5 Hz), Regen |
| Delay | **Space Echo RE-201** | Three-head tape echo following the original block diagram, on the same tape model as the EP-3: head 1 at 69 – 177 ms, heads 2 and 3 at twice and three times that, Intensity taken before the tone controls, repeats that darken as the tape slows, tape hiss (60 dB S/N), wow and flutter. Past Intensity 7 it self-oscillates, held back by tape and amplifier saturation. No spring reverb. | Input, Rate, Intensity, Echo, Bass, Treble (repeats only), Wow; Heads 1 / 2 / 3 / 2+3 / 1+2 / 1+2+3 |
| Delay | **Carbon Copy** | Analog bucket-brigade delay, from a traced schematic of the reference pedal: treble emphasis, compander (2:1 / 1:2), a 3-pole anti-aliasing filter, four 2048-stage delay chips (20-600 ms), two reconstruction filters, de-emphasis. Dark repeats that get darker at long delays; the clock is swept by a triangle LFO when Mod is on. The response matches the circuit within 0.5 dB up to 3 kHz; the losses inside the delay chips are estimated (no data), tuned so the repeats decay evenly and the pedal only runs away near maximum Regen. | Regen, Mix (dry stays at full level), Delay (20-600 ms), Speed (0.2-2.2 Hz) and Width (internal trimmers on the real pedal), Mod switch |
| Delay | **DD-3** | Digital delay, an original design in the style of the reference pedal (digital, no circuit to model), with its published specifications: 12.5-800 ms in three ranges, 40 Hz - 7 kHz bandwidth inside the feedback loop, so each repeat is slightly darker. Three extra modes follow the preset BPM, the TAP button and Ableton Link: quarter note, dotted eighth, eighth (halved when longer than 800 ms); a tempo change crossfades to the new time in 60 ms. | E.Level, F.Back (up to nearly endless repeats), D.Time, Duck, Mode: S (12.5-50 ms), M (50-200 ms), L (200-800 ms), 1/4, 1/8., 1/8 |
| Reverb | **HugeSky** | Algorithmic reverb, an original design: a 16-line feedback delay network with input diffusion and an allpass inside every line, separate decay times for lows, mids and highs, slow modulation of all lines (so no fixed metallic resonances) and a stereo image as wide as the reference (left and right uncorrelated, with the lowest notes partly shared in Hall, so it stays solid on a mono amp). All three modes were tuned on measured impulse responses of a digital pedal reverb: decay time per octave band within about 7%, tone within about 1 dB, same onset, about the same build-up in the first 300 ms. Room fills up within the first 20 ms like the reference and its tail no longer rings. Mono in, stereo out. | Decay (0.4 … 12 s at 1 kHz), Pre-delay (+0 … 250 ms), Tone, Mod, Mix (up to 5 adds the reverb at full dry level, above 5 lowers the dry: 10 = reverb only), Duck, Mode: Hall, Plate, Room |
| Reverb | **Shimmer MoonShine** | Shimmer reverb, an original design: the HugeSky hall with a pitch shifter in its feedback loop, so every pass of the tail comes back an interval higher (or an octave lower) and the reverb blooms into a choir-like pad. The loop is filtered (Tone) and its gain is kept the same at any Decay, so the effect does not run away; even with everything at 10 the tail dies out. At Shimmer 0 it is a plain hall (the HugeSky hall as it was before its December retuning). Mono in, stereo out. | Decay (0.4 … 12 s at 1 kHz), Shimmer (how much of the shifted tail goes back in), Tone (also the loop's low-pass: lower = shorter climb), Mod, Mix, Interval: +Oct, +5th, +Oct +5th, -Oct |
| Reverb | **Wall of Fame** | Studio reverb, an original design on the HugeSky engine, voiced after measured impulse responses of a popular digital pedal reverb: decay time per octave band within about 5% (10% in the five newer modes), tone within about 1.3 dB, about the same build-up in the first 300 ms and the same stereo width (narrower than HugeSky, with the lows shared by left and right, so it stays solid on a mono amp). Church fills up slowly, in about 200 ms, like a real stone room. Spring is dense and mid-forward, with the lows arriving later than the highs as in a real spring tank. Mod moves the tail like a chorus (up to ±11 cents), Lo-Fi is band-limited at about 3 kHz with light saturation and reduced bit depth, Shimmer adds an octave above in the feedback loop, and Plate 140 is a darker-bottomed, brighter plate. The capture cannot show modulation, the octave or the lo-fi grit: those amounts are design choices. The Decay knob follows a second set of impulse responses taken at known knob positions, so each mode has its own range, as on the real pedal: a quarter turn is about 0.6-1.3 s in every mode, and at full Church reaches about 18 s while Room stops near 5.5 s. The dry signal always passes at full level: Level sets only the reverb. Mono in, stereo out. **Preset** at the bottom of the pedal picks one of ten starting points (Studio Hall, Small Room, Vocal Plate, Cathedral, Surf Spring, Chorus Hall, Lo-Fi Room, Shimmer Pad, Vintage Plate, Ducked Wash). | Decay (range per mode, from about 0.15 s in Room to 18 s in Church, at 1 kHz), Tone, Level (at 10 the reverb is about as loud as the dry signal), Duck, Mode: Hall, Room, Plate, Church, Spring, Mod, Lo-Fi, Shimmer, Plate 140, Long pre-delay switch (+80 ms) |
| Glitch | **Rainbow Console** | Glitch pedal, an original design: four stages in series, one knob each. Crush lowers the bit depth (12 down to 3 bits) and the sample rate (down to about 2 kHz) and is always on. Stutter, Reverse and Tape are events: time is cut into slices of Size, from the preset's BPM, and at the start of each slice the pedal draws whether it becomes a repeat of its first part, the slice just played backwards, or a tape fault (the tape stopping, a warble or short dropouts). Their knobs are the chances (10 = 70%). Every jump of the playback is crossfaded over a few ms, so no clicks. The slice grid starts when the pedal starts, not on the first beat of a bar (ChainRig has no bar position). The same input always gives the same glitches. Put it on a footswitch in **hold** mode to glitch only while you hold it. | Crush, Stutter, Reverse, Tape, Chaos (varies slice lengths, repeat divisions and Crush depth), Mix, Size: 1/32, 1/16, 1/8, 1/4, 1/2 |
| Tape | **Echoplex EP-3** | Physical model of magnetic tape: record pre-emphasis, the tape's hysteresis (Jiles-Atherton), playback-head losses and head bump that depend on the tape speed, wow and flutter. Mostly third-harmonic saturation that grows smoothly with your playing. Plus the echo of the reference unit's sliding record head: 65-750 ms (the range of the modern re-creation; no published figure for the original was found), repeats fed back to the record head with tape losses and soft saturation on every pass, so they darken and break up; at maximum Sustain it runs away and the saturation holds it. With Echo at 0 it is the plain tape machine. | Drive (level compensated), Bias, Wow, Level; Speed 7.5 / 15 / 30 ips; Delay (head position), Sustain, Echo (echo volume) |
| Pitch | **Whammy** | Pitch-shift pedal driven by an expression pedal: heel = your note, toe = the chosen interval. An original pitch shifter in the style of the reference pedal (which is digital, so there is no circuit to model): short grains read from a delay line, each splice placed where the waveform lines up, so single notes stay clean (within 2 cents) and chords work reasonably. About 7.5 ms of delay. | Treadle (or the MIDI expression pedal); Mode: 2 oct up, oct up, 5th up, 4th up, 2nd down, 4th down, 5th down, oct down, 2 oct down, dive bomb |
| Pitch | **Micro POG** | Polyphonic octave generator, an original design in the style of the reference pedal (digital as well): about 65 band-pass filters, each note's phase doubled or halved in its own band, so chords keep their octaves apart. Octaves reach full level 5-14 ms after the pick. The sub octave works on notes up to about 700 Hz (12th fret of the high E string): above that a low note's harmonics are too close together to separate. | Dry, Sub Octave, Octave Up, Filter (low-pass on the octaves only) |
| Amp / Cab | **NAM** | Neural Amp Modeler captures with an optional cab IR (see above). | Capture, IR, levels |

Notes:

- **Level.** With the default knobs each pedal plays close to the bypass level. The Dyna Comp and the Tube Screamer, like the hardware, need Level around 8. The RAT2 matches the bypass with Volume around 2. The EP Booster always boosts (+6.6 dB at minimum), and the Cry Baby, like the real wah, is quieter than the bypass away from its peak.
- **SCF Chorus Stereo switch.** Off (default): both outputs carry dry + effect, safe in a mono chain such as before an amp capture. On: the effect is in anti-phase between left and right, for stereo rigs after the amp (summed to mono it cancels).
- **Space Echo Rate.** Turning it glides the delay time (the motor and the tape have inertia), like the hardware.
- **Echoplex EP-3 Bias.** Low = under-biased tape, dirtier and looser; 5 = properly biased.
- **Vocal Tune.** It is always in the signal path, so its small delay is there even at Amount 0; switching it on and off moves the voice by a few milliseconds and can click, so leave it on and turn Amount down instead. With Chromatic (default) it works in any key; Key and Scale are saved in the voice preset, so pick them only if you keep one voice preset per song.
- **Pedal presets.** Pedals with factory presets show a **Preset** selector at the bottom of their window instead of the footswitch: the arrows step through them, the middle opens the list, "Edited" means you changed a knob since. The chosen settings are stored in the ChainRig preset as usual.
- **Vocal Harmonizer.** Put it after Vocal Tune if you use both. It needs a clear, dry voice: put reverbs and delays after it. With **Harmony from guitar chords** the chord is the last one heard, so the voices keep it while the guitar is quiet. Only voiced notes are harmonized: consonants and breaths stay in the dry voice.
- **Duck** (DD-3, HugeSky, Wall of Fame). Turns the echoes or the reverb down while you sing or play (up to -24 dB at 10) and lets them back in the pauses, within about 0.6-0.8 s. The repeats keep going underneath. At 0 (default) the pedal is exactly as before. It reacts to the input level from about -50 dBFS (full effect at -30 dBFS), so a microphone that picks up a loud stage can keep the effect slightly down.
- **CPU.** Each pedal uses between 0.1% and about 2% of an audio block on a recent laptop.

## Building

JUCE 9.0.6 is downloaded automatically with CMake FetchContent. Use `-DJUCE_PATH=/path/to/JUCE` to build against a local copy instead.

### Windows

Requires Visual Studio 2022 or newer with the "Desktop development with C++" workload, and Git.

```
cmake -B build -A x64
cmake --build build --config Release
```

The executable is `build\ChainRig_artefacts\Release\ChainRig.exe`. It is linked against the static C++ runtime, so no redistributable is needed.

The GitHub Actions workflow in `.github/workflows/build.yml` builds Windows and macOS on every push (zips under *Actions → run → Artifacts*). Pushing a version tag such as `v0.2.0` also publishes both zips as a GitHub Release.

### macOS

Requires the Xcode command line tools (`xcode-select --install`) and CMake (`brew install cmake`).

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
open build/ChainRig_artefacts/Release/ChainRig.app
```

On first launch macOS asks for microphone permission. Allow it, otherwise the guitar input stays silent. You can change it later in *System Settings → Privacy & Security → Microphone*.

Only VST3 plugins are hosted. Audio Units are disabled (`JUCE_PLUGINHOST_AU=0`).

### Built-in pedals as AU/VST3 plugins (experimental)

The built-in pedals can also be built as standalone plugins for a DAW: Audio Unit (for Logic Pro, macOS only) and VST3, one plugin per pedal.

```
cmake -B build-plugins -DCMAKE_BUILD_TYPE=Release -DCHAINRIG_PLUGINS=ON
cmake --build build-plugins --target ChainRigPlugins -j8
```

To build a single pedal, use its targets, for example `ChainRigKlone_AU` and `ChainRigKlone_VST3`.

The build copies the plugins to `~/Library/Audio/Plug-Ins/Components` and `~/Library/Audio/Plug-Ins/VST3`. In Logic they should appear under *Audio Units → ChainRig* (if not, rescan in *Plug-in Manager*). The plugin is the same circuit model as in ChainRig, with a few additions for the studio:

- **Input/Output Trim** (±24 dB). The pedal models expect a guitar level: if a DI track sounds too clean or too hot, adjust Input Trim.
- **Mono, mono→stereo and stereo.** The pedal itself is mono; a stereo input is summed.
- **Presets.** A pedal's factory presets are the plugin's presets in the DAW.
- **Higher quality in offline bounces.** When the DAW renders offline, the pedals that use oversampling run with twice as much. Latency is reported to the host and is the same in both modes.

Differences from the pedals inside ChainRig:

- The footswitch drawn in the window does nothing: use the DAW's bypass.
- **Noise Gate:** *Input Key* has no effect; the gate always listens to its own input.
- **Cry Baby, Whammy:** the treadle follows its knob (automate it in the DAW) instead of the MIDI expression pedal.
- **Vocal Harmonizer:** there is no guitar input, so *Harmony from guitar chords* and *Learn* listen to the plugin's own input. There is no hold footswitch, so no frozen pad. Learn stops after 8 seconds or when you close the window.

## First run

1. **Settings → Audio device...**: choose **ASIO** on Windows or **CoreAudio** on macOS, then your interface. 48 kHz with a 64-256 sample buffer is a good start.
2. **Settings → Guitar input**: pick the input your guitar is plugged into. For a microphone too: **Settings → Voice input** (and **Voice output** if you want it on outputs 3-4).
3. **Settings → Choose plugins...**: filter by name, tick the plugins you use live and press **APPLY**. **None** unticks everything visible. **Advanced...** opens JUCE's full plugin list, where you can add custom folders.
4. Tap an empty slot → **Choose plugin** to load a plugin.
5. **EDIT** → tap a footswitch to choose the slots it controls, or switch it to scene mode and save the current on/off state. Tap **EDIT** again to leave edit mode.
6. Tap the preset name → **Save as...**.

For the stage: **Settings → Full screen**. On Windows you can put a shortcut to `ChainRig.exe` in the startup folder (Win+R → `shell:startup`), so it starts full screen on the last preset.

## Preparing a Windows machine for the stage

1. **Audio interface driver.** Install the manufacturer's ASIO driver and choose it in ChainRig (type **ASIO**). Avoid the generic Windows audio driver for live use.
2. **Power.** *Settings → System → Power*: power mode "Best performance", and screen/sleep "Never" while plugged in. In the classic Control Panel power options, set *USB settings → USB selective suspend* to *Disabled*.
3. **System sounds.** Set the Windows default output to the built-in speakers, not to your interface, and choose the "No sounds" scheme. Turn on *Do not disturb*. Otherwise notifications, browser tabs and other apps play through your rig.
4. **Plugins.** Install your VST3 plugins in `C:\Program Files\Common Files\VST3`, then use **Choose plugins...** to pick only the ones you need.
5. **Presets from another computer.** Copy the `.chainrig` files to `Documents\ChainRig\Preset`. Reload any amp captures or IR files that use file paths inside the plugin, then save the preset again.
6. **First launch.** Windows SmartScreen may warn about an unrecognised app: choose *More info → Run anyway*.
7. **Before the gig.** Play for 20-30 minutes with your real presets and watch "peak" and "xrun" in the top bar. If xruns appear, raise the buffer one step. Consider airplane mode (unless you use Bluetooth MIDI) and close other applications.

## MIDI foot controllers (USB or Bluetooth)

All MIDI inputs are enabled automatically, including those connected after launch.

| Action | Default message |
|---|---|
| Footswitches 1-4 | CC 80, 81, 82, 83 |
| Tuner | CC 84 |
| Tap tempo | CC 87 |
| Expression pedal (Whammy and Cry Baby treadle) | CC 11 |
| Next / previous preset (or song, with a setlist) | CC 85 / CC 86 |
| Preset number N (alphabetical order), or song N+1 with a setlist | Program Change N |
| Voice footswitches 1-4, voice MUTE, next / previous voice preset | none (set them in the settings file) |

In **Settings → MIDI foot controller** choose how CC values are read:
- **Momentary**: each press toggles. For controllers that send 127 on press and 0 on release.
- **Absolute**: the value decides (127 = on, 0 = off). For controllers that alternate 127 and 0.

A footswitch in **kill** or **hold** mode always follows the value (64 or more = muted, below 64 = sound back), whatever the setting above, so set that pedal on your controller to momentary (127 on press, 0 on release). A pedal that sends only 127 would leave the guitar muted (or the hold footswitch held) until the next press with a lower value.

The expression pedal is read directly on the MIDI thread: it moves the Whammy's and the Cry Baby's treadle with no delay, is not stored in presets and does not mark the preset as changed. Until the first expression message arrives, the Treadle knob in the pedal window works instead. Both pedals follow the same CC: with a Whammy and a Cry Baby in the same preset, the expression pedal moves both, and once it has sent a message the Treadle knobs are ignored until ChainRig restarts.

The voice has no default CCs, so they don't clash with a controller you already set up. Footswitches and MIDI work for both boards whichever one is on screen.

To change the CC numbers, quit ChainRig and edit `cc_button1`…`cc_button4`, `cc_tuner`, `cc_nextPreset`, `cc_prevPreset`, `cc_expression`, and for the voice `cc_voiceButton1`…`cc_voiceButton4`, `cc_voiceMute`, `cc_voiceNextPreset`, `cc_voicePrevPreset` in the settings file:
- Windows: `%APPDATA%\ChainRig\ChainRig.settings`
- macOS: `~/Library/Application Support/ChainRig/ChainRig.settings`

Bluetooth: controllers sold with their own USB dongle work out of the box. For native Windows Bluetooth LE MIDI, build with `-DCHAINRIG_BLUETOOTH_MIDI=ON` and pair the controller in Windows first.

## Troubleshooting

- **Clicks or dropouts.** Watch "peak" (the load of the slowest audio block) and "xrun" in the top bar. Above 100%, a block took longer than the buffer allows. Some plugins have occasional CPU spikes even when the average load is low. Try a larger buffer or another plugin. Events are logged to `scan.log`, next to the settings file. Start ChainRig with `CHAINRIG_LEVEL_LOG=1` to also log input and output levels every 500 ms.
- **A tempo-synced delay repeats far too late.** Set the preset tempo. Without a tempo, VST3 plugins receive 0 BPM.
- **Sounds you didn't play.** Check that no other application is playing to, or recording from, the same interface. Your OS system sounds are best sent to a different output.

## Known limitations

- Loading a plugin that is not already in the chain still takes a moment (the old chain keeps playing meanwhile). Plugins that load large files in their state, such as amp captures, may briefly glitch while switching if their settings change. Bypass and footswitches are click-free.
- A plugin crash while playing takes down the whole application.
- File paths stored inside third-party plugin states (amp captures, IRs) differ between machines and must be reloaded after moving a preset to another computer. The built-in NAM slot finds them again if you put the files in `Documents/ChainRig/Tones`.

## Code structure

- `Source/Engine.*`: audio device, processing graph (one chain per board: input → input stage/tuner → slots → fader → output, with latency alignment between the boards), bypass, footswitches, MIDI, presets, tempo, audio health checks. `Tools/EngineTest.cpp` checks routing, presets and recovery with a fake audio device (`-DCHAINRIG_PEDAL_LAB=ON`, run with `CHAINRIG_TEST_HOME` and `CHAINRIG_NO_AUDIO_DEVICE=1`).
- `Source/NamProcessor.*`: the built-in NAM slot (capture, resampling, IR, gains, its window).
- `Source/BuiltIns.*`: the list of built-in effects and the "Built-in" plugin format that creates them.
- `Source/Pedals/`: built-in pedals. `CircuitModel.h` solves a circuit (nodes, ideal op-amps, one diode pair between any two nodes) with the nodal DK method; `Taper.h` has the pot curves; `EnvelopeDetector.h` models transistor envelope detectors; `BbdDelay.h` has the bucket-brigade delay line and the triangle LFO; `Compander.h` the NE570-style compander; `TapeHysteresis.h` the magnetic tape (Jiles-Atherton hysteresis), used by `TapeMachine` and `TapeEcho`; `VcaCompressor` the studio-style compressor; pedals can have stereo outputs (`Info::stereoOutput`); `PedalProcessor` handles knobs, switches, multi-position selectors, state, oversampling and the window (`PedalEditor.cpp`, artwork in `Artwork.*`); one file per pedal. `Tools/PedalSnapshot.cpp` saves a pedal window as a PNG. `Tools/PedalLabRender.cpp` renders a WAV through a pedal offline and times it (`-DCHAINRIG_PEDAL_LAB=ON`).
- `Source/Recorder.h`: the audio callback wrapper. It runs the graph, then feeds the meter, the diagnostics and the WAV writer.
- `Source/Tuner.h`: tuner node, lock-free FIFO to the UI, YIN pitch detection.
- `Source/PluginScanner.h`: out-of-process plugin scanning.
- `Source/PluginChooser.*`: the "choose plugins" window.
- `Source/UpdateChecker.h`: background check of the latest GitHub release.
- `Source/Look.*`: colours, fonts, icons, look and feel, top-bar buttons.
- `Source/MainComponent.*`: the touch UI (preset selector, slots, footswitches, meter, tuner overlay, plugin windows).
- `Source/Main.cpp`: application, main window and the scanner child process entry point.

## Changelog

See [CHANGELOG.md](CHANGELOG.md).

## License

ChainRig is free software, released under the [GNU Affero General Public License v3.0](LICENSE) (AGPL-3.0).

It is built on [JUCE](https://juce.com), used under JUCE's open-source (AGPLv3) licence. If you distribute a modified version, you must make its source code available under the same licence. Plugins you load in ChainRig are separate products with their own licences.

The built-in NAM slot uses [NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore) (MIT) and its dependencies [Eigen](https://eigen.tuxfamily.org) (MPL-2.0), [AudioDSPTools](https://github.com/sdatkinson/AudioDSPTools) (MIT, with a resampler from iPlug2/WDL under the zlib-style licence) and [nlohmann/json](https://github.com/nlohmann/json) (MIT). They are downloaded at build time.

## Support

ChainRig is free. If it helps you on stage, you can buy me a coffee:

<a href="https://buymeacoffee.com/andreabrunelli"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me a Coffee" height="48"></a>
