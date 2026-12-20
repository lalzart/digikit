//! A consumer supplies the audio implementation. The image supplies only the
//! stock STRETCH endpoint and the DSP receiver for this bounded page protocol.
#![cfg_attr(not(test), no_std)]

use core::mem::MaybeUninit;
use core::ptr::{addr_of_mut, write_volatile};
use dkrt_svc_rt::dkrt_abi::core_api::CoreApi;
use dkrt_svc_rt::dkrt_abi::link::{LinkResult, Owner, Stream, Ticket};
use dkrt_svc_rt::dkrt_abi::provider::{ConsumerId, Payloads, Provider, Query, Status, Step};
use dkrt_svc_rt::dkrt_abi::sha256::Sha;
use dkrt_svc_rt::dkrt_sdk::{
    E_BUSY, E_CONTEXT, E_DSP_XFER, E_FORMAT, E_MISSING, E_NOT_FOUND, E_TOO_BIG,
};

const HOT: usize = 26870;
const COLD: usize = 33234;
const PAGE: usize = 512;
const HOT_PAGES: usize = HOT.div_ceil(PAGE);
const COLD_PAGES: usize = COLD.div_ceil(PAGE);
const LAST: usize = 1 + HOT_PAGES + COLD_PAGES;
const DIGEST: [u8; 32] = [
    0x42, 0x6d, 0x1f, 0x3e, 0x3e, 0xa8, 0x6f, 0x38, 0xd2, 0x4a, 0x18, 0xaf, 0x1c, 0x22, 0xee, 0xf6,
    0xa1, 0x41, 0x30, 0x24, 0x19, 0x1c, 0xe9, 0xba, 0x41, 0xfa, 0x5f, 0x44, 0x42, 0xa1, 0x77, 0x18,
];

fn validate(kind: u16, body: &[u8]) -> Result<(), Status> {
    if kind != 1 || body.len() != 16 + HOT + COLD {
        return Err(E_FORMAT);
    }
    let mut sha = Sha::new();
    let mut digest = [0; 32];
    unsafe {
        sha.update(body.as_ptr(), body.len() as u32);
        sha.finish(digest.as_mut_ptr());
    }
    // Hash covers the CAPI header, sizes, ABI and the two unpadded images.
    if digest == DIGEST {
        Ok(())
    } else {
        Err(E_FORMAT)
    }
}

#[repr(C, align(4))]
struct Packet([u8; 16 + PAGE]);

impl Packet {
    fn encode(&mut self, step: usize, engine: &[u8]) {
        self.0.fill(0);
        let (op, page, source): (u32, usize, &[u8]) = match step {
            0 => (1, 0, &[]),
            1..=HOT_PAGES => (2, step - 1, &engine[..HOT]),
            LAST => (4, 0, &[]),
            _ => (3, step - HOT_PAGES - 1, &engine[HOT..]),
        };
        self.0[..4].copy_from_slice(&0x43415031u32.to_le_bytes());
        self.0[4..8].copy_from_slice(&op.to_le_bytes());
        self.0[8..12].copy_from_slice(&(page as u32).to_le_bytes());
        let start = page * PAGE;
        let data = &source[start..source.len().min(start + PAGE)];
        self.0[16..16 + data.len()].copy_from_slice(data);
    }
}

#[derive(Copy, Clone)]
struct Port {
    mailbox: u32,
    active: u32,
    descriptor: u32,
}

impl Port {
    fn open<C: CoreApi>(core: &C) -> Result<Self, Status> {
        // FNV-1a of the image info table name "capi_host".
        let table = unsafe { core.info(CAPI_HOST) };
        Self::from_table(unsafe { (table as *const [u32; 5]).as_ref() })
    }

    fn from_table(table: Option<&[u32; 5]>) -> Result<Self, Status> {
        let w = table.ok_or(E_MISSING)?;
        if w[0] != 0x43504831 || w[1] != 1 || w[2..5].iter().any(|x| *x == 0 || x & 3 != 0) {
            return Err(E_MISSING);
        }
        Ok(Self {
            mailbox: w[2],
            active: w[3],
            descriptor: w[4],
        })
    }
}

const fn fnv(name: &[u8]) -> u32 {
    let mut hash = 0x811c9dc5;
    let mut i = 0;
    while i < name.len() {
        hash = (hash ^ name[i] as u32).wrapping_mul(0x01000193);
        i += 1;
    }
    hash
}
const CAPI_HOST: u32 = fnv(b"capi_host");

trait Transport {
    fn publish(&self, value: u32);
    fn submit(&self, packet: &Packet) -> Option<Ticket>;
    fn result(&self, ticket: Ticket) -> LinkResult;
}

struct Link<'a, C> {
    core: &'a C,
    port: Port,
}

impl<C: CoreApi> Transport for Link<'_, C> {
    fn publish(&self, value: u32) {
        unsafe {
            write_volatile(self.port.active as *mut u32, value);
            write_volatile(self.port.descriptor as *mut u32, value);
        }
    }
    fn submit(&self, packet: &Packet) -> Option<Ticket> {
        // A single ticket remains outstanding. Consume only this ticket;
        // draining the shared Core class would cancel unrelated Core traffic.
        unsafe {
            self.core.link_submit(
                Owner::Core,
                &Stream::Bulk {
                    dst: self.port.mailbox,
                    src: packet.0.as_ptr(),
                    len: packet.0.len() as u32,
                },
            )
        }
    }
    fn result(&self, ticket: Ticket) -> LinkResult {
        self.core.link_result(ticket)
    }
}

#[derive(Copy, Clone, Eq, PartialEq)]
enum Phase {
    Idle,
    Loading,
    Ready,
    Failed,
    Draining,
    Retiring,
}

struct Renderer {
    port: Port,
    owner: Option<ConsumerId>,
    phase: Phase,
    step: usize,
    ticket: Option<Ticket>,
    packet: Packet,
    engine: [u8; HOT + COLD],
}

impl Renderer {
    // Avoid creating a 60 KiB service value on the firmware task's stack.
    fn initialize(slot: &mut MaybeUninit<Self>, port: Port) {
        let p = slot.as_mut_ptr();
        unsafe {
            addr_of_mut!((*p).port).write(port);
            addr_of_mut!((*p).owner).write(None);
            addr_of_mut!((*p).phase).write(Phase::Idle);
            addr_of_mut!((*p).step).write(0);
            addr_of_mut!((*p).ticket).write(None);
            addr_of_mut!((*p).packet).write_bytes(0, 1);
            addr_of_mut!((*p).engine).write_bytes(0, 1);
        }
    }

    // When waiting for a ticket, neither stop/reload nor a continuation may
    // overwrite its borrow of packet. The DSP has copied a page before ACK.
    fn transfer(&mut self, link: &impl Transport) -> Result<Step, Status> {
        if let Some(t) = self.ticket {
            match link.result(t) {
                LinkResult::Pending => return Ok(Step::Pending),
                LinkResult::Done => {
                    self.ticket = None;
                    return Ok(Step::Done);
                }
                _ => {
                    self.ticket = None;
                    return Err(E_DSP_XFER);
                }
            }
        }
        self.packet.encode(self.step, &self.engine);
        self.ticket = link.submit(&self.packet);
        Ok(Step::Pending)
    }

    fn install_for(
        &mut self,
        link: &impl Transport,
        kind: u16,
        body: Option<&[u8]>,
        owner: ConsumerId,
    ) -> Result<Step, Status> {
        if kind != 1 {
            return Err(E_FORMAT);
        }
        if let Some(body) = body {
            validate(kind, body)?;
            if self.owner.is_some() {
                return Err(E_BUSY);
            }
            self.engine.copy_from_slice(&body[16..]);
            self.owner = Some(owner);
            self.phase = Phase::Loading;
            self.step = 0;
            link.publish(0);
        }
        if self.owner != Some(owner) || self.phase != Phase::Loading {
            return Err(E_CONTEXT);
        }
        match self.transfer(link) {
            Ok(Step::Done) if self.step == LAST => {
                self.phase = Phase::Ready;
                link.publish(0xcc);
                Ok(Step::Done)
            }
            Ok(Step::Done) => {
                self.step += 1;
                Ok(Step::Pending)
            }
            Err(e) => {
                self.phase = Phase::Failed;
                Err(e)
            }
            pending => pending,
        }
    }

    fn retire_for(&mut self, link: &impl Transport, owner: ConsumerId) -> Step {
        if self.owner != Some(owner) {
            return Step::Done;
        }
        if self.phase != Phase::Retiring && self.phase != Phase::Draining {
            link.publish(0);
            self.phase = Phase::Draining;
        }
        if self.phase == Phase::Draining {
            // Wait out the old transaction before reusing its borrowed packet.
            if let Some(t) = self.ticket {
                if link.result(t) == LinkResult::Pending {
                    return Step::Pending;
                }
                self.ticket = None;
            }
            self.phase = Phase::Retiring;
            self.step = 0;
        }
        if matches!(self.transfer(link), Ok(Step::Done)) {
            self.owner = None;
            self.phase = Phase::Idle;
            return Step::Done;
        }
        // A failed clear must be retried, also following partial activation.
        Step::Pending
    }
}

impl<C: CoreApi> Provider<C> for Renderer {
    fn start_in(core: &C, slot: &mut MaybeUninit<Self>) -> Result<(), Status> {
        Self::initialize(slot, Port::open(core)?);
        Ok(())
    }
}

impl<C: CoreApi> Payloads<C> for Renderer {
    fn check(&mut self, _: &C, kind: u16, body: &[u8], _: ConsumerId) -> Result<(), Status> {
        validate(kind, body)
    }
    fn install(
        &mut self,
        core: &C,
        kind: u16,
        body: Option<&[u8]>,
        owner: ConsumerId,
    ) -> Result<Step, Status> {
        self.install_for(
            &Link {
                core,
                port: self.port,
            },
            kind,
            body,
            owner,
        )
    }
    fn retire(&mut self, core: &C, owner: ConsumerId) -> Step {
        self.retire_for(
            &Link {
                core,
                port: self.port,
            },
            owner,
        )
    }
}

// Resident UI-task query 1: the owner, current command index, and
// whether the stock control is published, as three big-endian u32 words.
impl Query for Renderer {
    fn query(&self, op: u32, request: &[u8], reply: &mut [u8]) -> Result<usize, Status> {
        if op != 1 {
            return Err(E_NOT_FOUND);
        }
        if !request.is_empty() {
            return Err(E_FORMAT);
        }
        let out = reply.get_mut(..12).ok_or(E_TOO_BIG)?;
        let words = [
            self.owner.map_or(0, |id| id.get() as u32),
            self.step as u32,
            (self.phase == Phase::Ready) as u32,
        ];
        for (dst, word) in out.chunks_exact_mut(4).zip(words) {
            dst.copy_from_slice(&word.to_be_bytes());
        }
        Ok(out.len())
    }
}

dkrt_svc_rt::service!(
    Renderer,
    "stretch-renderer",
    &[],
    parts = [Query, Payloads],
    hooks = [],
    fills = [],
    exports = []
);

#[cfg(test)]
mod tests;
