use super::{
    inventory::{Review, Take, audio_frames},
    maps, native, scan,
};
use plusdrive_format::{
    Content, Header, Pool, SECTOR, SparseImage, StoreFile, Tree, TreeFile, TreeOptions,
    build_tree_image, dt2_layout, encode_header, read_store,
};
use std::path::Path;

const FILE: &str = "Sketchbook/DEMO-A01-BUF1-00000011";
const ALIAS: &str = "Sketchbook/DEMO-A02-BUF1-00000011";
const RETRY: &str = "Sketchbook/DEMO-A01-BUF1-00000081";
const STAMP: u32 = 0x12345678;
const NAME: [u8; 16] = *b"DEMO\0\0\0\0\0\0\0\0\0\0\0\0";

fn audio() -> Vec<u8> {
    dksample::build_native_sample(&[0x12; 141 * 4], true).unwrap()
}
fn hash() -> u32 {
    dksample::content_hash(&audio()) | 1
}
fn set(bytes: &mut [u8], offset: usize, n: u32) {
    bytes[offset..offset + 4].copy_from_slice(&n.to_be_bytes());
}

fn fixture() -> Review {
    let mut r = Review::default();
    r.projects.insert(1, (STAMP, NAME));
    for (path, id, record) in [(FILE, 17, 4), (ALIAS, 17, 5), (RETRY, 129, 6)] {
        r.takes.insert(
            path.into(),
            Take {
                id,
                record,
                size: 644,
                frames: 141,
                hash: hash(),
                ..Default::default()
            },
        );
    }
    r
}

fn map(slot: u32, pat: u32) -> (String, [u8; SECTOR]) {
    let kit = slot << 8 | (pat + 1);
    let mut page = [0; SECTOR];
    page[..4].copy_from_slice(b"SBL2");
    for (at, n) in [
        (4, STAMP),
        (8, kit),
        (12, pat),
        (16, 129),
        (20, 1),
        (64, 17),
        (68, 141),
        (72, hash()),
    ] {
        set(&mut page, at, n);
    }
    page[24..40].copy_from_slice(&NAME);
    page[78..82].copy_from_slice(b"DEMO");
    (
        format!(
            "sketchbook/links/{STAMP:08X}-{kit:08X}-{pat:02X}-44454D4F000000000000000000000000.sbl"
        ),
        page,
    )
}

fn image(tree: Tree) -> SparseImage {
    build_tree_image(tree, TreeOptions::default(), None)
        .unwrap()
        .image
}

#[test]
fn shared_audio_across_patterns_and_project_slots_preserves_each_owner() {
    let mut r = fixture();
    r.projects.insert(128, (STAMP, NAME));
    for slot in [1, 128] {
        for pat in 0..128 {
            let (path, mut page) = map(slot, pat);
            page.copy_within(64..92, 484);
            maps::decode(&page, &path, false, &mut r).unwrap();
        }
    }
    assert!(r.issues.is_empty());
    assert_eq!(r.takes[FILE].current.len(), 512);
    assert!(
        r.render("", true)
            .contains("saved #128 \"DEMO\" 12345678 H16 T16")
    );
}

#[test]
fn matching_numbers_in_separate_maps_do_not_merge_distinct_paths() {
    let mut r = fixture();
    let (a, page) = map(1, 0);
    maps::decode(&page, &a, false, &mut r).unwrap();
    let (b, mut page) = map(1, 1);
    page[76] = 1;
    maps::decode(&page, &b, false, &mut r).unwrap();
    assert!(r.issues.is_empty());
    assert_eq!(r.takes[FILE].current.len(), 1);
    assert_eq!(r.takes[ALIAS].current.len(), 1);
    assert!(r.render("", false).contains("HOLD  ID 129"));
    assert!(!r.render("", false).contains("LINKED  ID"));
}

#[test]
fn retry_and_manual_pending_protect_otherwise_unlinked_audio() {
    let mut r = fixture();
    let (path, mut page) = map(1, 0);
    set(&mut page, 64, 129);
    maps::decode(&page, &path, false, &mut r).unwrap();
    assert!(r.render("", true).contains("LINKED  ID 129"));
    assert!(
        r.render("", false)
            .contains(&format!("REVIEW  ID 17  {FILE}"))
    );
    r.pending(&[FILE.into()]);
    assert!(
        r.render("", false)
            .contains(&format!("HOLD  ID 17  {FILE}"))
    );
    r.pending(&["Sketchbook/absent".into()]);
    assert!(!r.render("", true).contains("REVIEW  ID"));
}

#[test]
fn historical_slot_or_name_mismatch_is_still_a_reference() {
    for owner in [None, Some((STAMP + 1, NAME)), Some((STAMP, [b'Z'; 16]))] {
        let mut r = fixture();
        r.projects.clear();
        if let Some(owner) = owner {
            r.projects.insert(1, owner);
        }
        let (path, page) = map(1, 0);
        maps::decode(&page, &path, false, &mut r).unwrap();
        assert_eq!(r.old, 1);
        assert!(r.render("", true).contains(&format!("KEEP  ID 17  {FILE}")));
    }
}

#[test]
fn conflicting_track_rows_protect_both_files_and_block_all_review() {
    let mut r = fixture();
    let (path, mut page) = map(1, 0);
    page.copy_within(64..92, 92);
    page[104] = 1;
    maps::decode(&page, &path, false, &mut r).unwrap();
    assert!(r.takes[FILE].uncertain && r.takes[ALIAS].uncertain);
    assert!(r.render("", true).contains("conflicting ID"));
    assert!(!r.render("", true).contains("REVIEW  ID"));
}

#[test]
fn missing_damaged_or_unrecognized_map_data_never_clears_other_audio() {
    let (path, page) = map(1, 0);
    for index in [3, 7, 11, 15, 23, 24, 47, 71, 72, 90, 91, 106] {
        let mut r = fixture();
        let mut bad = page;
        bad[index] ^= 1;
        if let Err(message) = maps::decode(&bad, &path, false, &mut r) {
            r.issue(message);
        }
        assert!(!r.issues.is_empty(), "offset {index}");
        assert!(!r.render("", true).contains("REVIEW  ID"));
    }
    let mut r = fixture();
    r.takes.remove(FILE);
    maps::decode(&page, &path, false, &mut r).unwrap();
    assert!(r.render("", true).contains("missing Sketchbook/"));
    assert!(!r.render("", true).contains("REVIEW  ID"));
    assert!(maps::decode(&page[..511], &path, false, &mut r).is_err());
}

#[test]
fn alternate_store_header_keeps_recovery_only_maps_and_detects_a_torn_copy() {
    let (path, page) = map(1, 0);
    let mut tree = Tree::default();
    tree.files.push(TreeFile {
        path: FILE.into(),
        content: Content::Plain(audio()),
    });
    tree.store.push(StoreFile::file(path, page.to_vec()));
    let mut img = image(tree);
    let layout = dt2_layout();
    let area = layout.store.as_ref().unwrap();
    let store = read_store(&img, area.first_sector, area.store_limit(), area.header_b())
        .unwrap()
        .unwrap();
    let newer = Header {
        count: 0,
        table_sectors: 0,
        table_first: 1,
        table_crc: 0,
        seq: store.seq + 1,
        used: 1,
        area: (area.end_sector - area.first_sector) as u32,
    };
    let at = area.header_b() * SECTOR as u64;
    img.replace_at(at, &encode_header(&newer)).unwrap();
    let mut r = Review::default();
    r.audio(&img);
    maps::scan(&img, &layout, &mut r);
    assert!(r.issues.is_empty(), "{:?}", r.issues);
    assert_eq!((r.maps, r.recovery), (0, 1));
    assert!(r.render("", true).contains("KEEP  ID 17"));
    let mut torn = encode_header(&newer);
    torn[30] ^= 1;
    img.replace_at(at, &torn).unwrap();
    let mut r = fixture();
    maps::scan(&img, &layout, &mut r);
    assert!(r.render("", true).contains("incomplete recovery store"));
    assert!(!r.render("", true).contains("REVIEW  ID"));
}

#[test]
fn single_channel_files_match_the_frame_count_in_the_existing_map() {
    for frames in [141, 282, 7059] {
        let mono = dksample::build_native_sample(&vec![0x12; frames * 2], false).unwrap();
        let hash = dksample::content_hash(&mono) | 1;
        let mut tree = Tree::default();
        tree.files.push(TreeFile {
            path: FILE.into(),
            content: Content::Plain(mono),
        });
        let mut r = Review::default();
        r.projects.insert(1, (STAMP, NAME));
        r.audio(&image(tree));
        let (path, mut page) = map(1, 0);
        set(&mut page, 68, frames as u32);
        set(&mut page, 72, hash);
        maps::decode(&page, &path, false, &mut r).unwrap();
        assert!(r.issues.is_empty(), "{:?}", r.issues);
        assert_eq!(r.takes[FILE].current.len(), 1);
        // A 282-frame mono file is the same size as 141 stereo frames.
        set(&mut page, 68, if frames == 282 { 141 } else { 282 });
        maps::decode(&page, &path, false, &mut r).unwrap();
        assert!(r.takes[FILE].uncertain);
    }
}

#[test]
fn malformed_native_header_pcm_or_trailer_is_not_a_candidate() {
    assert_eq!(audio_frames(&audio(), hash()), Some(141));
    for index in [0, 7, 8, 20, 63, 66, 643] {
        let mut bytes = audio();
        bytes[index] ^= 1;
        assert_eq!(audio_frames(&bytes, hash()), None);
        if index != 66 {
            assert_eq!(
                audio_frames(&bytes, dksample::content_hash(&bytes) | 1),
                None
            );
        }
    }
    assert_eq!(audio_frames(&audio()[..643], hash()), None);
    assert!(scan(Path::new("no-such-review-card"), &[]).is_err());
}

#[test]
fn unknown_managed_files_and_legacy_maps_are_visible_and_block_review() {
    let mut tree = Tree::default();
    for path in [FILE, "Sketchbook/OLD", "Sketchbook/OTHER/NAME"] {
        tree.files.push(TreeFile {
            path: path.into(),
            content: Content::Plain(audio()),
        });
    }
    let (path, mut page) = map(1, 0);
    page[..4].copy_from_slice(b"SBL1");
    tree.store.push(StoreFile::file(path, page.to_vec()));
    let img = image(tree);
    let mut r = Review::default();
    r.audio(&img);
    maps::scan(&img, &dt2_layout(), &mut r);
    let report = r.render("", true);
    assert!(report.contains("Sketchbook/OLD"));
    assert!(report.contains("Sketchbook/OTHER/NAME"));
    assert!(report.contains("unknown map format"));
    assert!(report.contains("HOLD  ID 17"));
    assert!(!report.contains("REVIEW  ID"));
}

#[test]
fn native_key_fallback_at_last_slot_and_embedded_presets_protect_matching_audio() {
    let mut project = vec![0; 0xdd9604];
    for (at, n) in [(0, 0xbeefbace), (4, 5), (24, STAMP), (0xdd9600, 0xbacef00c)] {
        set(&mut project, at, n);
    }
    project[8..24].copy_from_slice(&NAME);
    project[13..17].copy_from_slice(b"TAIL");
    let mut key = [0; 16];
    for (at, n) in [(0, 0x800), (4, hash()), (8, 644), (12, 42)] {
        set(&mut key, at, n);
    }
    let end = 0xdc86fb + 1024 * 16;
    project[end - 16..end].copy_from_slice(&key);
    let mut tree = Tree::default();
    tree.slots.slots.insert((Pool::Projects, 127), project);
    let mut preset = vec![0x12; 256];
    preset[173..189].copy_from_slice(&key);
    tree.slots
        .slots
        .insert((Pool::Sounds, 2047), preset.clone());
    tree.slots.slots.insert((Pool::Kits, 1023), preset);
    let mut r = fixture();
    native::scan(&image(tree), &dt2_layout(), &mut r);
    assert!(r.issues.is_empty(), "{:?}", r.issues);
    assert_eq!((r.inspected, r.native_keys), (128, 1024));
    assert_eq!(r.projects[&128], (STAMP, NAME));
    assert_eq!(r.takes[FILE].native.len(), 3);
    assert!(r.render("", true).contains("sample slot 1023"));
    assert!(!r.render("", true).contains("REVIEW  ID"));
}

#[test]
fn stale_native_ids_unknown_projects_and_partial_slots_block_all_review() {
    let mut tree = Tree::default();
    let mut project = vec![0; 0xc3e404];
    for (at, n) in [
        (0, 0xbeefbace),
        (4, 3),
        (24, STAMP),
        (0xc3e400, 0xbacef00c),
        (0xc2d6fb, 4),
        (0xc2d6ff, hash() ^ 2),
        (0xc2d703, 644),
    ] {
        set(&mut project, at, n);
    }
    project[8..24].copy_from_slice(&NAME);
    tree.slots.slots.insert((Pool::Projects, 0), project);
    tree.slots
        .slots
        .insert((Pool::Projects, 17), vec![0x0e; 256]);
    let mut partial = vec![0; 1024];
    partial[523] = 10;
    tree.slots.slots.insert((Pool::Sounds, 25), partial);
    let mut r = fixture();
    native::scan(&image(tree), &dt2_layout(), &mut r);
    let report = r.render("", true);
    assert!(r.takes[FILE].uncertain);
    assert!(report.contains("native ID points at"));
    assert!(report.contains("unrecognized native project version"));
    assert!(report.contains("missing header with nonblank data"));
    assert!(!report.contains("REVIEW  ID"));
}

fn cleared_image(marker: &str, data: &[u8]) -> SparseImage {
    let mut tree = Tree::default();
    for slot in [1, 2] {
        let (path, page) = map(slot, 0);
        tree.store.push(StoreFile::file(path, page.to_vec()));
    }
    tree.store.push(StoreFile::file(marker, data.to_vec()));
    image(tree)
}

#[test]
fn clear_protects_all_prior_names_of_only_one_slot_and_stamp() {
    let mut r = fixture();
    r.projects.insert(2, (STAMP, NAME));
    let img = cleared_image("sketchbook/cleared/12345678-01.hold", &[1]);
    maps::scan(&img, &dt2_layout(), &mut r);
    assert!(r.issues.is_empty(), "{:?}", r.issues);
    let (path, mut page) = map(2, 1);
    page[24..28].copy_from_slice(b"PAST");
    let path = path.replace("44454D4F", "50415354");
    maps::decode(&page, &path, false, &mut r).unwrap();
    assert_eq!(r.takes[FILE].current.len(), 1);
    assert_eq!(r.takes[FILE].other.len(), 2);
    let report = r.render("", true);
    assert!(report.contains("CLEAR hold | slot #002 stamp 12345678"));
    assert!(report.contains("saved #001"));
    assert!(report.contains("cleared #002 \"DEMO\""));
    assert!(report.contains("cleared #002 \"PAST\""));
    let mut r = fixture();
    r.projects.insert(2, (STAMP, NAME));
    let img = cleared_image("sketchbook/cleared/12345679-01.hold", &[1]);
    maps::scan(&img, &dt2_layout(), &mut r);
    assert_eq!(r.takes[FILE].current.len(), 2);
}

#[test]
fn reset_names_require_a_matching_clear_marker() {
    for (path, valid) in [
        ("sketchbook/cleared/12345678-01.hold", true),
        ("sketchbook/cleared/12345678-00.hold", false),
    ] {
        let mut r = fixture();
        r.reset_names.insert((2, STAMP));
        maps::scan(&cleared_image(path, &[1]), &dt2_layout(), &mut r);
        assert_eq!(r.issues.is_empty(), valid);
        assert_eq!(
            r.render("", true).contains("without a matching CLEAR hold"),
            !valid
        );
    }
}

#[test]
fn unrecognized_short_or_corrupt_clear_marker_blocks_all_review() {
    const GOOD: &str = "sketchbook/cleared/12345678-01.hold";
    for (path, bytes) in [
        (GOOD, vec![1, 0]),
        (GOOD, vec![0]),
        ("sketchbook/cleared/12345678-80.hold", vec![1]),
        ("sketchbook/cleared/12345678-1.hold", vec![1]),
    ] {
        let mut r = fixture();
        maps::scan(&cleared_image(path, &bytes), &dt2_layout(), &mut r);
        assert!(!r.issues.is_empty());
        assert!(!r.render("", true).contains("REVIEW  ID"));
    }
    let layout = dt2_layout();
    let area = layout.store.as_ref().unwrap();
    let mut img = cleared_image(GOOD, &[1]);
    let store = read_store(&img, area.first_sector, area.store_limit(), area.header_b())
        .unwrap()
        .unwrap();
    let file = store.files().find(|e| e.path == GOOD).unwrap();
    let base = area.first_sector * SECTOR as u64;
    let mut content = img.ranges()[&base].clone();
    content[file.first_sector as usize * SECTOR] ^= 1;
    img.replace_at(base, &content).unwrap();
    let mut r = fixture();
    maps::scan(&img, &layout, &mut r);
    assert!(r.render("", true).contains("damaged CLEAR hold"));
    assert!(!r.render("", true).contains("REVIEW  ID"));
}
