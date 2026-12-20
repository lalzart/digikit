# Live buffers on WERP and STRETCH

Digitakt II OS 1.17, Core 0.14.2, Sketchbook 0.6.0. Local changes on `sketchbook/project-residency` at `760685424`, 18 December 2026.

## [C] A track follows BUF, a sounding note keeps its take

The restriction in [finding 191](191-sketchbook-machines.md) was too broad. A live link tells the track which recording to use at the next trigger. The current note has already latched its stereo addresses. The recorder publishes a replacement only when complete. Users can follow BUF 1–4 with **YES → TRIG** or through **SRC → D → LEFT from A**. **SONG + TRIG** deliberately keeps the same take for later triggers.

The earlier standalone Sketch exposed live recordings as H124–H127. Its ownership contract avoided reusing backing memory without a reader check. The current recorder uses private descriptors and reclaims old allocations in the same session. The failure arose during reclamation. The original WERP trace gave no evidence of a STRETCH failure.

## [D] Where the first recording disappeared

The DSP reads the [stock voice](15-sharc-sample-path.md) at `0x2412cc + lane * 0x1d8`. WERP can pause with both ACTIVE at +0x1b8 and seed-pending at +0x1ba clear. A first attempt also checked +0x1b9. On RAM image `e8de2cf3ce980b36`, the held left voice showed the following sequence with no frozen or saved reference.

| Time after trigger | ACTIVE | +0x1b9 | Position | Source |
| --- | --- | --- | --- | --- |
| 145 ms | 0 | 0 | 208 | Take 1 |
| 148.5 ms | 0 | 1 | 208 | Take 1 |
| 149 ms | 1 | 0 | 236 | Take 1 |
| 157 ms | 0 | 0 | 428 | Take 1 |
| 310 ms | 1 | 0 | 220 | Null |

At 200 ms the first retirement request was pending. Its busy counter reached 144 and it eventually cleared both addresses before another grain. In the separate SRC run the timing lined up with an earlier grain and the addresses were already gone at 170 ms.

## [D] Reader lifetime

The recorder now checks the stock selector at `0x2506ec + lane * 0xdc + 0x4c` only for a matching old allocation. Active or seed-pending lanes veto release. WERP also requires the stop indication. STRETCH can finish with +0x1b9 clear. For both selectors the first qualifying scan leaves the address intact. The next render either resumes the note and cancels release, or confirms the idle reader. A retrigger with another address no longer refers to the old allocation.

The second observation has to follow immediately. An export can normally put seven data replies between controls. Pending confirmation now gets the next control reply while the export retains its byte position. An unusable reply buffer resets the observation. There is no duration estimate, spare sample slot, additional PCM copy or automatic freeze.

## [D] Checks and reproduction

Use the [combined profile](../../runtime/platform/live-samples/README.md#combined-stretch-profile) and the [machine test command](191-sketchbook-machines.md#d-combined-build-and-reproduction). Use a fresh disposable card for each run. Set `SB_OVERLAP=1` and choose **one** machine with `SB_MACHINES=werp` or `SB_MACHINES=stretch`. Set `SKETCHBOOK_SRC_TRIAL=machines` for the native picker or leave it unset for direct YES then TRIG. Use `SB_STOCK_STRETCH=1` to stay on stock processing. Otherwise STRETCH starts on stock and switches to Capicola with C. Outside the overlap test, `SB_FROZEN=1` selects F1 in the RAM picker and the project trial selects S1.

The test records 28,236 stereo frames from MAIN to BUF1. It starts another recording and presses the destination trig while the first recording is still current. It inspects both channels across publication, releases the trig, stops playback and triggers again. No other track keeps the old take alive. The initial setup clears the stock test sequence. Short picker runs wait for that message to leave the display before checking the SAMP glyph.

The 22 host and DSP test files passed 238 cases. The final focused rerun passed 13 cases, including the one-block WERP stop pulse, project close, a STRETCH reactivation, export scheduling and exact stereo file contents. The separate routing sweep covered 256 machine IDs, 16 tracks and all 1,024 native sample values with machine support enabled and disabled. The selector tests include BUF1 ready and BUF4 empty, F16, S1, S128, nonzero slot locks and pattern changes.

Both final images passed preflight and verification against OS 1.17 SHA-256 `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5`. Only MAIN and DSP differed. Bootstrap, updater, metadata and boot data matched stock. Both linked receivers accepted 118 renderer pages and rejected eight invalid transfers.

| Image ID | Runtime SHA-256 prefix | Test |
| --- | --- | --- |
| `e8de2cf3ce980b36` | `1ca967bde8c090e6` | Earlier RAM build. The one-pass guard failed on WERP. |
| `0b2aa6f1838acf4e` | `1fb6eb44b5e6b78c` | Earlier 128-take project build. Native Save Project As, SRC, stock STRETCH and Capicola with live replacement. |
| `ce813b45502afc07` | `f106b84a175c2dbd` | Final RAM build with consecutive render checks. |
| `40d015ec8b7ed169` | `ad5a832bfb734862` | Final 128-take build. Image verification and linked receiver. The 128-take retirement logic also ran in the DSP rig. |

The RAM guests used Sketchbook module SHA-256 prefix `547fabe33278684f` and the project guest used `2adb96a3b5ed9268`. The Capicola module stayed at `ca231e6e18086161`. In the earlier project run STRETCH showed BUF1 with Capicola on. The renderer records at voices 8 and 9 selected the two replacement addresses on the next trigger. The final RAM test of stock STRETCH used YES then TRIG 5. The old recording remained during the 600 ms hold, with stereo peaks above 0.009 in every 100 ms interval. Both reader addresses and the gain row cleared after STOP. The new note used the replacement.

On the final RAM build, WERP passed both YES then TRIG 4 and the SRC picker. SRC showed BUF1 and starred BUF 1 READY. In both runs the replacement appeared at 145 ms. The original stereo addresses survived the stop pulse at 148.5 ms, the restart at 149 ms and the rest of the 600 ms hold. Both positions reached 1090. The first 100 ms of the capture was effectively silent, before replacement. Each subsequent 100 ms window had peaks above 0.019 on both channels. STOP cleared the old addresses and gain row. The next trigger used both new addresses.

On the same image, STRETCH showed BUF1 with Capicola on. Its held note kept both old addresses across the 145 ms change, with both channels above 0.009 peak in each 100 ms window. At the 870 ms observation after STOP both readers still indicated ACTIVE, so Sketchbook retained the old recording. On retrigger the renderer used the replacement on both channels and the old gain row cleared. The native sample header digest was unchanged in each run.

## [O] Remaining checks

The panel tests cover this four-step fixture. They do not establish every WERP setting, a physical device's timing or the result of listening. Project exit with a held note has DSP fixture coverage only. The full 128-gesture playback test and the physical heartbeat report remain open.
