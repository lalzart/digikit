# Review saved Sketchbook takes

Run this offline on a **stopped emulator snapshot** for Digitakt II OS 1.17. Keep its original `card.img` and matching `overlay.bin` together. A capture with no writes still needs its empty overlay. An exported sample folder or a live session cannot supply the same evidence.

From the repository root, point the reader at the directory containing both files.

```sh
cargo run --locked --release -p plusdrive-format --example sketchbook_review -- /path/to/snapshot --all
```

Omit `--all` to hide linked takes. If a failed save is awaiting retry, add the exact path with `--pending Sketchbook/REMEDIALCAB-A01-BUF1-00000081`. Repeat for other pending files. The reader prints to standard output. It cannot modify the card, remove a link or reclaim space.

| Result | Meaning |
| --- | --- |
| `LINKED` | A current project and pattern reference this file. The lines below it identify the slot, project, stamp, pattern and track. |
| `KEEP` | A historical map, recovery copy or possible native sample reference needs protection. |
| `HOLD` | A pending save, reservation, conflict, damaged file or incomplete inventory prevents a conclusion. |
| `REVIEW` | No matching saved reference was found in this snapshot. Check the original session, retries, backups and other cards before drawing conclusions. |

**No result authorizes deletion.** The image cannot reveal live BUFs, unsaved freezes or the in-memory retry queue. A matching reservation is a warning. An absent reservation cannot rule out a pending write. For example, in the [failed-save trial](../../../../docs/findings/193-sketchbook-composition.md), file 129 was present but unlinked until retry succeeded. After retry, the old A01 file 17 had no map reference. A different A02 file also numbered 17 was still in use.

## Coverage and limits

The [reader](../../../../packages/emulator/plusdrive/examples/sketchbook_review/main.rs) checks the managed folder, native sample structure, length and content hash. It reads both store header copies and every SBL2 map, including old owners and detached projects. It matches the complete audio path and expected content. A local take number alone cannot identify a file. Unsupported map formats, inconsistent rows, missing files and filesystem warnings suppress all `REVIEW` results.

Sketchbook 0.7.0 uses one channel for MONO, L and R. Earlier captures and L R use two. The reader verifies the file's channel field, calculates its frame count and checks it against the project link. A mono take twice as long as a stereo take can have the same byte count. Both can be linked in one project.

After CLEAR, a file such as `sketchbook/cleared/56650DAA-01.hold` protects all former names in slot 002 with stamp `56650DAA`. The suffix is a zero-based slot in hexadecimal. The report lists those maps as `cleared` and preserves their audio. A malformed marker, a marker found only in the recovery copy or a reset project name without a matching marker blocks review.

The scan includes all 128 saved project slots, the working project, both boot copies, and all kit and sound slots. It checks the 1,024 native sample keys per recognized project and looks for embedded hash and length pairs. A possible match protects every corresponding file, even if a record number changed. This can overcount. The report covers only references recoverable from the supplied snapshot.

Exit 0 means the inventory completed. Exit 2 means `INCOMPLETE` and all files must be retained. Exit 1 means no usable review was possible. Some native-created directories cause a reader warning about the parent field at inode offset 8. The report also checks the directory's own `.` and `..` entries and keeps the warning visible.

Run the focused tests with `cargo test --locked --release -p plusdrive-format --example sketchbook_review`.
