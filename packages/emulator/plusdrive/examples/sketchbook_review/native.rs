//! Project pool and the independent working and boot copies. Findings 14, 40, 121.
//! Inspect one occupied record at a time rather than retaining up to 128 large projects.
use super::inventory::{Review, word};
use emmc_card::RandomAccessRead;
use plusdrive_format::{CardLayout, MMCFS_HEADER_MAGIC, Pool, RegionRole, SECTOR};
use std::collections::HashMap;

const V5_TABLE: usize = 0xdc86fb;
const V3_TABLE: usize = 0xc2d6fb;
const SLOTS: usize = 1024;

fn blank(data: &[u8]) -> bool {
    matches!(data.first(), Some(0 | 0xff)) && data[1..] == data[..data.len() - 1]
}

struct Index {
    by_key: HashMap<u64, Vec<String>>,
    by_id: HashMap<u32, String>,
    first: [bool; 256],
}

impl Index {
    fn new(out: &Review) -> Self {
        let mut keys = Self {
            by_id: HashMap::new(),
            by_key: HashMap::new(),
            first: [false; 256],
        };
        for (path, t) in &out.takes {
            keys.by_key
                .entry((u64::from(t.hash) << 32) | u64::from(t.size))
                .or_default()
                .push(path.clone());
            keys.first[(t.hash >> 24) as usize] = true;
            keys.by_id.insert(t.record, path.clone());
        }
        keys
    }

    // Retain a content match even after the native record number changes.
    // Native kits, sound presets and projects can carry copies outside the table.
    fn embedded(&self, bytes: &[u8], label: &str, out: &mut Review) {
        if self.by_key.is_empty() {
            return;
        }
        for data in bytes.windows(16) {
            if !self.first[data[4] as usize] {
                continue;
            }
            let key = u64::from_be_bytes(data[4..12].try_into().unwrap());
            if let Some(paths) = self.by_key.get(&key) {
                for path in paths {
                    out.takes
                        .get_mut(path)
                        .unwrap()
                        .native
                        .insert(format!("possible native key in {label}"));
                }
            }
        }
    }

    fn project(&self, bytes: &[u8], slot: Option<u32>, label: &str, out: &mut Review) {
        let (offset, tail) = match bytes.get(4..8) {
            Some([0, 0, 0, 5]) => (V5_TABLE, 0xdd9600),
            Some([0, 0, 0, 3]) => (V3_TABLE, 0xc3e400),
            _ => return out.issue(format!("{label} unrecognized native project version")),
        };
        if bytes.len() < tail + 4
            || word(bytes, 0) != MMCFS_HEADER_MAGIC
            || word(bytes, tail) != 0xbacef00c
        {
            return out.issue(format!("{label} incomplete native project"));
        }
        if let Some(n) = slot {
            // Native RENAME may leave the old suffix after the first NUL.
            // sb_links_load zero-pads the name when building the map key.
            let mut name: [u8; 16] = bytes[8..24].try_into().unwrap();
            if let Some(end) = name.iter().position(|&c| c == 0) {
                name[end..].fill(0);
            }
            let stamp = word(bytes, 24);
            if name[0] == 0 || stamp == 0 || stamp == u32::MAX {
                out.issue(format!("{label} ambiguous project owner"));
            } else if name.starts_with(b"NEW PROJECT\0") {
                // A stock reset can preserve the stamp. The store must
                // corroborate this slot before we call it a known clear.
                out.reset_names.insert((n, stamp));
            } else {
                out.projects.insert(n, (stamp, name));
            }
        }
        let stop = offset + SLOTS * 16;
        for (index, key) in bytes[offset..stop].chunks_exact(16).enumerate() {
            out.native_keys += 1;
            if key == [0; 16] || (word(key, 0) == u32::MAX && key[4..] == [0; 12]) {
                continue;
            }
            let hash = word(key, 4);
            let size = word(key, 8);
            let at = format!("{label} sample slot {index}");
            if hash & 1 == 0 || size < 80 {
                out.issue(format!("{at} malformed sample key"));
            }
            // Word 3 is the record sequence, not another file ID.
            if let Some(path) = self.by_id.get(&word(key, 0)) {
                let t = out.takes.get_mut(path).unwrap();
                if t.hash != hash || t.size != size {
                    t.uncertain = true;
                    out.issue(format!(
                        "{at} native ID points at {path} with a different key"
                    ));
                }
            }
            if let Some(paths) = self
                .by_key
                .get(&u64::from_be_bytes(key[4..12].try_into().unwrap()))
            {
                for path in paths {
                    out.takes.get_mut(path).unwrap().native.insert(at.clone());
                }
            }
        }
        self.embedded(&bytes[..offset], label, out);
        self.embedded(&bytes[stop..], label, out);
    }
}

pub(super) fn scan(image: &dyn RandomAccessRead, layout: &CardLayout, out: &mut Review) {
    let keys = Index::new(out);
    let mut head = [0u8; SECTOR];
    let mut protection = [0u8; SECTOR];
    image.read_at(layout.header_sector * SECTOR as u64, &mut head);
    if word(&head, 0) != MMCFS_HEADER_MAGIC {
        out.issue("invalid native slot directory");
    }
    image.read_at(layout.table_sector * SECTOR as u64, &mut protection);
    for pool in layout.present_pools() {
        let cfg = layout.pool(pool).unwrap();
        let mut body = vec![0; cfg.slot_bytes];
        for i in 0..cfg.slots {
            let label = format!("{} #{:03}", pool.dir_name(), i + 1);
            let base = layout.slot_sector(pool, i) * SECTOR as u64;
            image.read_at(base, &mut body);
            if pool == Pool::Projects {
                out.inspected += 1;
            }
            if blank(&body) {
                if protection[cfg.bitmap_offset + i as usize / 8] & (1 << (i % 8)) != 0 {
                    out.issue(format!("{label} blank but write protected"));
                }
                continue;
            }
            if blank(&body[..SECTOR]) {
                out.issue(format!("{label} missing header with nonblank data"));
            }
            if pool == Pool::Projects {
                keys.project(&body, Some(i + 1), &label, out);
            } else {
                keys.embedded(&body, &label, out);
            }
        }
    }
    for region in &layout.regions {
        let mut record = vec![0; region.sectors as usize * SECTOR];
        image.read_at(region.sector * SECTOR as u64, &mut record);
        let label = format!("{:?} sector {:x}", region.role, region.sector);
        let body = if region.role == RegionRole::BootProject {
            if !blank(&record) && &record[..4] != b"COKi" {
                out.issue(format!("{label} incomplete boot project header"));
            }
            &record[0x110..]
        } else {
            &record[..]
        };
        if !blank(body) {
            keys.project(body, None, &label, out);
        }
    }
}
