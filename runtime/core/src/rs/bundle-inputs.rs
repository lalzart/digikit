//! Host helper. Run against a matched, preflighted companion directory.
//! The output is a private build input, never part of the source tree.
#[path = "src/hash32.rs"]
mod hash32;
use std::{env, fs, path::PathBuf};

fn main() {
    let dir = PathBuf::from(env::args_os().nth(1).expect("companion directory"))
        .canonicalize()
        .unwrap();
    let system = dir.join("runtime.dksp");
    assert!((512..=u32::MAX as u64).contains(&fs::metadata(&system).unwrap().len()));
    println!("static SYSTEM: &[u8] = include_bytes!({system:?});");
    println!("static FILES: [File; 4] = [");
    for key in [
        "modules/capicola.dkm",
        "modules/sketchbook.dkm",
        "ports/dt2-1.17.dkport",
        "services/stretch-renderer.dks",
    ] {
        let source = dir.join(key.split('/').next_back().unwrap());
        let bytes = fs::read(&source).unwrap();
        assert!((1..=131072).contains(&bytes.len()) && key.len() < 64);
        let hash = unsafe { hash32::slot_of(bytes.as_ptr(), bytes.len() as u32) };
        println!("File {{ name: b{key:?}, data: include_bytes!({source:?}), hash: {hash:?} }},");
    }
    println!("];");
}
