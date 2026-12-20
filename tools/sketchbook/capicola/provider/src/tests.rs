use super::*;
use core::cell::{Cell, RefCell};
use std::boxed::Box;
use std::fs;
use std::vec::Vec;

struct Fake {
    accepted: Cell<bool>,
    reply: Cell<LinkResult>,
    sent: RefCell<Vec<Vec<u8>>>,
    controls: RefCell<Vec<u32>>,
}
impl Default for Fake {
    fn default() -> Self {
        Self {
            accepted: Cell::new(true),
            reply: Cell::new(LinkResult::Done),
            sent: Default::default(),
            controls: Default::default(),
        }
    }
}
impl Transport for Fake {
    fn publish(&self, v: u32) {
        self.controls.borrow_mut().push(v)
    }
    fn submit(&self, p: &Packet) -> Option<Ticket> {
        if !self.accepted.get() {
            return None;
        }
        self.sent.borrow_mut().push(p.0.to_vec());
        Some(Ticket {
            owner: Owner::Core,
            id: self.sent.borrow().len() as u16,
        })
    }
    fn result(&self, _: Ticket) -> LinkResult {
        self.reply.get()
    }
}
fn payload() -> Vec<u8> {
    fs::read(std::env::var("CAPI_RENDERER_FIXTURE").unwrap()).unwrap()
}
fn fresh() -> Box<Renderer> {
    let mut slot = Box::new_uninit();
    Renderer::initialize(
        &mut slot,
        Port {
            mailbox: 4,
            active: 4,
            descriptor: 4,
        },
    );
    unsafe { slot.assume_init() }
}
const ID: ConsumerId = ConsumerId::new(4);
const OTHER: ConsumerId = ConsumerId::new(5);
fn decode(p: &[u8], word: usize) -> u32 {
    u32::from_le_bytes(p[4 * word..4 * word + 4].try_into().unwrap())
}

#[test]
fn refuses_unknown_and_corrupt_payload_before_any_transfer() {
    let l = Fake::default();
    let mut r = fresh();
    let mut b = payload();
    assert_eq!(r.install_for(&l, 2, Some(&b), ID), Err(E_FORMAT));
    assert_eq!(
        r.install_for(&l, 1, Some(&b[..b.len() - 1]), ID),
        Err(E_FORMAT)
    );
    b[6] ^= 128;
    assert_eq!(r.install_for(&l, 1, Some(&b), ID), Err(E_FORMAT));
    b[6] ^= 128;
    let last = b.len() - 1;
    b[last] ^= 32;
    assert_eq!(r.install_for(&l, 1, Some(&b), ID), Err(E_FORMAT));
    assert!(l.sent.borrow().is_empty() && l.controls.borrow().is_empty());
}

#[test]
fn copies_canonical_payload_in_order_and_waits_for_each_ack() {
    let want = payload();
    let l = Fake::default();
    let mut r = fresh();
    let mut transient = want.clone();
    l.accepted.set(false);
    assert_eq!(
        r.install_for(&l, 1, Some(&transient), ID),
        Ok(Step::Pending)
    );
    transient.fill(42);
    assert_eq!(r.install_for(&l, 1, Some(&want), OTHER), Err(E_BUSY));
    assert_eq!(r.retire_for(&l, OTHER), Step::Done);
    assert!(l.sent.borrow().is_empty());
    l.accepted.set(true);
    for step in 0..=LAST {
        assert_eq!(r.install_for(&l, 1, None, ID), Ok(Step::Pending));
        l.reply.set(LinkResult::Pending);
        assert_eq!(r.install_for(&l, 1, None, ID), Ok(Step::Pending));
        assert_eq!(l.sent.borrow().len(), step + 1);
        assert_eq!(*l.controls.borrow(), [0]);
        l.reply.set(LinkResult::Done);
        let end = r.install_for(&l, 1, None, ID);
        assert_eq!(
            end,
            Ok(if step == LAST {
                Step::Done
            } else {
                Step::Pending
            })
        );
    }
    assert_eq!(*l.controls.borrow(), [0, 0xcc]);
    let sent = l.sent.borrow();
    let mut recovered = Vec::new();
    for (n, p) in sent.iter().enumerate() {
        assert_eq!(decode(p, 0), 0x43415031);
        assert_eq!(decode(p, 3), 0);
        let (op, i, size) = if n == 0 {
            (1, 0, 0)
        } else if n <= HOT_PAGES {
            (2, n - 1, HOT)
        } else if n < LAST {
            (3, n - 1 - HOT_PAGES, COLD)
        } else {
            (4, 0, 0)
        };
        assert_eq!(decode(p, 1), op);
        assert_eq!(decode(p, 2), i as u32);
        let valid = (size - i * PAGE).min(PAGE);
        recovered.extend_from_slice(&p[16..16 + valid]);
        assert!(p[16 + valid..].iter().all(|x| *x == 0));
    }
    assert_eq!(recovered, &want[16..]);
}

#[test]
fn failed_activation_and_partial_cancel_drain_previous_page_before_reuse() {
    for activation in [false, true] {
        let b = payload();
        let l = Fake::default();
        let mut r = fresh();
        assert_eq!(r.install_for(&l, 1, Some(&b), ID), Ok(Step::Pending));
        if activation {
            while l.sent.borrow().len() < LAST + 1 {
                assert_eq!(r.install_for(&l, 1, None, ID), Ok(Step::Pending));
            }
            l.reply.set(LinkResult::Failed);
            assert_eq!(r.install_for(&l, 1, None, ID), Err(E_DSP_XFER));
        } else {
            l.reply.set(LinkResult::Pending);
            let count = l.sent.borrow().len();
            assert_eq!(r.retire_for(&l, ID), Step::Pending);
            assert_eq!(l.sent.borrow().len(), count);
        }
        l.reply.set(LinkResult::Done);
        assert_eq!(r.retire_for(&l, ID), Step::Pending);
        assert_eq!(decode(l.sent.borrow().last().unwrap(), 1), 1);
        l.reply.set(LinkResult::Failed);
        assert_eq!(r.retire_for(&l, ID), Step::Pending);
        assert_eq!(r.install_for(&l, 1, Some(&b), OTHER), Err(E_BUSY));
        assert_eq!(r.retire_for(&l, ID), Step::Pending);
        l.reply.set(LinkResult::Done);
        assert_eq!(r.retire_for(&l, ID), Step::Done);
        assert_eq!(r.retire_for(&l, ID), Step::Done);
        assert_eq!(r.install_for(&l, 1, Some(&b), OTHER), Ok(Step::Pending));
    }
}

#[test]
fn host_must_describe_compatible_endpoint_and_aligned_control_words() {
    assert_eq!(Port::from_table(None).err(), Some(E_MISSING));
    let good = [0x43504831, 1, 0x2009_0000, 0x47e8_b040, 0x4293_b9c8];
    let port = Port::from_table(Some(&good)).unwrap();
    assert_eq!(
        (port.mailbox, port.active, port.descriptor),
        (good[2], good[3], good[4])
    );
    for (i, invalid) in [
        (0, 0),
        (1, 2),
        (2, 0),
        (2, 1),
        (3, 0),
        (3, 2),
        (4, 0),
        (4, 3),
    ] {
        let mut bad = good;
        bad[i] = invalid;
        assert_eq!(Port::from_table(Some(&bad)).err(), Some(E_MISSING));
    }
}

#[test]
fn every_terminal_transfer_failure_refuses_install_and_never_publishes() {
    let b = payload();
    for failure in [
        LinkResult::Failed,
        LinkResult::Cancelled,
        LinkResult::Gone,
        LinkResult::RollbackFailed,
    ] {
        let mut r = fresh();
        let l = Fake::default();
        assert_eq!(r.install_for(&l, 1, Some(&b), ID), Ok(Step::Pending));
        l.reply.set(failure);
        assert_eq!(r.install_for(&l, 1, None, ID), Err(E_DSP_XFER));
        assert_eq!(*l.controls.borrow(), [0]);
        assert_eq!(r.retire_for(&l, ID), Step::Pending);
        l.reply.set(LinkResult::Done);
        assert_eq!(r.retire_for(&l, ID), Step::Done);
    }
}
