# Sketchbook freeze handoff and saved sources

Digitakt II OS 1.17, Core 0.14.2, Sketchbook 0.6.0. Emulator-only project profile on `sketchbook/project-residency`, 18 December 2026. This supersedes the fresh-freeze limitation in [finding 187](187-sketchbook-creating-takes.md). [Finding 186](186-sketchbook-bank-128.md) covers opening a prepared bank.

## [D] Keeping the audio while reusing F

1. The track plays the temporary F immediately. The writer verifies the file and commits the link to its original pattern and track.
2. The recorder sends `0x5348` with the epoch, token, plane offsets, frame count and source and destination indices. The SHARC matches the F header and publishes a project descriptor pointing at the same stereo planes. Existing voices and their gain stay in place.
3. Only a matching reply lets the writer move that track. A newer edit wins. Reclamation still respects live BUFs, clipboard, audition, other routes and leases. A lost reply retains the F and quarantines the uncertain destination. A full descriptor table also leaves the take on F. Releasing the last saved link still needs a separate DSP retirement proof.

The native SRC picker lists live BUFs, untransferred or independently referenced F rows and confirmed project takes. It retains tokens while browsing. Selecting a saved take writes just its link. A new link has priority over a pending removal of its last previous owner. New file numbers advance from the highest reservation across the project. Legacy maps stay readable. SRC refuses a conflicting legacy number before changing the track. SBL2 and native sample slots remain unchanged.

## [D] Reproduction and results

Use the 128 profile in finding 186 on both processors, with the Sketchbook restore trial enabled on a disposable named project. Run the following scoped tests.

- `resident-preload.test.ts` starts empty and creates eight new takes on each of 16 patterns, ending on H16. All 128 stereo payloads, hashes, links and selectors matched. The T16 case checked the original take on 30,684 consecutive transfers after the first PIN. Wrong replies were ignored. Losing all 512 replies for one transfer preserved that F and still allowed 128 takes. This runs the production recorder, allocator, queue, sector encoder and routing with a modeled transport, DSP, file export and store.
- `project-capacity.rig.test.ts` executes the SHARC recorder, descriptor and gain code. Reusing BUF 1 and F16 across 129 captures left all 128 saved descriptors readable. It checks both planes, rejects stale handoffs and waits for quiet readers before recycling. The stock renderer and lane activity are simulated.
- `selector-bank.test.ts` covers all 128 project rows, temporary rows, WERP filtering, changed tokens and the native list window. `arena.test.ts` includes a saved row and allocation with different indices.
- In `solo-start.manual.device.test.ts`, use the [single-session gesture settings](../../modules/tool/machine-lab/sketchbook/README.md) with `SKETCHBOOK_ROLLING=1`. The coupled emulator recorded three passes, kept T2 with SONG + TRIG and T9 with TRK + SONG, then replayed both and the new T16 live take. The saved stereo files matched all 14,118 and 7,059 frames. During the 135,584-frame capture the clock advanced 19 steps in one epoch. The quietest 10 ms RMS exceeded 0.0011 on both sides. The SRC star moved from BUF 1 to the first saved file on T16. The map gained one link and T16 replayed the original stereo planes.

The rolling run used Core SHA-256 prefix `a5d4187bb0c9ce1f` and module `05813569c09a274a`. The follow-up build, Core `21a4d52f6a46227b` and module `8dca7512fe29e9bc`, adds last-link ordering, corrected SRC receipt fields and a SAVED header. These changes received host checks and build preflight. Stock bootstrap, updater, boot data and metadata matched OS 1.17.

## [O] Remaining evidence

The full 128-gesture coupled run was deferred in favor of the shorter playback check. RAM still limits recording duration. No physical device, listening or hardware timing claim. The native bank strip and closed sample field can still show A and OFF.
