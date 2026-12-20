# Sketchbook for Digitakt II

**Record into a buffer. Play it from a track. Freeze the parts worth keeping.**

Sketchbook turns four recording buffers into playable sound sources on the Digitakt II. You can sequence a rhythm before you know what it will sound like, then play new material into it while the pattern runs.

This is the **Sketchbook 0.7.0** project build of [DigiKit](DIGIKIT.md), with Core 0.14.2 and Capicola 0.1.0 for STRETCH. It targets **Digitakt II OS 1.17 only**. The build produces a single OS file with the modules included.

[Build and install](#build-and-install) · [First recording](#first-recording) · [Controls](#controls) · [Saving and recall](#saving-and-recall) · [Recovery](#recovery)

> **Experimental firmware.** Back up your projects and samples, keep the stock OS handy and turn down your monitors before testing. Start with a spare project. A verified build can still have bugs on hardware. This project is independent of Elektron.

## The idea

Suppose T9 plays a chopped rhythm and T16 stretches the same sound into a long texture. Point both tracks at **BUF 1**. Record a chord, a fragment of a record or a bar from another track. Both parts now play the same material in different ways.

When you like the rhythm, select T9 and press **TRK + SONG** from the normal track screen. Record something else into BUF 1. T9 keeps the chord. T16 picks up the new sound on its next trigger. You can keep experimenting without stopping to name each pass, find a sample slot or rebuild the pattern.

That distinction is the whole workflow. **Assign** means “follow whatever I record here next.” **Freeze to Track** means “keep this performance.”

## First recording

1. Create or open a **named test project**. Choose a spare audio track, for example T9 using ONESHOT. Assignment changes that track’s sample selection.
2. Tap **SONG** to open Sketchbook. Set **A** to BUF 1, **B** to MAIN, **C** to MONO, **D** to 16 steps and **F** to NOW.
3. Start a pattern you can hear, or play sounds into MAIN. Press **FUNC + SONG** to record. The SAMPLING light stays red during capture. Wait for **READY**.
4. Stop the pattern. Tap **RIGHT** to hear the recording directly. Tap RIGHT again to stop. This audition bypasses the destination track’s processing.
5. Press and release **YES**, then tap **TRIG 9**. Press **SRC** to leave Sketchbook. Trigger T9. Its sample field should show **BUF1**.
6. Record a second pass into BUF 1. Trigger T9 again to hear the replacement. To keep this pass, open Sketchbook, select BUF 1, **hold SONG and tap TRIG 9**. Wait for **SAVED** before switching projects or powering down.

For a single instrument plugged into the left jack, choose **EXT** on B and **L** on C. Use **L R** for stereo. When resampling MAIN, mute any previous layers you don’t want to record again.

## Controls

| In Sketchbook | Action |
| --- | --- |
| A | Choose BUF 1–4. Each buffer remembers its settings. |
| B | Record MAIN, EXT or an individual track, T1–T16. |
| C | Choose MONO, L, R or L R. MONO averages both channels. |
| D | Set 1–128 sixteenth notes, up to 30 seconds at the current tempo. |
| F | Start immediately (NOW), on a bar (BAR), at a step (STEP) or with the next played trig (KEY). |
| G | Pick the cue in STEP mode. Hold FUNC to move 16 steps. |
| FUNC + SONG | Arm, disarm or end a recording early. NO cancels a replacement and keeps the previous completed take. |
| YES, then TRIG | Link a track to the selected buffer. Multiple tracks can follow one buffer. |
| Hold SONG + TRIG | Freeze the selected recording to that track. Tap more trigs during the same hold to share it. |
| DOWN | Inspect recordings and see which tracks use them. |
| RIGHT, transport stopped | Audition or stop the selected recording. |

**Quick Freeze** works outside Sketchbook. Select a linked track with **TRK + TRIG**, then hold **TRK** and tap **SONG**. This keeps the track’s own take, even if the panel highlights another buffer.

**ONESHOT, GRID, REPITCH, WERP and STRETCH** can all play Sketchbook sources. SLICE and MIDI cannot. On STRETCH’s SRC page, **C** switches between stock stretching (OFF) and Capicola (ON). **D** selects the source and **G** sets BARS.

## Saving and recall

| Track display | What you have |
| --- | --- |
| BUF1–BUF4 | A live link. The next completed recording replaces the sound on future triggers. Live audio is temporary. |
| F1–F16 | A frozen snapshot in RAM. Check the save status before leaving the project. |
| S1–S128 | A saved take in this project. It can be used on more than one track or pattern. |

Freeze to Track and Quick Freeze save automatically in a named project. **SAVING TAKE** means the write is still in progress. If you see **RAM ONLY THIS PROJECT** or **RETRY SAVE**, keep the machine on and resolve the warning before moving on. Use **Save Project** for your other kit and pattern changes.

To reuse a take, open the SRC sample picker with **D**, go to bank A and press **LEFT** again to reach **BUF**. Scroll past the four live buffers to the saved takes and confirm with **YES**. Choosing a regular sample or OFF replaces that track’s link. Individual step sample locks still work.

Sketchbook shares sample RAM with the rest of the project. It uses no ordinary sample slots. The project can hold up to 128 distinct saved takes if memory permits. Stereo uses twice the audio memory of mono. Older Sketchbook builds cannot read the new single-channel files.

[Detailed player guide and troubleshooting](modules/tool/machine-lab/sketchbook/README.md)

## Build and install

### Build your own OS file

Use the source archive for this version or the **sketchbook/stabilization** branch of this fork. The commands below assume you are in the repository root. The original firmware is yours to supply and stays on your computer.

1. Get the original **Digitakt II OS 1.17** SysEx file from [Elektron Support](https://www.elektron.se/support). Keep an untouched copy for recovery. Put a copy at `firmware/Digitakt_II_OS1.17.syx`.
2. On macOS, install Xcode Command Line Tools, Git, [rustup](https://rustup.rs/) and either Python 3.12 or [uv](https://docs.astral.sh/uv/). Install the compiler prerequisites with `brew install gmp mpfr libmpc isl zstd`. See [build details](tools/sketchbook/README.md) for tool versions and cache options.
3. Run the following from a terminal. The first full build downloads and compiles tools and can take over an hour. The check alone only validates your input file.

```sh
./build-sketchbook.sh --check
./build-sketchbook.sh
```

The last line gives the path to **Sketchbook-DT2-1.17.syx** inside a new directory under `out/sketchbook/`. The normal build requires an exact match with the [audited image](docs/findings/206-sketchbook-hook-audit.md). If a check fails, stop there. The script never sends anything to the instrument.

### Install on the instrument

1. Back up your work with Elektron Transfer. Keep your original OS file and read [Recovery](#recovery) first. Use reliable power and a direct USB connection.
2. Connect the **Digitakt II** in Elektron Transfer. On the instrument open **SETTINGS → SYSTEM → OS UPGRADE**.
3. On Transfer’s **DROP** page, drop the generated **Sketchbook-DT2-1.17.syx**. Leave power and USB connected until the upgrade and restart finish.
4. A fresh DigiKit setup enables Sketchbook and Capicola by default. If you already use DigiKit, open **SETTINGS → DIGIKIT → MODULES**, check both selections and choose **APPLY & RESTART** if needed. No separate module upload is required.
5. Tap **SONG** and try the [first recording](#first-recording) in your test project.

### Recovery

If a module interferes with startup, hold **RECORD** while powering on to start without modules. Review the module selection in the DIGIKIT menu. To return to stock, install your original Elektron OS file using the normal upgrade procedure. Stock OS cannot play Sketchbook links.

If normal startup fails, hold **FUNC** while powering on to reach the startup menu. Its OS recovery uses **MIDI DIN**. Follow the [full recovery procedure](docs/PATCHING.md#recovery) with the original stock file.

## For developers

- [Build inputs, verification and development builds](tools/sketchbook/README.md)
- [Sketchbook panel](modules/tool/machine-lab/sketchbook/) and [recorder service](runtime/platform/live-samples/README.md)
- [General DigiKit guide](DIGIKIT.md) and [development setup](docs/DEVELOPMENT.md)
- [DigiKit license](LICENSE), [notices](NOTICE) and [Capicola credits](tools/sketchbook/NOTICE.md)

Built on [ElekLabs’ DigiKit](https://github.com/ElekLabs/digikit). The optional STRETCH engine comes from [Heavylight Industries](https://github.com/heavylight-industries/capicola) and [hy3na-k1ng’s Digitakt II port](https://github.com/hy3na-k1ng/dt2-capicola).
