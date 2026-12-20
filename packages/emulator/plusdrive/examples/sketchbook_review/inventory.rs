use emmc_card::RandomAccessRead;
use plusdrive_format::Fs;
use std::collections::{BTreeMap, BTreeSet};
use std::fmt::Write;

const MAX_FRAMES: u32 = 1_440_000;
const OVERHEAD: u32 = (dksample::NATIVE_HEADER_SIZE + dksample::NATIVE_TRAILER_SIZE) as u32;

pub(super) fn word(data: &[u8], offset: usize) -> u32 {
    u32::from_be_bytes(data[offset..offset + 4].try_into().unwrap())
}

pub(super) fn pattern(index: u32) -> String {
    format!(
        "{}{:02}",
        char::from(b'A' + (index / 16) as u8),
        index % 16 + 1
    )
}

pub(super) fn prefix(name: &[u8]) -> bool {
    (1..=12).contains(&name.len())
        && name
            .iter()
            .all(|b| b.is_ascii_uppercase() || b.is_ascii_digit() || *b == b'_')
}

pub(super) fn valid_frames(frames: u32) -> bool {
    (141..=MAX_FRAMES).contains(&frames)
}

fn managed_id(path: &str) -> Option<u32> {
    let mut parts = path.strip_prefix("Sketchbook/")?.split('-');
    let name = parts.next()?;
    let pat = parts.next()?.as_bytes();
    let buf = parts.next()?;
    let tag = parts.next()?;
    let id = u32::from_str_radix(tag, 16).ok()?;
    (prefix(name.as_bytes())
        && pat.len() == 3
        && (b'A'..=b'H').contains(&pat[0])
        && matches!(&pat[1..], [b'0', b'1'..=b'9'] | [b'1', b'0'..=b'6'])
        && matches!(buf.as_bytes(), [b'B', b'U', b'F', b'1'..=b'4'])
        && id != 0
        && tag == format!("{id:08X}")
        && parts.next().is_none())
    .then_some(id)
}

#[derive(Default)]
pub(super) struct Take {
    pub(super) id: u32,
    pub(super) record: u32,
    pub(super) hash: u32,
    pub(super) size: u32,
    pub(super) frames: u32,
    pub(super) current: BTreeSet<String>,
    pub(super) other: BTreeSet<String>,
    pub(super) native: BTreeSet<String>,
    pub(super) pending: bool,
    pub(super) possible_retry: bool,
    pub(super) uncertain: bool,
}

impl Take {
    fn status(&self, incomplete: bool) -> &'static str {
        if self.pending || self.uncertain {
            "HOLD"
        } else if !self.current.is_empty() {
            "LINKED"
        } else if !self.other.is_empty() || !self.native.is_empty() {
            "KEEP"
        } else if incomplete || self.possible_retry {
            "HOLD"
        } else {
            "REVIEW"
        }
    }
}

#[derive(Default)]
pub(super) struct Review {
    pub(super) takes: BTreeMap<String, Take>,
    pub(super) projects: BTreeMap<u32, (u32, [u8; 16])>,
    pub(super) reset_names: BTreeSet<(u32, u32)>,
    pub(super) cleared: BTreeSet<(u32, u32)>,
    pub(super) issues: BTreeSet<String>,
    pub(super) maps: usize,
    pub(super) rows: usize,
    pub(super) old: usize,
    pub(super) recovery: usize,
    pub(super) native_keys: usize,
    pub(super) inspected: u32,
    pub(super) directory: Option<String>,
}

impl Review {
    pub(super) fn issue(&mut self, text: impl Into<String>) {
        self.issues.insert(text.into());
    }

    pub(super) fn audio(&mut self, img: &dyn RandomAccessRead) {
        let fs = match Fs::open(img) {
            Ok(fs) => fs,
            Err(e) => return self.issue(e.to_string()),
        };
        let walk = fs.walk();
        self.issues.extend(walk.issues);
        if walk.ram_entries.iter().any(|p| {
            p.split(|&b| b == b'/')
                .next()
                .is_some_and(|part| part.eq_ignore_ascii_case(b"Sketchbook"))
        }) {
            self.issue("unreadable RAM entry in Sketchbook");
        }
        for node in walk.nodes {
            let path = String::from_utf8_lossy(&node.path);
            if !path
                .split('/')
                .next()
                .is_some_and(|p| p.eq_ignore_ascii_case("Sketchbook"))
            {
                continue;
            }
            let rec = node.record;
            if rec.is_dir() && path == "Sketchbook" {
                // The native mkdir links "." and "..". Keep all walk warnings
                // and report the directory's actual first two entries as well.
                let mut issues = Vec::new();
                if let Ok(data) = fs.read_content(&rec, &mut issues)
                    && data.len() >= 24
                    && data[4..9] == [0, 12, 1, 1, b'.']
                    && data[16..22] == [0, 12, 2, 1, b'.', b'.']
                {
                    let (dot, up) = (word(&data, 0), word(&data, 12));
                    self.directory = Some(format!(
                        "Sketchbook directory #{} | inode +8 = {}, . = {dot}, .. = {up}",
                        rec.id, rec.parent
                    ));
                    if dot != rec.id || up != plusdrive_format::ROOT_ID {
                        self.issue("Sketchbook directory links disagree with the root");
                    }
                } else {
                    self.issue("cannot verify Sketchbook directory links");
                }
                self.issues.extend(issues);
                continue;
            }
            let Some(id) = managed_id(&path) else {
                self.issue(format!("unrecognized path, keep {path:?}"));
                continue;
            };
            if self.takes.contains_key(&*path) {
                self.issue(format!("duplicate audio path {path}"));
                continue;
            }
            let mut take = Take {
                id,
                record: rec.id,
                size: rec.size,
                hash: rec.hash,
                ..Default::default()
            };
            let mut issues = Vec::new();
            let valid = !rec.is_dir()
                && (141 * 2 + OVERHEAD..=MAX_FRAMES * 4 + OVERHEAD).contains(&rec.size)
                && match fs.read_content(&rec, &mut issues) {
                    Ok(bytes) if bytes.len() == rec.size as usize => {
                        take.frames = audio_frames(&bytes, rec.hash).unwrap_or(0);
                        take.frames != 0
                    }
                    Ok(_) => false,
                    Err(e) => {
                        issues.push(e);
                        false
                    }
                };
            if !valid || !issues.is_empty() {
                take.uncertain = true;
                self.issue(format!("{path} failed native sample verification"));
            }
            self.issues.extend(issues);
            self.takes.insert(path.into_owned(), take);
        }
    }

    pub(super) fn pending(&mut self, files: &[String]) {
        for file in files {
            if let Some(take) = self.takes.get_mut(file) {
                take.pending = true;
            } else {
                self.issue(format!("pending file absent or unreadable {file:?}"));
            }
        }
    }

    pub(super) fn render(&self, folder: &str, all: bool) -> String {
        let mut out = String::new();
        let blocked = !self.issues.is_empty();
        let files = self.takes.values();
        let linked = files.clone().filter(|t| !t.current.is_empty()).count();
        let unmapped = files
            .clone()
            .filter(|t| t.current.is_empty() && t.other.is_empty())
            .count();
        let check = files
            .clone()
            .filter(|t| t.status(blocked) == "REVIEW")
            .count();
        writeln!(out, "Sketchbook saved-take review | {folder:?}").unwrap();
        writeln!(out, "Read only. No file is cleared for deletion. RAM-only BUFs, frozen audio and live retries cannot be inferred from a card.").unwrap();
        writeln!(out, "{} project slots checked, {} occupied. {} native sample keys checked across saved, working and boot records.", self.inspected, self.projects.len() + self.reset_names.len(), self.native_keys).unwrap();
        writeln!(out, "{} saved maps ({} historical or detached), {} occupied track rows, {} additional recovery maps.", self.maps, self.old, self.rows, self.recovery).unwrap();
        writeln!(out, "{} managed files, {linked} linked to current projects, {unmapped} without a known map, {check} for manual review.", self.takes.len()).unwrap();
        if let Some(dir) = &self.directory {
            writeln!(out, "{dir}").unwrap();
        }
        for (slot, stamp) in &self.cleared {
            writeln!(out, "CLEAR hold | slot #{slot:03} stamp {stamp:08X} | preserve maps for every prior name").unwrap();
        }
        if blocked {
            writeln!(
                out,
                "INCOMPLETE | retain all files. Some references could not be verified."
            )
            .unwrap();
            for issue in &self.issues {
                writeln!(out, "  ! {}", issue.escape_default()).unwrap();
            }
        }
        for (path, t) in &self.takes {
            let status = t.status(blocked);
            if !all && status == "LINKED" {
                continue;
            }
            writeln!(
                out,
                "{status}  ID {}  {path}  {} bytes  {:08x}",
                t.id, t.size, t.hash
            )
            .unwrap();
            for at in t.current.iter().chain(&t.other).chain(&t.native) {
                writeln!(out, "  {at}").unwrap();
            }
            if t.current.is_empty() && t.other.is_empty() {
                writeln!(out, "  No matching saved map found.").unwrap();
                if t.possible_retry {
                    writeln!(
                        out,
                        "  ID matches a map reservation. A save may still be pending."
                    )
                    .unwrap();
                }
            }
            if t.pending {
                writeln!(out, "  Pending save reported by operator. Keep for retry.").unwrap();
            }
        }
        if !all && linked != 0 {
            writeln!(
                out,
                "Use --all to include linked files and their track references."
            )
            .unwrap();
        }
        out
    }
}

pub(super) fn audio_frames(bytes: &[u8], hash: u32) -> Option<u32> {
    if bytes.len() < OVERHEAD as usize {
        return None;
    }
    let stride = match word(bytes, 0) {
        0 => 2,
        0x10000 => 4,
        _ => return None,
    };
    let pcm = word(bytes, 4);
    let frames = pcm / stride;
    (word(bytes, 8) == dksample::NATIVE_RATE
        && bytes[12..20] == [0; 8]
        && bytes[20] == 127
        && bytes[21..dksample::NATIVE_HEADER_SIZE]
            .iter()
            .all(|&b| b == 0)
        && bytes[bytes.len() - dksample::NATIVE_TRAILER_SIZE..]
            .iter()
            .all(|&b| b == 0)
        && pcm.is_multiple_of(stride)
        && valid_frames(frames)
        && bytes.len() == (pcm + OVERHEAD) as usize
        && (dksample::content_hash(bytes) | 1) == hash)
        .then_some(frames)
}
