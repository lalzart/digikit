/* Arena tests have no native kit. Creation tests start with empty slots.
 * Neither fixture may call the OS to change a track default. */
uint32_t lv_fw_project_singleton(void)
{
    assert(0);
    return 0;
}

uint32_t lv_fw_sample_parameter(uint32_t project, uint32_t code, uint32_t track)
{
    (void)project;
    (void)code;
    (void)track;
    assert(0);
    return 0;
}

uint32_t lv_fw_parameter_set(uint32_t object, uint32_t code, uint32_t value, int32_t step,
                             uint32_t notify, uint32_t lock, uint32_t redraw)
{
    (void)object;
    (void)code;
    (void)value;
    (void)step;
    (void)notify;
    (void)lock;
    (void)redraw;
    assert(0);
    return 1;
}
