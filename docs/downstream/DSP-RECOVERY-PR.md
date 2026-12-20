# Check for DSP recovery before a pending reset expires

Draft for [ElekLabs/digikit main from lalzart/digikit sketchbook/dsp-recovery](https://github.com/ElekLabs/digikit/compare/main...lalzart:digikit:sketchbook/dsp-recovery). The branch contains the watch, its tests and the two corresponding build hashes. The text below follows the upstream PR template.

## What changes

After the runtime detects a stalled DSP, the 40-pass reset countdown can finish before the next ordinary heartbeat poll. Check the replies already sampled during that window, including the final pass, so a DSP that has resumed sustained progress can cancel the reset.

Recovery requires three forward observations beyond the initial one-beat margin and more than 16 beats of total progress. The comparison handles counter rollover. A single spike or a stale pair of alternating records cannot establish recovery. The existing stall thresholds, reset deadline, safe-boot policy and OS-upgrade guard remain in place.

## Verified

- [ ] `mise run test` passed (paste the Nx summary line)
- [ ] Emulator or physical device verification
- [x] Four focused watch regressions passed. They cover progress between polls followed by a second stall, final-pass recovery across counter rollover, stale or malformed replies and safe boot.
- [x] The existing OS-upgrade reset guard test passed.
- [x] Rebuilt Core and checked the source hashes. The two changed sidecars match the build.

The focused Rust run used a disposable checkout with cached dependencies. The local cache supplied `bytes` 1.12.1 while the repository lockfile specifies 1.12.2. No lockfile changes are included. The complete upstream test and device gates remain outstanding.

To repeat the focused checks with the repository lockfile, run these commands from the checkout root.

```sh
cargo test --locked --lib --manifest-path runtime/core/src/rs/Cargo.toml -- watch::tests:: an_os_upgrade_stops_the_resets
patchkit --root . build core/runtime
patchkit --root . build --tree runtime --check-hash
```

## Rules

- [x] No firmware, derived binaries, sample audio or secrets in the diff
- [x] PCM pins and SHARC golden hashes unchanged
