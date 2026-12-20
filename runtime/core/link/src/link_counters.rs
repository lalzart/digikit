/// Counters of what the link did, for `DKRT_DSP`-style peeks and the tests.
#[derive(Clone, Copy, Default, Debug)]
pub struct Stats {
    pub live_sent: u32,
    pub live_errors: u32,
    pub req_done: u32,
    pub req_failed: u32,
    pub(crate) bulk_taken: u32,
}

impl Stats {
    /// Successful bulk tickets collected by their caller, not just completed on the wire.
    #[inline]
    pub fn bulk_taken(&self) -> u32 {
        self.bulk_taken
    }
}
