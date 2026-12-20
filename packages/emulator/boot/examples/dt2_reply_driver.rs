//! Call linked DT2 OS 1.17 reply drivers with controlled DSPI status and DMA-staged bytes.
//! cargo run --release -p elektron-native-boot --example dt2_reply_driver -- CONTROL.syx TRIAL.syx [RECORDER_FIXED.syx [TRANSPORT.syx [CORE_ONLY.syx]]]
//! Each SYX must have its matching .plan.json. This models neither DMA timing nor a DSP boot.
use coldfire::{Bus, BusError, Cpu};
use periph::{dspi, edma};
use serde_json::{Value, json};
use sha2::{Digest, Sha256};
use std::{env, fs, path::Path};

// Stock DT2 OS 1.17 normal frame call and receive staging. See finding 85.
const DRIVER: u32 = 0x400c_d420;
const WIRE: u32 = 0x4294_8b08;
const STOCK_MEMCPY: u32 = 0x4013_6388;
const STAGE: u32 = 0x8000_1000;
const REPLY: u32 = 0x8000_488c;
const TX: u32 = 0x8000_5348;
const STOCK: usize = dspi::FRAME_BYTES;
const EXTENDED: usize = 0xbc0;
const STACK: u32 = 0x47fe_0000;
const RETURN: u32 = 0x47fd_f000;
const DIAG_OUT: u32 = 0x47fd_e000;
const RECORDER_OFFSET: usize = 2888;

struct Fixture {
    regions: Vec<(u32, Vec<u8>)>,
    // Writes to the actual channel-enable register are the observation of a new transfer.
    armed: Vec<u8>,
    diag: u32,
    readback: Option<u32>,
    diagnostic_snapshot: Option<u32>,
    // The stock staging memcpy destination and length, captured before any later DMA setup.
    staged_copies: Vec<(u32, u32)>,
    // Test DMA replacement at the earliest possible point after firmware rearms RX.
    replace_rx_on_arm: bool,
    recorder_offset: usize,
    tail_bytes_read: usize,
    core_bytes_read: usize,
    sha: String,
}

impl Fixture {
    fn load(image: &Path, driver: Driver) -> Self {
        let bytes = fs::read(image).unwrap();
        let sha = format!("{:x}", Sha256::digest(&bytes));
        let plan: Value =
            serde_json::from_slice(&fs::read(image.with_extension("plan.json")).unwrap()).unwrap();
        assert_eq!(
            plan["base"]["syx_sha256"],
            "26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5"
        );
        assert_eq!(plan["output"]["syx_sha256"], sha);
        let symbol = |name: &str| {
            let suffix = format!(":{name}");
            let mut matches = plan["symbols"]
                .as_object()
                .unwrap()
                .iter()
                .filter(|(key, _)| key.ends_with(&suffix));
            let address = matches
                .next()
                .map(|(_, value)| value.as_u64().unwrap() as u32);
            assert!(matches.next().is_none(), "ambiguous symbol {name}");
            address
        };
        let main = dt2_firmware_loader::parse(&bytes)
            .unwrap()
            .sections
            .into_iter()
            .find(|s| s.id == 3)
            .unwrap();
        let mut f = Self {
            regions: vec![
                (0x4000_0000, vec![0; 0x0800_0000]),
                (0x8000_0000, vec![0; 0x10000]),
                (edma::EDMA_BASE, vec![0; 0x2000]),
                (dspi::DSPI2_BASE, vec![0; 0x80]),
            ],
            armed: Vec::new(),
            diag: symbol("dl_diag").expect("missing CPU diagnostic reader"),
            readback: symbol("live_readback"),
            diagnostic_snapshot: symbol("dl_reply_extension"),
            staged_copies: Vec::new(),
            replace_rx_on_arm: false,
            recorder_offset: driver.recorder_offset(),
            tail_bytes_read: 0,
            core_bytes_read: 0,
            sha,
        };
        for (at, code, _) in
            patchkit::verify::read_segments(&main.bytes, u64::from(main.destination)).unwrap()
        {
            f.slot(at as u32, code.len(), true)
                .unwrap()
                .copy_from_slice(&code);
        }
        f.slot(main.destination, main.bytes.len(), true)
            .unwrap()
            .copy_from_slice(&main.bytes);
        f
    }

    fn slot(&mut self, addr: u32, len: usize, write: bool) -> Result<&mut [u8], BusError> {
        self.regions
            .iter_mut()
            .find_map(|(base, data)| {
                let at = addr.checked_sub(*base)? as usize;
                data.get_mut(at..at + len)
            })
            .ok_or(BusError { addr, write })
    }

    fn count_tail_read(&mut self, addr: u32, bytes: usize) {
        if (STAGE + self.recorder_offset as u32..STAGE + EXTENDED as u32).contains(&addr) {
            self.tail_bytes_read += bytes;
        } else if (STAGE + STOCK as u32..STAGE + self.recorder_offset as u32).contains(&addr) {
            self.core_bytes_read += bytes;
        }
    }

    fn call(&mut self, pc: u32, args: &[u32]) -> (u32, u64) {
        self.staged_copies.clear();
        self.tail_bytes_read = 0;
        self.core_bytes_read = 0;
        let mut cpu = Cpu::new();
        cpu.sr = 0x2700;
        cpu.pc = pc;
        cpu.a[7] = STACK;
        self.write32(STACK, RETURN).unwrap();
        for (i, &v) in args.iter().enumerate() {
            self.write32(STACK + 4 + i as u32 * 4, v).unwrap();
        }
        while cpu.pc != RETURN {
            assert!(cpu.icount < 150_000, "timeout at {:#x}", cpu.pc);
            if cpu.pc == STOCK_MEMCPY && self.read32(cpu.a[7] + 8).unwrap() == STAGE {
                let dest = self.read32(cpu.a[7] + 4).unwrap();
                let len = self.read32(cpu.a[7] + 12).unwrap();
                self.staged_copies.push((dest, len));
            }
            cpu.step(self)
                .unwrap_or_else(|e| panic!("call at {pc:#x} failed at {:#x}: {e:?}", cpu.pc));
        }
        assert_eq!(cpu.a[7], STACK + 4);
        (cpu.d[0], cpu.icount)
    }

    fn published(&mut self) -> Option<u32> {
        let (count, _) = self.call(self.diag, &[DIAG_OUT, 2]);
        match count as i32 {
            2 => Some(self.read32(DIAG_OUT + 4).unwrap()),
            -2 => None, // no valid diagnostic magic
            n => panic!("unexpected dl_diag status {n}"),
        }
    }
}

impl Bus for Fixture {
    fn read8(&mut self, a: u32) -> Result<u8, BusError> {
        self.count_tail_read(a, 1);
        Ok(self.slot(a, 1, false)?[0])
    }
    fn read16(&mut self, a: u32) -> Result<u16, BusError> {
        self.count_tail_read(a, 2);
        Ok(u16::from_be_bytes(
            self.slot(a, 2, false)?.try_into().unwrap(),
        ))
    }
    fn read32(&mut self, a: u32) -> Result<u32, BusError> {
        self.count_tail_read(a, 4);
        Ok(u32::from_be_bytes(
            self.slot(a, 4, false)?.try_into().unwrap(),
        ))
    }
    fn write8(&mut self, a: u32, v: u8) -> Result<(), BusError> {
        if a == edma::SERQ {
            self.armed.push(v);
            if v == 28 && self.replace_rx_on_arm {
                self.slot(STAGE, EXTENDED, true)?.fill(0x33);
            }
        }
        self.slot(a, 1, true)?[0] = v;
        Ok(())
    }
    fn write16(&mut self, a: u32, v: u16) -> Result<(), BusError> {
        self.slot(a, 2, true)?.copy_from_slice(&v.to_be_bytes());
        Ok(())
    }
    fn write32(&mut self, a: u32, v: u32) -> Result<(), BusError> {
        self.slot(a, 4, true)?.copy_from_slice(&v.to_be_bytes());
        Ok(())
    }
}

fn frame(driver: Driver, heartbeat: u32, seed: u8) -> Vec<u8> {
    let mut data: Vec<_> = (0..EXTENDED).map(|i| seed.wrapping_add(i as u8)).collect();
    let header = driver.header_offset();
    for (at, word) in [(header, 0x0020_d1a6), (header + 4, heartbeat)] {
        data[at..at + 4].copy_from_slice(&word.rotate_left(16).to_be_bytes()); // low halfword arrives first
    }
    data
}

#[derive(Clone, Copy, PartialEq)]
enum Driver {
    Stock,
    Trial,
    Fixed,
    Transport,
}
impl Driver {
    fn guarded(self) -> bool {
        matches!(self, Self::Fixed | Self::Transport)
    }
    fn header_offset(self) -> usize {
        if self == Self::Transport { STOCK } else { 0xb4 }
    }
    fn recorder_offset(self) -> usize {
        if self == Self::Transport {
            RECORDER_OFFSET
        } else {
            STOCK
        }
    }
    fn payload(self) -> usize {
        EXTENDED - self.recorder_offset() - 36
    }
}

fn decode_wire_beat(data: &[u8], offset: usize) -> Option<u32> {
    (data[offset..offset + 4] == [0xd1, 0xa6, 0, 0x20]).then(|| {
        u32::from_be_bytes(data[offset + 4..offset + 8].try_into().unwrap()).rotate_left(16)
    })
}

fn run(image: &Path, driver: Driver, check_active: bool) -> Value {
    let mut f = Fixture::load(image, driver);
    f.write32(REPLY - 4, 0x6472_ba83).unwrap();
    f.write32(REPLY + STOCK as u32, 0x8dda_12ac).unwrap();
    let old = frame(driver, 0x0000_ffff, 0x53);
    let fresh = frame(driver, 0x0001_0000, 0xa1);
    let mut mixed = old.clone();
    // If the DMA has shifted through only the low heartbeat halfword, the two halves disagree.
    let header = driver.header_offset();
    let cut = header + 6;
    mixed[..cut].copy_from_slice(&fresh[..cut]);
    let mut rows = Vec::new();
    let mut expected_diag = [0u8; RECORDER_OFFSET - STOCK];
    let mut cycle = |label: &str,
                     configured: Option<u32>,
                     idle: bool,
                     staged: &[u8],
                     tx_length: u32| {
        let is_normal = tx_length == 0x802;
        if let Some(size) = configured {
            f.write32(WIRE, size).unwrap();
            f.slot(REPLY, STOCK, true).unwrap().fill(0x6a);
        }
        let before = f.read32(WIRE).unwrap();
        f.slot(STAGE, EXTENDED, true)
            .unwrap()
            .copy_from_slice(staged);
        f.write32(dspi::DSPI2_SR, if idle { dspi::SR_LINK_IDLE } else { 0 })
            .unwrap();
        f.armed.clear();
        let previous = f.slot(REPLY, STOCK, false).unwrap().to_vec();
        let extend = match driver {
            Driver::Stock => false,
            Driver::Trial => is_normal,
            Driver::Fixed | Driver::Transport => is_normal && idle && before == STOCK as u32,
        };
        let expected_wire = if extend { EXTENDED as u32 } else { before };
        let expected_copy = if expected_wire == 0 {
            &previous[..]
        } else {
            &staged[..STOCK]
        };
        let pre_guard = f.read32(REPLY - 4).unwrap();
        let post_guard = f.read32(REPLY + STOCK as u32).unwrap();
        let (returned, insns) = f.call(DRIVER, &[tx_length, TX, STOCK as u32, REPLY]);
        // The OS 1.17 driver returns the incoming RX pointer on the zero-size
        // exit; the other exits leave the DSPI status or RX channel in D0.
        let expected_return = if expected_wire == 0 {
            REPLY
        } else if idle {
            28
        } else {
            0
        };
        assert_eq!(returned, expected_return, "{label} stock return register");
        assert_eq!(
            f.read32(WIRE).unwrap(),
            expected_wire,
            "{label} configured length"
        );
        assert_eq!(
            f.slot(REPLY, STOCK, false).unwrap(),
            expected_copy,
            "{label} reply bytes"
        );
        assert_eq!(f.read32(REPLY - 4).unwrap(), pre_guard);
        assert_eq!(f.read32(REPLY + STOCK as u32).unwrap(), post_guard);
        let must_arm = idle && expected_wire != 0;
        assert_eq!(
            f.armed.as_slice(),
            if must_arm { &[29u8, 28][..] } else { &[] },
            "{label} DMA"
        );
        if must_arm {
            for chan in [28, 29] {
                let count = f
                    .read16(edma::TCD_BASE + 32 * chan + edma::CITER as u32)
                    .unwrap();
                assert_eq!(u32::from(count) * 2, expected_wire);
            }
        }
        if driver.guarded() {
            assert_eq!(f.tail_bytes_read, 0, "{label} used the idle readback tail");
            if expected_wire == 0 {
                assert!(
                    f.staged_copies.is_empty(),
                    "{label} copied a disabled frame"
                );
            } else {
                assert_eq!(
                    f.staged_copies,
                    [(REPLY, STOCK as u32)],
                    "{label} idle staging copy"
                );
            }
        }
        let completed_extension = is_normal && idle && before == EXTENDED as u32;
        let expected_hb = if driver == Driver::Transport {
            let expected_core_reads = if completed_extension {
                RECORDER_OFFSET - STOCK
            } else {
                0
            };
            assert_eq!(
                f.core_bytes_read, expected_core_reads,
                "{label} private diagnostics/ACK snapshot"
            );
            if completed_extension {
                expected_diag.copy_from_slice(&staged[STOCK..RECORDER_OFFSET]);
            }
            let snapshot = f.diagnostic_snapshot.expect("missing private snapshot");
            assert_eq!(
                f.slot(snapshot, expected_diag.len(), false).unwrap(),
                expected_diag,
                "{label} diagnostics and ACK"
            );
            decode_wire_beat(&expected_diag, 0)
        } else {
            decode_wire_beat(expected_copy, header)
        };
        let heartbeat = f.published();
        assert_eq!(heartbeat, expected_hb, "{label} diagnostic heartbeat");
        rows.push(json!({"case":label,"wire_before":before,"wire_after":expected_wire,"end_of_queue":idle,
                         "dma_armed":must_arm, "published_heartbeat":heartbeat, "cf_instructions":insns}));
    };
    cycle("other-tx-length-disabled", Some(0), true, &old, 0x800);
    cycle("normal-disabled-busy", Some(0), false, &old, 0x802);
    cycle("normal-disabled-ready", Some(0), true, &old, 0x802);
    if driver.guarded() {
        cycle(
            "stock-size-before-first-ready",
            Some(STOCK as u32),
            false,
            &old,
            0x802,
        );
        cycle("other-configured-size", Some(0x800), true, &old, 0x802);
    }
    cycle("enabled-ready", Some(STOCK as u32), true, &old, 0x802);
    if driver == Driver::Transport {
        cycle("completed-old", None, true, &old, 0x802);
    }
    cycle("busy-old-1", None, false, &old, 0x802);
    cycle("busy-old-2", None, false, &old, 0x802);
    cycle("busy-partial-heartbeat", None, false, &mixed, 0x802);
    cycle("completed-fresh", None, true, &fresh, 0x802);
    let mut result = json!({"syx_sha256":f.sha,"cases":rows});
    if driver == Driver::Transport {
        assert_eq!(f.readback.is_some(), check_active, "wrong test image");
        result["private_diag_and_ack_bytes_verified"] = json!(RECORDER_OFFSET - STOCK);
    }
    if driver.guarded() {
        test_other_calls(&mut f);
    }
    if check_active {
        result["readback"] = test_readback(&mut f, driver);
    }
    result
}

// Only the real normal caller may enlarge the configured exchange. Other callers
// retain their requested copy size, destination and both surrounding bytes.
fn test_other_calls(f: &mut Fixture) {
    let staged = frame(Driver::Stock, 13, 0x3e);
    for (tx_length, count, dst) in [
        (0x800u32, STOCK, REPLY),
        (0x802, STOCK - 4, REPLY),
        (0x802, STOCK, 0x47fd_a000),
    ] {
        f.write32(WIRE, STOCK as u32).unwrap();
        f.write32(dspi::DSPI2_SR, 0).unwrap();
        f.slot(STAGE, EXTENDED, true)
            .unwrap()
            .copy_from_slice(&staged);
        f.slot(dst - 1, count + 2, true).unwrap().fill(0x84);
        f.call(DRIVER, &[tx_length, TX, count as u32, dst]);
        assert_eq!(f.staged_copies, [(dst, count as u32)]);
        assert_eq!(f.read32(WIRE).unwrap(), STOCK as u32);
        assert_eq!(f.slot(dst, count, false).unwrap(), &staged[..count]);
        assert_eq!(f.read8(dst - 1).unwrap(), 0x84);
        assert_eq!(f.read8(dst + count as u32).unwrap(), 0x84);
    }
}

// The CPU consumer is exercised from the post-request state in readback.h.
// All exchange, hashing, payload assembly and close handling run from the image.
const RB_PENDING: u32 = 1;
const RB_READY: u32 = 2;
const RB_FAILED: u32 = 3;
const RB_CLOSING: u32 = 4;
const RB_CLOSED: u32 = 5;
const RB_SERIAL: u32 = 41;
const RB_EPOCH: u32 = 17;
const RB_TOKEN: u32 = 0x7ffb_0003;
const RB_POSITION: u32 = 640;
const RB_DEST: u32 = 0x47fd_8000;

fn readback_frame(
    driver: Driver,
    serial: u32,
    position: u32,
    offset: u32,
    status: u32,
    pcm: &[u8],
) -> Vec<u8> {
    assert!(pcm.len() <= driver.payload());
    let mut data = frame(driver, serial, 0x41);
    let tail = &mut data[driver.recorder_offset()..];
    let words = [
        0x534b_5231,
        serial,
        RB_EPOCH,
        RB_TOKEN,
        position,
        offset,
        pcm.len() as u32,
        status,
    ];
    for (word, bytes) in words.iter().zip(tail.chunks_exact_mut(4)) {
        bytes.copy_from_slice(&word.to_be_bytes());
    }
    let hash = tail[..32]
        .iter()
        .chain(pcm)
        .fold(2166136261u32, |hash, &b| {
            (hash ^ u32::from(b)).wrapping_mul(16777619)
        });
    tail[32..36].copy_from_slice(&hash.to_be_bytes());
    tail[36..36 + pcm.len()].copy_from_slice(pcm);
    data
}

fn active_exchange(f: &mut Fixture, staged: &[u8], wire: usize, ready: bool) {
    f.slot(STAGE, EXTENDED, true)
        .unwrap()
        .copy_from_slice(staged);
    f.write32(dspi::DSPI2_SR, if ready { dspi::SR_LINK_IDLE } else { 0 })
        .unwrap();
    f.write32(WIRE, wire as u32).unwrap();
    f.slot(REPLY, STOCK, true).unwrap().fill(0x6a);
    f.write32(REPLY - 4, 0xabcdef01).unwrap();
    f.write32(REPLY + STOCK as u32, 0x12345678).unwrap();
    f.armed.clear();
    f.call(DRIVER, &[0x802, TX, STOCK as u32, REPLY]);
    if ready && wire != 0 {
        assert_eq!(f.armed, [29, 28]);
        assert!(
            f.slot(STAGE, EXTENDED, false)
                .unwrap()
                .iter()
                .all(|v| *v == 0x33)
        );
    } else {
        assert!(f.armed.is_empty());
    }
    if wire != 0 {
        assert_eq!(f.slot(REPLY, STOCK, false).unwrap(), &staged[..STOCK]);
    } else {
        assert_eq!(f.read32(WIRE).unwrap(), 0);
        assert!(f.armed.is_empty());
        assert!(
            f.slot(REPLY, STOCK, false)
                .unwrap()
                .iter()
                .all(|b| *b == 0x6a)
        );
    }
    assert_eq!(f.read32(REPLY - 4).unwrap(), 0xabcdef01);
    assert_eq!(f.read32(REPLY + STOCK as u32).unwrap(), 0x12345678);
}

fn test_readback(f: &mut Fixture, driver: Driver) -> Value {
    f.replace_rx_on_arm = true;
    let payload = driver.payload();
    let n = payload + 13;
    let pcm: Vec<_> = (0..n).map(|i| (i * 37 + i / 3) as u8).collect();
    let request = f.readback.expect("missing recorder request");
    // phase, received, age, serial, epoch, token, position, count, destination,
    // take pointer (unused by this callback), export owner.
    for (i, word) in [
        RB_PENDING,
        0,
        0,
        RB_SERIAL,
        RB_EPOCH,
        RB_TOKEN,
        RB_POSITION,
        n as u32,
        RB_DEST,
        0,
        1,
    ]
    .into_iter()
    .enumerate()
    {
        f.write32(request + 4 * i as u32, word).unwrap();
    }
    f.slot(RB_DEST - 1, n + 2, true).unwrap().fill(0x99);
    let first = readback_frame(driver, RB_SERIAL, RB_POSITION, 0, 0, &pcm[..payload]);
    if driver.guarded() {
        // Stage a valid tail even in an invalid transport state. Its bytes
        // must not count as data, including when negotiating the first large frame.
        for (wire, ready, next_wire) in [
            (0, true, 0),
            (0x800, true, 0x800),
            (STOCK, false, STOCK),
            (STOCK, true, EXTENDED),
            (EXTENDED, false, EXTENDED),
        ] {
            active_exchange(f, &first, wire, ready);
            assert_eq!(f.tail_bytes_read, 0, "read an unavailable tail");
            assert_eq!(f.read32(WIRE).unwrap(), next_wire as u32);
            assert_eq!(f.read32(request).unwrap(), RB_PENDING);
            assert_eq!(f.read32(request + 4).unwrap(), 0);
            assert!(
                f.slot(RB_DEST, n, false)
                    .unwrap()
                    .iter()
                    .all(|b| *b == 0x99)
            );
        }
    }
    let stale = readback_frame(driver, RB_SERIAL - 1, RB_POSITION, 0, 0, &pcm[..payload]);
    active_exchange(f, &stale, EXTENDED, true);
    assert_eq!(f.read32(request + 4).unwrap(), 0);
    assert!(
        f.slot(RB_DEST, n, false)
            .unwrap()
            .iter()
            .all(|b| *b == 0x99)
    );
    active_exchange(f, &first, EXTENDED, true);
    let active_tail_bytes = f.tail_bytes_read;
    assert_eq!(active_tail_bytes, EXTENDED - driver.recorder_offset());
    assert_eq!(f.read32(request + 4).unwrap(), payload as u32);
    // A duplicate with contradictory bytes must leave the first payload intact.
    let duplicate = readback_frame(driver, RB_SERIAL, RB_POSITION, 0, 0, &vec![0x5e; payload]);
    active_exchange(f, &duplicate, EXTENDED, true);
    assert_eq!(f.read32(request + 4).unwrap(), payload as u32);
    assert_eq!(f.read32(request).unwrap(), RB_PENDING);
    let last = readback_frame(
        driver,
        RB_SERIAL,
        RB_POSITION,
        payload as u32,
        0,
        &pcm[payload..],
    );
    active_exchange(f, &last, EXTENDED, true);
    assert_eq!(f.read32(request).unwrap(), RB_READY);
    assert_eq!(f.read32(request + 4).unwrap(), n as u32);
    assert_eq!(f.slot(RB_DEST, n, false).unwrap(), &pcm);
    assert_eq!(f.read8(RB_DEST - 1).unwrap(), 0x99);
    assert_eq!(f.read8(RB_DEST + n as u32).unwrap(), 0x99);

    if driver.guarded() {
        f.write32(request, RB_PENDING).unwrap();
        f.write32(request + 4, 0).unwrap();
        f.write32(request + 8, 511).unwrap();
        active_exchange(f, &first, EXTENDED, false);
        assert_eq!(f.read32(request).unwrap(), RB_FAILED, "busy timeout");
        assert_eq!(f.tail_bytes_read, 0);
        f.write32(request + 8, 0).unwrap();
    }

    if driver == Driver::Transport {
        let mut too_large = first.clone();
        let off = driver.recorder_offset() + 24;
        too_large[off..off + 4].copy_from_slice(&((payload + 1) as u32).to_be_bytes());
        let gap = readback_frame(driver, RB_SERIAL, RB_POSITION, 1, 0, &pcm[..13]);
        for malformed in [too_large, gap] {
            f.write32(request, RB_PENDING).unwrap();
            f.write32(request + 4, 0).unwrap();
            f.slot(RB_DEST, n, true).unwrap().fill(0x6a);
            active_exchange(f, &malformed, EXTENDED, true);
            assert_eq!(f.read32(request).unwrap(), RB_FAILED);
            assert_eq!(f.read32(request + 4).unwrap(), 0);
            assert!(
                f.slot(RB_DEST, n, false)
                    .unwrap()
                    .iter()
                    .all(|b| *b == 0x6a)
            );
        }
    }
    let mut corrupt = first;
    corrupt[driver.recorder_offset() + 32] ^= 1;
    f.write32(request, RB_PENDING).unwrap();
    f.write32(request + 4, 0).unwrap();
    f.slot(RB_DEST, n, true).unwrap().fill(0x6a);
    active_exchange(f, &corrupt, EXTENDED, true);
    assert_eq!(f.read32(request).unwrap(), RB_FAILED);
    assert_eq!(f.read32(request + 4).unwrap(), 0);
    assert!(
        f.slot(RB_DEST, n, false)
            .unwrap()
            .iter()
            .all(|b| *b == 0x6a)
    );

    f.write32(request, RB_CLOSING).unwrap();
    // Preview owner in this close case (the export owner was used for data).
    f.write32(request + 40, 2).unwrap();
    active_exchange(
        f,
        &readback_frame(driver, RB_SERIAL, 0, 0, 2, &[]),
        EXTENDED,
        true,
    );
    assert_eq!(f.read32(request).unwrap(), RB_CLOSED);
    if driver.guarded() {
        for phase in [0, RB_READY, RB_FAILED, RB_CLOSED] {
            f.write32(request, phase).unwrap();
            active_exchange(f, &last, EXTENDED, true);
            assert_eq!(
                f.tail_bytes_read, 0,
                "inactive phase {phase} read extension"
            );
            assert_eq!(f.read32(request).unwrap(), phase);
        }
    }
    let mut report = json!({"assembled_pcm_bytes":n, "maximum_payload":payload,
        "active_staging_tail_bytes_read":active_tail_bytes,
        "staging_replaced_on_rx_arm":true, "stale_and_duplicate_ignored":true,
        "bad_hash_rejected":true, "close_acknowledged":true});
    if driver == Driver::Transport {
        report["oversized_payload_and_offset_gap_rejected"] = json!(true);
    }
    if driver.guarded() {
        report["unavailable_tails_ignored"] = json!([
            "disabled",
            "unrecognized-size",
            "busy-short",
            "first-extended",
            "busy-extended"
        ]);
        report["inactive_phase_tail_bytes_read"] = json!(0);
        report["busy_timeout_observed"] = json!(true);
    }
    report
}

fn main() {
    let args: Vec<_> = env::args_os().skip(1).collect();
    assert!(
        (2..=5).contains(&args.len()),
        "supply stock-exchange.syx and trial.syx, optionally followed by recorder-fixed.syx, transport.syx, and core-only.syx"
    );
    let mut result = json!({"stock_exchange":run(Path::new(&args[0]),Driver::Stock, false),
                      "sketchbook_exchange":run(Path::new(&args[1]),Driver::Trial, args.len() >= 3)});
    if let Some(fixed) = args.get(2) {
        result["fixed_exchange"] = run(Path::new(fixed), Driver::Fixed, true);
    }
    if let Some(transport) = args.get(3) {
        result["transport_exchange"] = run(Path::new(transport), Driver::Transport, true);
    }
    if let Some(core_only) = args.get(4) {
        result["core_only_exchange"] = run(Path::new(core_only), Driver::Transport, false);
    }
    println!("{}", serde_json::to_string_pretty(&result).unwrap());
}
