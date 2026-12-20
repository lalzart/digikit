use super::*;
use dkrt_abi::link::{LinkResult, Owner, Stream};
use dkrt_link::fake::link;

#[test]
fn a_live_payload_can_take_118_pages_but_a_stuck_ticket_times_out() {
    let _guard = crate::test_lock::LOCK
        .lock_with_package()
        .unwrap_or_else(|e| e.into_inner());
    for stall in [false, true] {
        let mut s = Script::new();
        s.found = None;
        s.load = LOADING;
        s.dsp = (u32::MAX, OK);
        let mut j = Job::new();
        unsafe {
            assert_eq!(j.queue(&mut s, LIVE_LOAD, b"mods/test.dkm\0".as_ptr()), OK);
            for _ in 0..8 {
                if j.step == step::DSP {
                    break;
                }
                j.poll(&mut s);
            }
        }
        assert_eq!(j.step, step::DSP);
        let mut link = link();
        let page = [0u8; 528];
        let stream = Stream::Bulk {
            dst: 0x2000_0000,
            src: page.as_ptr(),
            len: page.len() as u32,
        };
        for index in 0..118 {
            let ticket = link.submit(Owner::Core, &stream).unwrap();
            link.t.refuse = stall && index == 47;
            // Each accepted page costs 144 blocks. More than two full idle
            // deadlines elapse on the healthy path. Refusal leaves a real
            // outstanding request that the provider continues to poll.
            for _ in 0..64 {
                for _ in 0..24 {
                    unsafe { link.pump() };
                }
                let status = link.result(ticket);
                s.progress = link.stats.bulk_taken();
                *s.now.as_mut().unwrap() += 144;
                unsafe { j.poll(&mut s) };
                if j.phase == 2 || status == LinkResult::Done {
                    break;
                }
                assert_eq!(status, LinkResult::Pending);
            }
            if j.phase == 2 {
                assert_eq!(index, 47);
                assert_eq!(link.result(ticket), LinkResult::Pending);
                assert_eq!(s.now, Some((47 + 42) * 144));
                break;
            }
            assert_eq!(s.progress, index + 1);
        }
        if !stall {
            s.dsp = (0, OK);
            unsafe { j.poll(&mut s) };
        }
        assert_eq!(
            (j.phase, j.result),
            (2, if stall { E_DSP_XFER } else { OK })
        );
        assert_eq!(s.log.contains(&"cancel dsp"), stall);
    }
}
