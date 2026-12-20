# Sketchbook port audit

This audit compares `4f05e0398` (DSP recovery) with `d73add3f2` (the standalone port) on DigiKit 0.20.0. It covers every modified path in that comparison. The port also adds 150 files and deletes none. The four-file DSP recovery change has its own [draft](DSP-RECOVERY-PR.md).

The comparison changes 24 implementation files, three tests, 21 declarations, 35 generated files and 31 build hashes. No change to the stock device selections, upstream version declaration, emulator, bootloader, global README or dependency lockfiles is required. The panel itself adds 14 files and edits no existing file.

| Review | Existing files touched by this stage | Added files | Total |
| --- | ---: | ---: | ---: |
| Sample pool | 27 | 9 | 36 |
| DSP link | 31 | 5 | 36 |
| Tool view | 44 | 14 | 58 |
| Live recorder | 75 | 108 | 183 |
| Sketchbook tool | 0 | 14 | 14 |

These counts overlap when a later stage extends an earlier file.

## How to read the inventory

[Review branches](README.md) identify where each change belongs. Pool, Link and View each compare directly with upstream `42c86305d`. Recorder compares with their combined base including DSP recovery. A file can appear in multiple reviews because its owner, generated declarations or dependencies change at each stage. Each row appears once here. A reason to keep an edit in this prototype does not establish that it is the only possible design.

## Checks and open questions

- **DSP recovery** can be reviewed first. It has no dependency on the recorder or the changed DSP reply protocol.
- **Sample pool** passed 17 focused host checks. The native clear path waits until workers and readers have drained. Confirm progress if an acknowledgment never arrives. Releasing live backing on a timer would be unsafe.
- **DSP link** needs paired producer and consumer review. The independent branch leaves the recorder callbacks and frame reservation for the recorder change. Check stock PCM, USB monitoring, legacy FX and machine service compatibility, and DN2 parity before proposing it upstream.
- **Tool view** passed five routing and LED checks. The host walker is a stand-in. Verify the real interrupt path, key releases and register preservation in the emulator.
- **Recorder** adds 116 firmware declarations beyond the 29 used by its prerequisites. Review the file-writing boundary and which project-related helpers can be left out of a RAM-only submission. The version string alone does not guarantee that a runtime has these providers.
- **Panel** can be reviewed as its own module after the recorder contract is accepted. The original project-enabled installer and Capicola integration stay on the release line.

Each independent platform branch and the combined prerequisite tree passed source generation, catalog, runtime and service build checks, and linked with the DT2 OS 1.17 device set in a runtime-only module catalog. Tool view was selected explicitly where present. The combined recorder and panel trees match their corresponding original port snapshots exactly. The binding comparison retained all existing firmware reference records. The checks used cached toolchain dependencies. They do not cover the full Nx gate, emulator, audio output or hardware behavior.

## Implementation (24)

| Existing path | Review | Disposition |
| --- | --- | --- |
| `packages/patchkit/src/svccheck.rs` | Link | Accept the optional backing address for a published DSP import while checking only its public name. |
| `runtime/core/src/rs/src/io.rs` | Recorder | Submit native adapter work through the existing I/O owner. Review callback lifetimes. |
| `runtime/core/src/rs/src/resident.rs` | Recorder | Expose the imports module within the crate so generated ABI signature checks can reach hash functions. Consider narrower re-exports. |
| `runtime/core/src/rs/src/resident/imports.rs` | Recorder | Use one hash implementation for the existing SDK table and recorder adapter. |
| `runtime/core/src/rs/src/resident_query.rs` | Pool | Poll pending DSP work only when pool clear blocks the UI task. Check reentrancy before merging. |
| `runtime/core/src/rs/src/storage/sdk_files.rs` | Recorder | Forward recorder writes to the existing writer. Confirm abort and ownership rules with the storage maintainer. |
| `runtime/core/src/rs/src/tick.rs` | Pool, Recorder | Run the optional clear and live callbacks. Keep the normal order when the providers are absent. |
| `runtime/platform/dsp-link/src/cf/dsp-link.c` | Link, Recorder | Read private diagnostics coherently and reconstruct the old callback view. The recorder adds frame submission and space reservation. |
| `runtime/platform/dsp-link/src/dsp/dsp-link.inc` | Link | Write DT2 diagnostics and acknowledgments outside stock PCM. Verify matching producer and readers. |
| `runtime/platform/dsp-link/src/dsp/dt2.s` | Link | Include the private reply offsets and enable the optional block-tail continuation. Review the empty continuation path. |
| `runtime/platform/dsp-voice/src/dsp/dsp-voice.s` | Recorder | Route owned recording planes and gain. Verify ordinary voiced audio with no live buffers. |
| `runtime/platform/dyndsp/src/cf/dyndsp-dt2.s` | Link | Publish versioned DT2 machine and FX record aliases. Review compatibility with existing service files. |
| `runtime/platform/input/src/cf/key-walk.s` | View | Preserve the interrupt guard and route unmasked events through the view when present. Test register liveness at the stock tail. |
| `runtime/platform/sample-pool/src/cf/dt2/pool.c` | Pool | Close admissions, cancel pending jobs and clear only after workers and readers release ownership. Review indefinite waits. |
| `runtime/platform/sample-pool/src/cf/pool_core.h` | Pool | Account for the native 1024-byte offset bias and guard invalid offsets. Check ordinary sample playback separately. |
| `services/fx/dks/dsp/fx-chain.inc` | Link | Use device-selected record and breadcrumb offsets in the common FX chain. |
| `services/fx/dks/dsp/fx-dn2.s` | Link | Supply legacy offsets to the shared chain. Check DN2 parity before upstream review. |
| `services/fx/dks/dsp/fx-dt2.s` | Link | Read the new DT2 record alias and private breadcrumb offsets. |
| `services/machines/dks/dsp/dispatch-dt2.s` | Link | Redirect machine diagnostics to the new offsets. Review all dispatch lanes as a coordinated change. |
| `services/samples/dks/src/glue.rs` | Pool | Forward the drain request to the samples owner on the UI task. |
| `services/samples/dks/src/lib.rs` | Pool | Register the matching service entry so the adapter can find it. |
| `services/samples/src/samples.rs` | Pool | Stop new work during clear and resume after the close handshake. |
| `services/samples/src/tracks.rs` | Pool | Expose writes within the crate for draining. A Tracks method could keep this field private. |
| `services/samples/src/writes.rs` | Pool | Complete the in-flight transfer and replace queued publishes with acknowledged closes. Check lost acknowledgments. |

## Tests (3)

| Existing path | Review | Disposition |
| --- | --- | --- |
| `packages/patchkit/tests/service_check.rs` | Link | Exercise aliased DSP imports and reject names absent from the published table. |
| `runtime/platform/sample-pool/tests/pool-core.test.ts` | Pool | Check both mono and stereo plane calculations with the native bias. |
| `services/samples/src/writes/tests.rs` | Pool | Verify an outstanding publish is retired before all readers close. |

## Declarations (21)

| Existing path | Review | Disposition |
| --- | --- | --- |
| `ports/fw/dsp/link.toml` | Link, Recorder | Add 10 declarations. Existing entries retained. |
| `ports/fw/input.toml` | View | Add 7 declarations. Existing entries retained. |
| `ports/fw/link.toml` | Link, Recorder | Add 7 declarations. Existing entries retained. |
| `ports/fw/machine.toml` | Recorder | Add one declaration. Existing entries retained. |
| `ports/fw/mem.toml` | Recorder | Add 2 declarations. Existing entries retained. |
| `ports/fw/param.toml` | Recorder | Add 2 declarations. Existing entries retained. |
| `ports/fw/project.toml` | Recorder | Add 18 declarations. Existing entries retained. |
| `ports/fw/samples.toml` | Pool, Recorder | Add 40 declarations. Existing entries retained. |
| `ports/fw/storage.toml` | Recorder | Add 14 declarations. Existing entries retained. |
| `ports/fw/subsystems.toml` | Recorder | List recorder and transport as binding subsystems. |
| `ports/fw/text.toml` | View | Add 2 declarations. Existing entries retained. |
| `ports/fw/view.toml` | View | Add 10 declarations. Existing entries retained. |
| `ports/fw/window.toml` | View | Add one declaration. Existing entries retained. |
| `runtime/core/abi.toml` | Recorder | Declare eight adapter calls for I/O, streaming hashes and file writes. Check the required subset with the persistence policy. |
| `runtime/core/module.toml` | Pool, View, Recorder | Resolve optional provider and tick symbols. Each separated branch includes only its own symbols. |
| `runtime/platform/dsp-link/module.toml` | Link, Recorder | Separate the DT2 reply driver from DN2 and declare the wire-size operation. Keep recorder callbacks on the recorder branch. |
| `runtime/platform/input/module.toml` | View | Declare the optional tool route. The default device list stays unchanged. |
| `runtime/platform/sample-pool/module.toml` | Pool | Declare a single DT2 clear hook and the drain handshake with the samples service. |
| `sdk/decl/imports/handles.toml` | View, Recorder | Declare tool and live handles, services and the naming callback. Confirm API naming with maintainers. |
| `sdk/decl/imports/order.toml` | View, Recorder | Append provider imports while preserving existing import order. |
| `services/samples/dks/module.toml` | Pool | Connect the drain slot on SHARC configurations. Verify the non-DT2 service combination. |

## Generated files (35)

| Existing path | Review | Disposition |
| --- | --- | --- |
| `packages/dk-session/src/gen_proto/services.ts` | View, Recorder | Regenerate from the SDK handles, provider imports or adapter ABI. Keep in sync with the declarations. |
| `packages/dkheader/src/gen_limits.rs` | View, Recorder | Regenerate from the SDK handles, provider imports or adapter ABI. Keep in sync with the declarations. |
| `ports/bindings/include/dk_fw_input.h` | View | Regenerate firmware bindings from the corresponding declarations. |
| `ports/bindings/include/dk_fw_link.h` | Link, Recorder | Regenerate firmware bindings from the corresponding declarations. |
| `ports/bindings/include/dk_fw_machine.h` | Recorder | Regenerate firmware bindings from the corresponding declarations. |
| `ports/bindings/include/dk_fw_mem.h` | Recorder | Regenerate firmware bindings from the corresponding declarations. |
| `ports/bindings/include/dk_fw_param.h` | Recorder | Regenerate firmware bindings from the corresponding declarations. |
| `ports/bindings/include/dk_fw_project.h` | Recorder | Regenerate firmware bindings from the corresponding declarations. |
| `ports/bindings/include/dk_fw_samples.h` | Pool, Recorder | Regenerate firmware bindings from the corresponding declarations. |
| `ports/bindings/include/dk_fw_storage.h` | Recorder | Regenerate firmware bindings from the corresponding declarations. |
| `ports/bindings/include/dk_fw_text.h` | View | Regenerate firmware bindings from the corresponding declarations. |
| `ports/bindings/include/dk_fw_view.h` | View | Regenerate firmware bindings from the corresponding declarations. |
| `ports/bindings/include/dk_fw_window.h` | View | Regenerate firmware bindings from the corresponding declarations. |
| `ports/bindings/reference.json` | Pool, Link, View, Recorder | All 590 old entries match. The 145 additions account for the new names. |
| `ports/bindings/rs/src/lib.rs` | Pool, Link, View, Recorder | Regenerate firmware bindings from the corresponding declarations. |
| `ports/dt2-1.17/dsp/link.toml` | Link, Recorder | Add 10 OS 1.17 lock entries. Existing facts retained. |
| `ports/dt2-1.17/input.toml` | View | Add 7 OS 1.17 lock entries. Existing facts retained. |
| `ports/dt2-1.17/link.toml` | Link, Recorder | Add 7 OS 1.17 lock entries. Existing facts retained. |
| `ports/dt2-1.17/machine.toml` | Recorder | Add one OS 1.17 lock entry. Existing facts retained. |
| `ports/dt2-1.17/mem.toml` | Recorder | Add 2 OS 1.17 lock entries. Existing facts retained. |
| `ports/dt2-1.17/param.toml` | Recorder | Add 2 OS 1.17 lock entries. Existing facts retained. |
| `ports/dt2-1.17/project.toml` | Recorder | Add 18 OS 1.17 lock entries. Existing facts retained. |
| `ports/dt2-1.17/samples.toml` | Pool, Recorder | Add 40 OS 1.17 lock entries. Existing facts retained. |
| `ports/dt2-1.17/storage.toml` | Recorder | Add 14 OS 1.17 lock entries. Existing facts retained. |
| `ports/dt2-1.17/text.toml` | View | Add 2 OS 1.17 lock entries. Existing facts retained. |
| `ports/dt2-1.17/view.toml` | View | Add 10 OS 1.17 lock entries. Existing facts retained. |
| `ports/dt2-1.17/window.toml` | View | Add one OS 1.17 lock entry. Existing facts retained. |
| `runtime/core/include/dkrt.h` | Recorder | Regenerate from the SDK handles, provider imports or adapter ABI. Keep in sync with the declarations. |
| `runtime/core/sdk/src/gen_abi.rs` | Recorder | Regenerate from the SDK handles, provider imports or adapter ABI. Keep in sync with the declarations. |
| `runtime/core/sdk/src/gen_sdk/shared/api.rs` | View, Recorder | Regenerate from the SDK handles, provider imports or adapter ABI. Keep in sync with the declarations. |
| `runtime/core/sdk/src/gen_sdk/shared/optional.rs` | View, Recorder | Regenerate from the SDK handles, provider imports or adapter ABI. Keep in sync with the declarations. |
| `runtime/core/sdk/src/gen_sdk/shared/records.rs` | View, Recorder | Regenerate from the SDK handles, provider imports or adapter ABI. Keep in sync with the declarations. |
| `runtime/core/src/rs/src/gen_abi_check.rs` | Recorder | Regenerate from the SDK handles, provider imports or adapter ABI. Keep in sync with the declarations. |
| `sdk/include/dk/shared/handles.h` | View, Recorder | Regenerate from the SDK handles, provider imports or adapter ABI. Keep in sync with the declarations. |
| `sdk/include/dk/shared/imports.h` | View, Recorder | Regenerate from the SDK handles, provider imports or adapter ABI. Keep in sync with the declarations. |

## Build hashes (31)

| Existing path | Review | Disposition |
| --- | --- | --- |
| `runtime/apps/digikit-menu/build/digikit-menu.dko.prov.json` | View, Recorder | Source hash only. Other fields are identical. |
| `runtime/core/build/package.dko.prov.json` | Pool, Link, View, Recorder | Source hash only. Other fields are identical. |
| `runtime/core/build/runtime.dko.prov.json` | Pool, Link, View, Recorder | Source hash only. Other fields are identical. |
| `runtime/platform/dsp-link/build/dsp-link-cf.dko.prov.json` | Link, Recorder | Source hash only. Other fields are identical. |
| `runtime/platform/dsp-link/build/dsp-link-dn2.dko.prov.json` | Link | Source hash only. Other fields are identical. |
| `runtime/platform/dsp-link/build/dsp-link-dt2.dko.prov.json` | Link | Source hash only. Other fields are identical. |
| `runtime/platform/dsp-voice/build/dsp-voice-dsp.dko.prov.json` | Recorder | Source hash only. Other fields are identical. |
| `runtime/platform/dyndsp/build/dyndsp-dt2.dko.prov.json` | Link | Source hash only. Other fields are identical. |
| `runtime/platform/input/build/key-capture.dko.prov.json` | View, Recorder | Source hash only. Other fields are identical. |
| `runtime/platform/input/build/key-walk.dko.prov.json` | View | Source hash only. Other fields are identical. |
| `runtime/platform/peer-audio/build/peer-audio.dko.prov.json` | View, Recorder | Source hash only. Other fields are identical. |
| `runtime/platform/plusdrive-write/build/plusdrive-write.dko.prov.json` | Recorder | Source hash only. Other fields are identical. |
| `runtime/platform/sample-pool/build/sample-pool-dn2.dko.prov.json` | Recorder | Source hash only. Other fields are identical. |
| `runtime/platform/sample-pool/build/sample-pool-dt2.dko.prov.json` | Pool, Recorder | Source hash only. Other fields are identical. |
| `runtime/platform/ui/build/ui.dko.prov.json` | View, Recorder | Source hash only. Other fields are identical. |
| `runtime/platform/ui/build/views.dko.prov.json` | View, Recorder | Source hash only. Other fields are identical. |
| `runtime/platform/usb-bulk-audio/build/usb-bulk-audio.dko.prov.json` | Recorder | Source hash only. Other fields are identical. |
| `runtime/platform/usb-bulk/build/usb-bulk.dko.prov.json` | Recorder | Source hash only. Other fields are identical. |
| `services/fx/dks/build/fx-dsp-dn2.dko.prov.json` | Link | Source hash only. Other fields are identical. |
| `services/fx/dks/build/fx-dsp-dt2.dko.prov.json` | Link | Source hash only. Other fields are identical. |
| `services/fx/dks/build/fx.dko.prov.json` | Pool, Link, View, Recorder | Source hash only. Other fields are identical. |
| `services/lfo/dks/build/lfo.dko.prov.json` | View, Recorder | Source hash only. Other fields are identical. |
| `services/machines/dks/build/machines-dsp-dt2.dko.prov.json` | Link | Source hash only. Other fields are identical. |
| `services/machines/dks/build/machines-peer.dko.prov.json` | Pool, Link, View, Recorder | Source hash only. Other fields are identical. |
| `services/machines/dks/build/machines.dko.prov.json` | Pool, Link, View, Recorder | Source hash only. Other fields are identical. |
| `services/project/dks/build/project.dko.prov.json` | Pool, Link, View, Recorder | Source hash only. Other fields are identical. |
| `services/samples/dks/build/samples.dko.prov.json` | Pool, View, Recorder | Source hash only. Other fields are identical. |
| `services/sequencer/dks/build/sequencer-dn2.dko.prov.json` | View, Recorder | Source hash only. Other fields are identical. |
| `services/sequencer/dks/build/sequencer-dt2.dko.prov.json` | View, Recorder | Source hash only. Other fields are identical. |
| `services/sequencer/dks/build/sequencer-st.dko.prov.json` | View, Recorder | Source hash only. Other fields are identical. |
| `services/shortcuts/dks/build/shortcuts.dko.prov.json` | View, Recorder | Source hash only. Other fields are identical. |
