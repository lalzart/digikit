//! Offline review of a Sketchbook emulator snapshot. The only destination is stdout.
mod inventory;
mod maps;
mod native;
#[cfg(test)]
mod tests;

use emmc_card::RandomAccessRead;
use inventory::Review;
use plusdrive_format::{OverlayImage, SECTOR, dt2_layout, export::FileImage, parse_overlay};
use std::{cell::Cell, env, fs, path::Path, process::ExitCode};

const USAGE: &str = "Usage: sketchbook_review SNAPSHOT_DIRECTORY [--all] [--pending Sketchbook/FILE]...\nRequires card.img and overlay.bin together. A read-only review, never permission to delete.";

// The emulator reader zero-fills short reads. Treat even one short base
// read as lost evidence, including when it would look like an empty slot.
struct Checked {
    image: FileImage,
    short: Cell<bool>,
}

impl RandomAccessRead for Checked {
    fn len(&self) -> u64 {
        self.image.len()
    }
    fn read_at(&self, offset: u64, out: &mut [u8]) -> usize {
        let n = self.image.read_at(offset, out);
        if n != out.len() {
            self.short.set(true);
        }
        n
    }
}

fn fingerprint(path: &Path) -> Result<(u64, std::time::SystemTime), String> {
    let meta = fs::symlink_metadata(path).map_err(|e| format!("{}: {e}", path.display()))?;
    if !meta.is_file() {
        return Err(format!("{} is not a regular snapshot file", path.display()));
    }
    Ok((meta.len(), meta.modified().map_err(|e| e.to_string())?))
}

fn scan(folder: &Path, pending: &[String]) -> Result<Review, String> {
    let layout = dt2_layout();
    let card = folder.join("card.img");
    let writes = folder.join("overlay.bin");
    let before = (fingerprint(&card)?, fingerprint(&writes)?);
    if before.0.0 != layout.total_sectors * SECTOR as u64 {
        return Err("incomplete image or wrong device capacity".into());
    }
    let base = Checked {
        image: FileImage::open(&card)?,
        short: Cell::new(false),
    };
    let sectors =
        parse_overlay(&fs::read(&writes).map_err(|e| e.to_string())?).map_err(|e| e.to_string())?;
    if sectors.iter().any(|s| s.sector >= layout.total_sectors) {
        return Err("overlay addresses a sector outside the image".into());
    }
    let image = OverlayImage::new(&base, &sectors);
    let mut report = Review::default();
    report.audio(&image);
    native::scan(&image, &layout, &mut report);
    maps::scan(&image, &layout, &mut report);
    report.pending(pending);
    if base.short.get() || before != (fingerprint(&card)?, fingerprint(&writes)?) {
        return Err("image changed during review or could not be read completely".into());
    }
    Ok(report)
}

fn run() -> Result<bool, String> {
    let mut args = env::args().skip(1);
    let folder = args.next().ok_or(USAGE)?;
    if folder == "--help" {
        println!("{USAGE}");
        return Ok(true);
    }
    let mut all = false;
    let mut pending = Vec::new();
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--all" => all = true,
            "--pending" => pending.push(args.next().ok_or(USAGE)?),
            _ => return Err(USAGE.to_string()),
        }
    }
    let report = scan(Path::new(&folder), &pending)?;
    print!("{}", report.render(&folder, all));
    Ok(report.issues.is_empty())
}

fn main() -> ExitCode {
    match run() {
        Ok(true) => ExitCode::SUCCESS,
        Ok(false) => ExitCode::from(2),
        Err(e) => {
            eprintln!("Review unavailable. Retain every file. {e}");
            ExitCode::FAILURE
        }
    }
}
