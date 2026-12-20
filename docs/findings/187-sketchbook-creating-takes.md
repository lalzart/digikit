# Creating a bank of Sketchbook takes in one session

Digitakt II OS 1.17 development sources, `sketchbook/project-residency` at `760685424` plus the 128-take changes. Host checks on 18 December 2026. The [earlier emulator result](186-sketchbook-bank-128.md) proved recall of a prepared bank and replacement of a restored track. It left the question of building a bank during a jam open.

## [D] The 17th new freeze

With all three project flags from finding 186 enabled, two separate host checks reproduced `DK_LIVE_E_SNAPSHOTS` (−115). Both used the production freeze logic with simulated DSP replies. Neither exercised the physical device, the OLED or the full emulator.

- **Recording and routing.** Starting with an empty project, repeat MAIN capture into BUF 1 and freeze to a distinct track eight times on each of two patterns. The host fixture used the capture and freeze helpers from `arena-project-host.c` and the route edit function to keep the 16 references. Capture 17 succeeded. Freezing that new recording failed with 410,615,808 contiguous bytes still available. All previous assignments survived and BUF 1 retained recording 17.
- **Saving and ownership.** Starting from the empty-project fixture in `resident-preload-host.c`, supply completed recordings, call `sb_pin_start`, acknowledge the frozen row, assign and call `sb_persist_placed`. Drain each save before the next capture. Use a simulated file writer and sector store that accept successive new destinations. After eight placements each on A01 and A02, the real save queue and project index held 16 verified links to 16 distinct files. All 16 session rows were protected from automatic release. On A03 the next freeze failed before a file or link was created. The test used mocked native bindings and storage. Both checks ran with address and undefined-behavior sanitizers.

## [D] Why the two counts differ

The [pin allocator](../../runtime/platform/live-samples/src/cf/pin.c) needs one of F1–F16 for each distinct new freeze. The [writer](../../runtime/platform/live-samples/src/cf/resident-writer.inc) records the session pin when its link commits. [Persistence](../../runtime/platform/live-samples/src/cf/persistence.c) protects linked pins. Reusing a still-linked row would change another track's sound. Conversely, project restore uses separate descriptors and leaves the 16 session positions free.

The [route query](../../runtime/platform/live-samples/src/cf/resident-routes.inc) also maps a private restored source outside the live and F rows to zero for `sb_track_binding`. A playing saved source therefore cannot be identified from that field alone. The [panel](../../modules/tool/machine-lab/sketchbook/src/panel.c) requests a save when placing a new freeze. Assigning an existing RAM row goes through a different path. Check what the player sees before assuming the two placements have identical save behavior.

## [O] Acceptance

A player should be able to keep take 17 and immediately record take 18 while the first 16 still play. Verify both Freeze to Track and Quick Freeze, sharing, cancellation and save failure. Preserve every sound and track reference during any internal handoff, including ringing notes, audition and clipboard holds. Reopen the result without opening Sketchbook and compare all takes. Extend to 128 short takes only after that sequence works. A prepared card alone cannot pass this test.
