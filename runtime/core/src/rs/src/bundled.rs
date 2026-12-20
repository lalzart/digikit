//! Read-only companions compiled into MAIN. Only the package loader sees this
//! overlay. The host upload API, selection sectors and +Drive stay on the card.
pub(crate) use crate::store::{layout, seen, stage};
use crate::{hash32, level::Level, stage1::PackageSource, store};
use core::ptr;
use dkrt_abi::storage::StoreFile;
use dkrt_sdk::{sel::Record, *};

// The build helper emits a checked system image and four files in path order.
// Their lengths and hashes are constants. No file table is parsed at boot.
struct File {
    name: &'static [u8],
    data: &'static [u8],
    hash: [u8; 32],
}
include!(env!("DKRT_BUNDLE_RS"));

pub(crate) struct System;
impl PackageSource for System {
    unsafe fn open(&mut self) -> Result<u32, i32> {
        Ok(SYSTEM.len() as u32)
    }
    unsafe fn read(&mut self, offset: u32, dst: &mut [u8]) -> Result<usize, i32> {
        let from = offset as usize;
        if from >= SYSTEM.len() {
            return Ok(0);
        }
        let n = dst.len().min(SYSTEM.len() - from);
        ptr::copy_nonoverlapping(SYSTEM.as_ptr().add(from), dst.as_mut_ptr(), n);
        Ok(n)
    }
}

pub(crate) fn defaults(r: &mut Record, empty: bool, card: u32, level: Level) -> bool {
    if !empty || card != CARD_BLANK || level != Level::Normal {
        return false;
    }
    for (k, name) in [b"modules/sketchbook.dkm".as_slice(), b"modules/capicola.dkm"]
        .iter()
        .enumerate()
    {
        r.paths[k][..name.len()].copy_from_slice(name);
    }
    r.count = 2;
    true
}

// File-relative sectors above the physical store range. Never send these
// values to block I/O. Each file owns at most one staging buffer.
const BASE: u32 = 0x4000_0000;
const SPAN: u32 = (STAGE_BYTES as u32) / 512;
fn first(i: usize) -> u32 {
    BASE + (i as u32) * SPAN
}

unsafe fn matches(key: *const u8, name: &[u8], prefix: bool) -> bool {
    for (i, &ch) in name.iter().enumerate() {
        let b = *key.add(i);
        if b == 0 {
            return prefix;
        }
        if b != ch {
            return false;
        }
    }
    *key.add(name.len()) == 0
}

pub(crate) unsafe fn find(key: *const u8) -> Result<StoreFile, i32> {
    for (i, f) in FILES.iter().enumerate() {
        if matches(key, f.name, false) {
            return Ok(StoreFile {
                first: first(i),
                size: f.data.len() as u32,
                sha: f.hash,
            });
        }
    }
    store::find(key)
}

pub(crate) unsafe fn load_to_stage(file: &StoreFile) -> i32 {
    if file.first < BASE {
        return store::load_to_stage(file);
    }
    let i = ((file.first - BASE) / SPAN) as usize;
    let Some(f) = FILES.get(i) else {
        return E_READ;
    };
    if file.first != first(i) || file.size as usize != f.data.len() || f.data.len() > STAGE_BYTES {
        return E_READ;
    }
    ptr::copy_nonoverlapping(f.data.as_ptr(), stage(), f.data.len());
    if file.sha != f.hash || hash32::slot_of(stage(), file.size) != f.hash {
        return E_SHA;
    }
    OK
}

pub(crate) unsafe extern "C" fn read_sector(sector: u32, out: *mut u8) -> i32 {
    if sector < BASE {
        return store::read_sector(sector, out);
    }
    let rel = sector - BASE;
    let Some(f) = FILES.get((rel / SPAN) as usize) else {
        return E_READ;
    };
    let from = (rel % SPAN) as usize * 512;
    if from >= f.data.len() {
        return E_READ;
    }
    let n = 512.min(f.data.len() - from);
    ptr::copy_nonoverlapping(f.data.as_ptr().add(from), out, n);
    ptr::write_bytes(out.add(n), 0, 512 - n);
    OK
}

fn path(name: &[u8]) -> [u8; 64] {
    let mut p = [0; 64];
    p[..name.len()].copy_from_slice(name);
    p
}

pub(crate) unsafe fn find_name(prefix: *const u8, name: &[u8], out: *mut [u8; 64]) -> i32 {
    for f in &FILES {
        if matches(prefix, f.name, true) {
            let p = path(f.name);
            if dkrt_abi::store_path::last_part_is(&p, name) {
                *out = p;
                return f.name.len() as i32;
            }
        }
    }
    store::find_name(prefix, name, out)
}

// Stable merge with a bounded card list. Replace duplicate keys, never
// overwrite the card copy. Both service discovery and the menu use this.
unsafe fn merge(prefix: *const u8, out: *mut DkrtStoreEntry, max: usize, mut n: usize) -> i32 {
    for (i, f) in FILES.iter().enumerate() {
        if !matches(prefix, f.name, true) {
            continue;
        }
        let p = path(f.name);
        let mut at = 0;
        while at < n && (*out.add(at)).path < p {
            at += 1;
        }
        if at == max {
            continue;
        }
        if at == n || (*out.add(at)).path != p {
            let end = n.min(max - 1);
            ptr::copy(out.add(at), out.add(at + 1), end - at);
            n = (n + 1).min(max);
        }
        out.add(at).write(DkrtStoreEntry {
            path: p,
            first: first(i),
            size: f.data.len() as u32,
        });
    }
    n as i32
}

pub(crate) unsafe extern "C" fn list(prefix: *const u8, out: *mut DkrtStoreEntry, max: u32) -> i32 {
    if max == 0 {
        return 0;
    }
    let n = store::list(prefix, out, max);
    if n < 0 && n != E_NOT_FOUND {
        return n;
    }
    merge(prefix, out, max as usize, n.max(0) as usize)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::level::SafeReason;

    #[test]
    fn defaults_only_on_a_known_blank_normal_boot() {
        let mut r = Record::empty();
        for state in [CARD_FOREIGN, CARD_OURS, CARD_UNREADABLE, CARD_UNKNOWN, CARD_TOO_SMALL] {
            assert!(!defaults(&mut r, true, state, Level::Normal));
        }
        assert!(!defaults(&mut r, false, CARD_BLANK, Level::Normal));
        assert!(!defaults(&mut r, true, CARD_BLANK, Level::Safe(SafeReason::Key)));
        assert_eq!(r.count, 0);
        assert!(defaults(&mut r, true, CARD_BLANK, Level::Normal));
        assert_eq!(r.count, 2);
        for name in &r.paths[..2] {
            assert!(unsafe { find(name.as_ptr()) }.is_ok());
        }
    }

    #[test]
    fn streamed_system_has_an_exact_short_tail() {
        let mut source = System;
        let mut buf = [0; 2048];
        assert_eq!(unsafe { source.open() }, Ok(SYSTEM.len() as u32));
        for (i, bytes) in SYSTEM.chunks(buf.len()).enumerate() {
            let offset = i * buf.len();
            assert_eq!(unsafe { source.read(offset as u32, &mut buf) }, Ok(bytes.len()));
            assert_eq!(&buf[..bytes.len()], bytes);
        }
        assert_eq!(unsafe { source.read(u32::MAX, &mut buf) }, Ok(0));
    }

    #[test]
    fn read_only_sectors_have_no_cross_file_reads() {
        let mut buf = [0xaa; 512];
        for (i, f) in FILES.iter().enumerate() {
            let p = path(f.name);
            let file = unsafe { find(p.as_ptr()) }.unwrap();
            assert_eq!(file.first, first(i));
            assert_eq!(file.sha, unsafe { hash32::slot_of(f.data.as_ptr(), file.size) });
            for (j, chunk) in f.data.chunks(512).enumerate() {
                assert_eq!(unsafe { read_sector(first(i) + j as u32, buf.as_mut_ptr()) }, OK);
                assert_eq!(&buf[..chunk.len()], chunk);
                assert!(buf[chunk.len()..].iter().all(|b| *b == 0));
            }
            let end = first(i) + file.size.div_ceil(512);
            if end < first(i + 1) {
                assert_eq!(unsafe { read_sector(end, buf.as_mut_ptr()) }, E_READ);
            }
        }
        assert_eq!(unsafe { read_sector(u32::MAX, buf.as_mut_ptr()) }, E_READ);
    }

    #[test]
    fn listing_replaces_a_duplicate_and_limits_writes_to_capacity() {
        let make = |name: &[u8]| DkrtStoreEntry {
            path: path(name),
            first: 2,
            size: 7,
        };
        let mut entries = [
            make(b"modules/bass.dkm"),
            make(b"modules/capicola.dkm"),
            make(b"modules/z.dkm"),
            make(b""),
            make(b"guard"),
        ];
        let prefix = b"modules/\0".as_ptr();
        assert_eq!(unsafe { merge(prefix, entries.as_mut_ptr(), 4, 3) }, 4);
        assert_eq!(entries[0].first, 2);
        assert_eq!(entries[1].first, first(0));
        assert_eq!(entries[2].first, first(1));
        assert_eq!(entries[3].path, path(b"modules/z.dkm"));
        assert_eq!(entries[4].path, path(b"guard"));
        assert_eq!(unsafe { merge(prefix, entries.as_mut_ptr(), 1, 1) }, 1);
        assert_eq!(entries[0].path, path(b"modules/bass.dkm"));
        let mut result = [0; 64];
        assert_eq!(unsafe { find_name(prefix, b"sketchbook.dkm", &mut result) }, 22);
        assert_eq!(result, path(b"modules/sketchbook.dkm"));
    }
}
