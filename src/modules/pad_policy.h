/* The pad module's plain decisions. Also built by the tests (tests/host/test_pad.c). */
#ifndef PAD_POLICY_H
#define PAD_POLICY_H

/* The DirectInput device type says "steering wheel". */
static inline int pad_is_wheel(unsigned dev_type)
{
    unsigned type = dev_type & 0xFF, sub = (dev_type >> 8) & 0xFF;
    return (type == 4 && sub == 6) /* DIDEVTYPE_JOYSTICK, DIDEVTYPEJOYSTICK_WHEEL */ || type == 0x16; /* DI8DEVTYPE_DRIVING */
}

/* Controller slots: one that answered "nobody there" is asked again after two seconds. */
#define PAD_RETRY_MS 2000u
static inline int pad_slot_due(unsigned now_ms, const unsigned *retry_at) { return *retry_at == 0 || (int)(now_ms - *retry_at) >= 0; }
static inline void pad_slot_answer(unsigned now_ms, unsigned *retry_at, int connected)
{
    *retry_at = connected ? 0 : now_ms + PAD_RETRY_MS;
    if (!connected && !*retry_at) *retry_at = 1; /* (0 means: ask) */
}

/* The sticks' dead zone in XInput units: never so large that no travel is left. */
static inline int pad_deadzone(int v) { return v < 0 ? 0 : v > 30000 ? 30000 : v; }

#endif
