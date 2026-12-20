# Sketchbook development in the DigiKit fork

Use [downstream](https://github.com/lalzart/digikit/tree/downstream) as the primary development and integration branch for this fork.

## Branch policy

| Branch | Role |
| --- | --- |
| `main` | Exact mirror of [ElekLabs/digikit main](https://github.com/ElekLabs/digikit/tree/main). Synchronize by verified fast-forward. |
| `downstream` | Our main development branch. Integrate tested features and prepare releases here. |
| New feature or fix branches | Branch from the current `downstream` tip for work on our fork; merge back to `downstream` after appropriate checks. |
| Upstream contribution branches | Branch from the current mirrored `main`; isolate the relevant change, and open a PR to ElekLabs only when requested. |
| Release tags | Preserve tested source snapshots. |

Use `origin` for lalzart/digikit and `upstream` for ElekLabs/digikit.
When adopting upstream changes, synchronize the fork's `main` first, then
merge it into `downstream`, review conflicts and run regression checks.
Keep local development merges out of `main`. Inspect divergent history before
moving a branch. Do not rewrite published history to simplify synchronization.

The review branches below are upstream contribution snapshots based on
upstream main or their stated prerequisites. Leave them intact and create new
downstream feature branches with distinct names.

For the original bundled release, use [sketchbook-v0.7.0](https://github.com/lalzart/digikit/tree/sketchbook-v0.7.0). Its [build instructions](https://github.com/lalzart/digikit/blob/sketchbook-v0.7.0/README.md) describe the project-enabled build with Capicola on Digitakt II OS 1.17. The release source is also on `sketchbook/stabilization`. Keep that line separate from the current Core.

The [standalone port](../../modules/tool/machine-lab/sketchbook/README.md) targets Core 0.20.0 at `42c86305d`. It defaults to temporary buffers and frozen takes. Keep the matching runtime, services and module together. The port has not been qualified on hardware.

## Review order

Start with the [DSP recovery draft](DSP-RECOVERY-PR.md). The first four comparisons stand alone. The last two depend on earlier work. All links below compare branches within this fork.

| Change | Review base | Scope at preparation |
| --- | --- | --- |
| [DSP recovery](https://github.com/lalzart/digikit/compare/main...sketchbook/dsp-recovery) | main | 4 files. Heartbeat handling, regression tests and build hashes. |
| [Sample pool](https://github.com/lalzart/digikit/compare/main...feature/sample-pool) | main | 36 files. Slot reservations, native PCM geometry and reader shutdown. |
| [DSP link](https://github.com/lalzart/digikit/compare/main...feature/dsp-link) | main | 36 files. DT2 private reply layout, FX and machine readers. |
| [Tool view](https://github.com/lalzart/digikit/compare/main...feature/tool-view) | main | 58 files. Input routing, view registration, LEDs and SDK calls. |
| [Live recorder](https://github.com/lalzart/digikit/compare/review/recorder-base...feature/live-recorder) | review/recorder-base | 183 files. Recording, playback, adapter calls and recorder-specific integration. |
| [Sketchbook](https://github.com/lalzart/digikit/compare/feature/live-recorder...feature/sketchbook) | feature/live-recorder | 14 new files. Panel, workflow, tests and guide. |

`review/recorder-base` combines the first four heads and regenerates their shared outputs. It exists to review the recorder in isolation. The original `sketchbook/upstream-port` snapshot and `feature/sketchbook` have identical trees. The development branch retains both histories. The [file audit](PORT-AUDIT.md) explains overlap and open checks.

## Preparing an upstream change

1. Fetch both remotes. Check that `origin` is the fork and `upstream` is ElekLabs. Refresh `main` with a fast-forward only. If it has diverged, inspect the extra commits before continuing.
2. For an independent change, compare its branch against the latest upstream main. For dependent changes, wait until prerequisites are available upstream or agree on a stacked review with maintainers. Rebuild the dependent diff against the accepted interfaces.
3. Regenerate bindings and build metadata together when declarations change. Review generated output separately from hand-written changes. Keep firmware, audio, compiled objects and installation packages out of commits.
4. Follow the current upstream checks in [AGENTS.md](../../AGENTS.md) and [testing guide](../TESTING.md). Record the real results in the PR. Host tests, a successful link, audible playback and hardware stability are separate checks.
