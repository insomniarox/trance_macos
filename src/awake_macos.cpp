// PROBE: the screen kept on, on macOS: a power assertion, dropped with the process.
#include "awake.h"

#include <IOKit/pwr_mgt/IOPMLib.h>

void Awake::ask() {
    if (m_wanted && !m_cookie) {
        IOPMAssertionID id = 0;
        if (IOPMAssertionCreateWithName(kIOPMAssertPreventUserIdleDisplaySleep, kIOPMAssertionLevelOn,
                                        CFSTR("Trance is showing music"), &id) == kIOReturnSuccess)
            m_cookie = id;
    } else if (!m_wanted && m_cookie) {
        IOPMAssertionRelease(m_cookie);
        m_cookie = 0;
    }
}
