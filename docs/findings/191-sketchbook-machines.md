# Sketchbook on GRID, REPITCH, WERP and STRETCH

Digitakt II OS 1.17, Core 0.14.2, Sketchbook 0.6.0. Local work on `sketchbook/project-residency` at `760685424` plus the Sketchbook changes, 18 December 2026. See the [player controls](../../modules/tool/machine-lab/sketchbook/README.md) and [bank display](189-sketchbook-src-display.md).

**[C]** [Finding 192](192-sketchbook-live-grains.md) supersedes the temporary WERP and STRETCH restriction. Both now accept live BUF links. The table and measurements below describe the earlier images.

## [D] Source selection on the earlier images

Open SRC with SAMP visible, turn **D** and press **LEFT** from bank A. **YES** selects the highlighted recording. **NO** leaves the track alone. GRID uses its first SRC page. A regular sample or a nonzero step lock still goes to the stock sample path.

| Track in the test | Machine | OS type / SAMP code | RAM test | Saved project | Gate before and after |
| --- | --- | --- | --- | --- | --- |
| T2 | GRID | 4 / `0xf1` | BUF1 | S1 | 14 |
| T3 | REPITCH | 3 / `0xe8` | BUF1 | S1 | 78 |
| T4 | WERP | 1 / `0xd6` | F1 | S1 | 10 |
| T5 | STRETCH | 2 / `0xdf` | F1 | S1 | 78 |

GRID and REPITCH also accepted frozen takes. These two early builds hid live rows on WERP and STRETCH, and a direct live assignment displayed **FREEZE WITH SONG+TRIG**. The OS 1.17 per-type table identifies STRETCH as type 2. SLICE needs marker support and MIDI has no SAMP field.

An earlier WERP live overlap trace showed why a single idle interval is insufficient. At 200 ms the source had been released. At 310, 445 and 600 ms the voice was active again with a null pointer. A later frozen run retained the source. Those traces came from different builds. STRETCH uses a separate renderer and had yet to receive its own live test.

## [D] Combined build and reproduction

The stock input SHA-256 was `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5`. Both images passed verification and preflight. Sections 2, 4, 5 and 8 matched stock, including bootstrap, updater, version metadata and recovery. The table gives SHA-256 prefixes for the actual guest inputs.

| Build | Core image ID | Runtime | Sketchbook module |
| --- | --- | --- | --- |
| RAM | `883ddf64c2eed1ee` | `8750e2fc49415ab1` | `547fabe33278684f` |
| 128-take project | `203fb994955f31d8` | `f882007df8414471` | `2adb96a3b5ed9268` |

1. Prepare disposable copies using the [combined STRETCH profile](../../runtime/platform/live-samples/README.md#combined-stretch-profile). Reserve the renderer's cold code at `[0x200b0000, 0x200b81d4)` and voice states at `[0x200e0000, 0x200e8000)` before DSP placement. Keep the stock cache exclusion. Repeating preparation produced identical device, port and bridge sources.
2. Build the normal RAM profile or enable `SB_PROJECT_RESIDENCY`, `SB_PROJECT_CAPACITY` and `SB_PROJECT_128_TAKES` in the staged recorder header and DSP hooks and readback. Enable the last two in DSP voice and `SKETCHBOOK_RESTORE_TRIAL` in the project panel. Compose the matching module host with both `capicola-stretch` and `stretch-host`. Loading only the control registration failed Capicola initialization with result −73. The Capicola module and renderer payload stayed byte-identical.
3. Use a blank emulated card with the matching runtime, plan, companion, port, Capicola module and renderer. Set `SKETCHBOOK_TEST_IMAGE` to the runtime, `SKETCHBOOK_DKM` to its panel, `SKETCHBOOK_RUN` to a fresh output directory and `SKETCHBOOK_SRC_TRIAL=machines`. For the project test also set `SKETCHBOOK_RESTORE_TRIAL=1 SKETCHBOOK_CAPACITY_TRIAL=128 SKETCHBOOK_HANDOFF=1`. From the staged DigiKit tree run the following command.

```sh
node_modules/.bin/vitest run --config tests/regression/vitest.config.ts --project runtime buffer-machines.manual.device.test.ts
```

## [D] Playback and display observations

Both guests loaded Capicola and Sketchbook with results `[0, 0]`, safe mode off. The panel test recorded 28,236 stereo frames from MAIN, selected each source on SRC, reopened the starred row and cancelled. The OLED checks covered the BUF header, assigned row and closed SAMP field. Both voice addresses, frame lengths and nonzero output peaks were checked on each trigger. Recording again used two different addresses.

- In RAM, GRID and REPITCH followed the replacement on the next trigger. WERP and STRETCH kept both planes of the original F1.
- In the project trial, native Save Project As preceded **SONG + TRIG 8**. Handoff completed with take ID 1 on T8. Adding T2–T5 advanced the track mask from 128 through 130, 134, 142 and 158. All four machines showed S1, starred `A01-B1-00000001` and kept the first recording after BUF1 changed.
- On STRETCH, **C** switched from stock processing to Capicola. The renderer records for both channels changed from idle to playing the original planes. The first combined build missed Sketchbook gain on this separate dispatch. The shared gain check now runs before the host chooses its renderer and matches only Sketchbook sample addresses. Stock STRETCH peaks for this fixture rose from 0.001043 / 0.000781 to 0.013377 / 0.010025. Capicola peaks were 0.013384 / 0.009998. These are digital measurements.
- Switching GRID back to native sample 1 removed its link and played 4,800 frames. The native sample header digest stayed `2b2d745c500489ee0de1906c006a3e18ce1bbfa68a42a938f4a86e86ea7e6798`.

The host suite passed 130 cases in five files. A separate routing sweep covered 256 machine IDs, 16 tracks and 1,024 sample values with support enabled and disabled. The DSP checks covered matching gain, trim, normal sample bypass and the distinct STRETCH callback. The project renderer receiver accepted 118 authenticated pages, rejected eight invalid transfers and preserved its canaries, cold fallback and retirement behavior.

## [O] Remaining checks

Exercise a held grain across final unlink and project exit. Check step locks on each machine on the panel. The host covered nonzero overrides and [the earlier panel run](189-sketchbook-src-display.md) covered ONESHOT. This short test used one saved take in the 128-take profile. A continuous 128-gesture run, listening and physical tests remain open. Neither successful emulator boot resolves the [first-load heartbeat report](190-sketchbook-initial-load.md).
