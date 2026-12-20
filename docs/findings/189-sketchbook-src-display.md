# Sketchbook SRC bank and SAMP readout

Digitakt II OS 1.17, Core 0.14.2, Sketchbook 0.6.0. Emulator work on `sketchbook/project-residency`, 18 December 2026. This supersedes the display limitation in [finding 188](188-sketchbook-handoff.md).

## [D] Which source is shown

LEFT from A selects BUF. The native selector draws the rows and its ordinary A–H header first. While the extra page owns that view, the draw callback removes the A highlight and places the BUF tab in the left-arrow space. RIGHT, NO, a change of view or a change of epoch returns control to the native selector.

On the closed page the SAMP box reads **BUF1–BUF4** for live audio, **F1–F16** for temporary freezes and **S1–S128** for project recordings. The S number is the current position in the resident table. The starred filename in the picker identifies the recording across loads. The readout makes no writes to the sample selector, track or project.

The OS can draw SRC under another window. Testing the topmost window alone left the tile reading OFF with a valid live link. Instead, the adapter keeps the current SourcePageView only for the duration of its own draw call and delegates to the existing machine dispatcher. Only a zero-valued SAMP tile on that page, with the same edited track, valid binding and no held step or secondary edit mode, can receive a label. A changed take, native sample or missing session leaves the native tile intact.

The three declarations in `ports/fw/samples.toml` resolve on the stock OS 1.17 image with SHA-256 prefix `26c22f6652625ac2`. The selector draw starts at `0x4001e78a`, the SAMP tile at `0x400c7d96`, and the source draw slot at `0x401edca8` originally points to `cf.page.fn.source_draw`. Both builds passed preflight with stock bootstrap, updater, boot data and metadata. Both selected only Sketchbook on the emulated card.

## [D] Reproduction

Use the [emulator trials](../../modules/tool/machine-lab/sketchbook/README.md) with `solo-start.manual.device.test.ts` on disposable cards. The checks read native track slots, private bindings and decoded OLED pixels. `source-display.ts` compares the relevant characters while allowing the clock and title to change.

- **RAM build** `34a6e4a98ec7ab18`, module `58e99714f2b42683`. With `SKETCHBOOK_SRC_TRIAL=1`, T9 showed BUF1, remained there after NO, then changed to BUF2 and F1 on YES. The star stayed with the assignment while browsing. Bank H opened at native slot 896. NO restored F1. Holding a step kept the native picker and releasing it restored F1. Confirming A00 removed the link and showed native A OFF. T1 cancelled a provisional move back to sample 7, then switched from a live BUF to regular sample 1.
- **128-take project build** `c6f53782a5dc7c64`, module `8dca7512fe29e9bc`. Run the single-session gesture trial with `SKETCHBOOK_ROLLING=1`. The pattern advanced 19 steps in one epoch over 135,584 frames. Both channels stayed above 0.0011 RMS in each complete 10 ms window. SONG + TRIG 2 and Quick Freeze on T9 kept 14,118 and 7,059 stereo frames respectively. Both stored files matched the recorded PCM. Quick Freeze displayed F1 during the write. After the third recording T16 showed BUF1. Choosing the first file changed T16 to S1 and put the star on `A01-B1-00000001`. T16 then played the same 14,118 frames at both of T2's original addresses. The two-file listing, sizes and checksums stayed identical.
- **Host checks.** `selector-bank.test.ts` covers both bank sizes, the 128-row window, stale choices, the current marker and every short label through S128. The machine routing harness also covers explicit sample locks and OFF across all sixteen tracks.

## [D] Held steps

While holding a step, LEFT stayed in the ordinary A picker. The highlighted sample moved to 001, and the normal track source reappeared on release. In the short gesture test the step reopened at 000. A separate T9 playback probe cleared the track sequence, added trigs 1 and 3, held 1, selected 001 and pressed YES. It found no active T9 voice at 25 or 61 ms after starting the transport. Step 3 played both BUF1 planes. Track-level protection and a working per-step sample lock require separate checks.

With `SKETCHBOOK_SRC_TRIAL=lock` on the RAM build, first confirm that step 1 plays both BUF1 channels. Hold that existing trig through a 610 ms wait and a redraw, open SAMP, press DOWN, verify 001 is highlighted and confirm YES. The held tile displayed A 1. Step 1 then played native sample 1 at both probes, with 7,680 frames on each channel. Step 3 played the original BUF1 addresses with 14,118 frames per channel. Reopening the held step showed 001 and releasing it restored BUF1. A control in which the encoder stayed at 000 played BUF1 on both steps. The wait is a test condition, not a measured minimum hold time.

## [O] Limits

The OLED evidence covers ONESHOT. GRID, REPITCH, frozen WERP, other page layouts and physical device timing need separate checks. The long combined run creating 128 takes with panel gestures remains deferred.
