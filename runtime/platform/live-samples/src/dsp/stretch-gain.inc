// Combined STRETCH host only. Include at _capi_dispatch immediately after
// saving R0, before testing _capi_ready. The host still chooses stock vs
// the authenticated renderer. Ordinary sample pointers bypass the gain.
.EXTERN _dv_buf_render;
    R0 = _sb_stretch_route - 1;
    I12 = R0;
    JUMP _dv_buf_render;
_sb_stretch_route:
