//! Decode all SBL2 records, including owners no longer named by a native slot.
//! Mirror saved-links.c, project-owner.c and freeze-save.c.
use super::inventory::{Review, pattern, prefix, valid_frames, word};
use emmc_card::RandomAccessRead;
use plusdrive_format::{CardLayout, SECTOR, Store, read_store, read_store_file};
use std::collections::{BTreeMap, BTreeSet};

const LINKS: &str = "sketchbook/links/";
const CLEARED: &str = "sketchbook/cleared/";

fn clear_owner(path: &str) -> Option<(u32, u32)> {
    let (stamp, index) = path
        .strip_prefix(CLEARED)?
        .strip_suffix(".hold")?
        .split_once('-')?;
    let stamp = u32::from_str_radix(stamp, 16).ok()?;
    let index = u32::from_str_radix(index, 16).ok()?;
    if stamp == 0
        || stamp == u32::MAX
        || index >= 128
        || path != format!("{CLEARED}{stamp:08X}-{index:02X}.hold")
    {
        return None;
    }
    Some((index + 1, stamp))
}

// Present only the other header to the same checked reader. No sector is written.
struct Other<'a>(&'a dyn RandomAccessRead, u64);
impl RandomAccessRead for Other<'_> {
    fn len(&self) -> u64 {
        self.0.len()
    }
    fn read_at(&self, at: u64, out: &mut [u8]) -> usize {
        if at == self.1 * SECTOR as u64 && out.len() == SECTOR {
            out.fill(0);
            return SECTOR;
        }
        self.0.read_at(at, out)
    }
}

pub(super) fn scan(image: &dyn RandomAccessRead, layout: &CardLayout, out: &mut Review) {
    let Some(area) = &layout.store else {
        return out.issue("no store layout");
    };
    let first = area.first_sector;
    let read = |img| read_store(img, first, area.store_limit(), area.header_b());
    let current = match read(image) {
        Ok(Some(s)) => s,
        Ok(None) => return out.issue("missing DigiKit store"),
        Err(e) => return out.issue(e.to_string()),
    };
    inspect(image, first, &current, None, out);
    for (slot, stamp) in out.reset_names.difference(&out.cleared) {
        out.issues.insert(format!(
            "slot #{slot:03} stamp {stamp:08X} has the reset name without a matching CLEAR hold"
        ));
    }
    let hide = if current.from_b {
        area.header_b()
    } else {
        first
    };
    let other = Other(image, hide);
    match read(&other) {
        Ok(Some(s)) => {
            if s.seq == current.seq && s.entries != current.entries {
                out.issue("store headers disagree at the same sequence");
            }
            inspect(image, first, &s, Some(&current), out);
        }
        Ok(None) => {
            let mut raw = [0; SECTOR];
            let at = if current.from_b {
                first
            } else {
                area.header_b()
            };
            image.read_at(at * SECTOR as u64, &mut raw);
            if raw != [0; SECTOR] && raw != [0xff; SECTOR] {
                out.issue("unrecognized alternate store header");
            }
        }
        Err(e) => out.issue(format!("incomplete recovery store: {e}")),
    }
}

fn inspect(
    image: &dyn RandomAccessRead,
    first: u64,
    store: &Store,
    current: Option<&Store>,
    out: &mut Review,
) {
    let mut paths = BTreeSet::new();
    // CLEAR can precede or follow its maps in the store table. A marker
    // retires every name under just one slot and stamp, never its audio.
    for entry in store.entries.iter().filter(|e| e.path.starts_with(CLEARED)) {
        let path = &entry.path;
        let Some(owner) = clear_owner(path) else {
            out.issue(format!("unrecognized CLEAR hold {path:?}"));
            continue;
        };
        if entry.is_dir
            || entry.size_bytes != 1
            || !matches!(read_store_file(image, first, entry).as_deref(), Ok([1]))
        {
            out.issue(format!("damaged CLEAR hold {path:?}"));
        }
        if current.is_none() {
            out.cleared.insert(owner);
        } else if !out.cleared.contains(&owner) {
            out.issue(format!("CLEAR hold only in recovery store {path:?}"));
        }
    }
    let active: BTreeSet<_> = current
        .into_iter()
        .flat_map(Store::files)
        .map(|e| (&e.path, e.first_sector, e.size_bytes, e.hash))
        .collect();
    for entry in &store.entries {
        let path = &entry.path;
        let lower = path.to_ascii_lowercase();
        if !lower.starts_with("sketchbook/") && !lower.ends_with(".sbl") {
            continue;
        }
        if !paths.insert(lower) {
            out.issue(format!("duplicate store path {path:?}"));
        }
        if path.starts_with(CLEARED)
            || (entry.is_dir && matches!(path.as_str(), "sketchbook/links" | "sketchbook/cleared"))
        {
            continue;
        }
        if entry.is_dir || !path.starts_with(LINKS) || entry.size_bytes != 512 {
            out.issue(format!("unknown or incomplete link map {path:?}"));
            continue;
        }
        if active.contains(&(path, entry.first_sector, entry.size_bytes, entry.hash)) {
            continue;
        }
        let page = match read_store_file(image, first, entry) {
            Ok(page) => page,
            Err(e) => {
                out.issue(e.to_string());
                continue;
            }
        };
        if let Err(reason) = decode(&page, path, current.is_some(), out) {
            out.issue(format!("{path:?} {reason}"));
        }
    }
}

fn row(data: &[u8]) -> Option<(String, u32, u32)> {
    let id = word(data, 0);
    let frames = word(data, 4);
    if !valid_frames(frames) {
        return None;
    }
    let hash = word(data, 8);
    let origin = u32::from(data[12]);
    let buf = data[13];
    let name = &data[14..];
    let end = name.iter().position(|&b| b == 0)?;
    if !prefix(&name[..end])
        || name[end..].iter().any(|&b| b != 0)
        || origin >= 128
        || buf >= 4
        || hash & 1 == 0
        || id == 0
    {
        return None;
    }
    let file = format!(
        "Sketchbook/{}-{}-BUF{}-{id:08X}",
        std::str::from_utf8(&name[..end]).ok()?,
        pattern(origin),
        buf + 1
    );
    Some((file, frames, hash))
}

pub(super) fn decode(
    page: &[u8],
    path: &str,
    recovery: bool,
    out: &mut Review,
) -> Result<(), &'static str> {
    if page.len() != 512 || &page[..4] != b"SBL2" {
        return Err("unknown map format or length");
    }
    let stamp = word(page, 4);
    let kit = word(page, 8);
    let pat = word(page, 12);
    let high = word(page, 16);
    let slot = kit >> 8;
    let name: [u8; 16] = page[24..40].try_into().unwrap();
    let hex: String = name.iter().map(|b| format!("{b:02X}")).collect();
    let end = name.iter().position(|&b| b == 0).unwrap_or(16);
    if path != format!("{LINKS}{stamp:08X}-{kit:08X}-{pat:02X}-{hex}.sbl")
        || !(1..=128).contains(&slot)
        || pat >= 128
        || kit & 255 != pat + 1
        || stamp == 0
        || stamp == u32::MAX
        || high == 0
        || word(page, 20) == 0
        || end == 0
        || name[end..].iter().any(|&b| b != 0)
        || page[40..64].iter().any(|&b| b != 0)
    {
        return Err("inconsistent map name, owner, revision or counters");
    }
    let cleared = out.cleared.contains(&(slot, stamp));
    let current = !cleared && out.projects.get(&slot) == Some(&(stamp, name));
    let kind = if recovery {
        out.recovery += 1;
        "recovery"
    } else {
        out.maps += 1;
        if current {
            "saved"
        } else {
            out.old += 1;
            if cleared { "cleared" } else { "historical" }
        }
    };
    let location = format!(
        "{kind} #{slot:03} {:?} {stamp:08X} {}",
        String::from_utf8_lossy(&name[..end]),
        pattern(pat)
    );
    // The high water mark can also be a reserved ID whose link has not
    // committed. It never proves that a track is using the recording.
    let mut prefix: String = name[..end.min(12)]
        .iter()
        .copied()
        .filter(|&b| b.is_ascii_alphanumeric() || b == b'_')
        .map(|b| char::from(b.to_ascii_uppercase()))
        .collect();
    if prefix.is_empty() {
        prefix.push('P');
    }
    for origin in 1..=4 {
        let key = format!(
            "Sketchbook/{prefix}-{}-BUF{origin}-{high:08X}",
            pattern(pat)
        );
        if let Some(take) = out.takes.get_mut(&key) {
            take.possible_retry = true;
        }
    }
    // The same local ID can name distinct audio in different maps.
    let mut local = BTreeMap::new();
    for (i, data) in page[64..].chunks_exact(28).enumerate() {
        if data == [0; 28] {
            continue;
        }
        let at = format!("{location} T{}", i + 1);
        let Some((file, frames, hash)) = row(data) else {
            out.issue(format!("{at} malformed reference"));
            continue;
        };
        let id = word(data, 0);
        let previous = local.insert(id, data);
        if id > high || previous.is_some_and(|old| old != data) {
            out.issue(format!("{at} conflicting ID or invalid reservation"));
            if let Some(take) = out.takes.get_mut(&file) {
                take.uncertain = true;
            }
            if let Some((key, _, _)) = previous.and_then(row)
                && let Some(take) = out.takes.get_mut(&key)
            {
                take.uncertain = true;
            }
        }
        if !recovery {
            out.rows += 1;
        }
        let Some(take) = out.takes.get_mut(&file) else {
            out.issue(format!("{at} missing {file}"));
            continue;
        };
        if take.frames != frames || take.hash != hash || take.id != id {
            take.uncertain = true;
            out.issue(format!("{at} reference disagrees with {file}"));
        } else if !recovery && current {
            take.current.insert(at);
        } else {
            take.other.insert(at);
        }
    }
    Ok(())
}
