#include "time_tests.h"

#include "../time/timekeeping.h"
#include "../drivers/serial.h"

#include <stdint.h>

// --------------------------------------------------
// Uptime Monotonicity Test
// --------------------------------------------------

static bool test_uptime_monotonicity(void)
{
    uint64_t first = uptime_ms();
    uint64_t second = uptime_ms();
    uint64_t third = uptime_ms();

    if (second < first || third < second) {
        serial_print("ERROR: Uptime monotonicity test failed\r\n");
        return false;
    }

    serial_print("DEBUG: Uptime monotonicity test passed\r\n");
    return true;
}


// --------------------------------------------------
// Zero-Millisecond Sleep Test
// --------------------------------------------------

static bool test_zero_sleep(void)
{
    uint64_t before = uptime_ms();

    sleep_ms(0);

    uint64_t after = uptime_ms();

    if (after < before) {
        serial_print("ERROR: Zero sleep test failed\r\n");
        return false;
    }

    serial_print("DEBUG: Zero sleep test passed\r\n");
    return true;
}


// --------------------------------------------------
// Short Sleep Test
// --------------------------------------------------

static bool test_short_sleep(void)
{
    uint64_t before = uptime_ms();

    sleep_ms(1);

    uint64_t after = uptime_ms();

    if (after - before < 10) {
        serial_print("ERROR: Short sleep test failed\r\n");
        return false;
    }

    serial_print("DEBUG: Short sleep test passed\r\n");
    return true;
}


// --------------------------------------------------
// Multi-Tick Sleep Test
// --------------------------------------------------

static bool test_multi_tick_sleep(void)
{
    uint64_t before = uptime_ms();

    sleep_ms(25);

    uint64_t after = uptime_ms();

    if (after - before < 30) {
        serial_print("ERROR: Multi-tick sleep test failed\r\n");
        return false;
    }

    serial_print("DEBUG: Multi-tick sleep test passed\r\n");
    return true;
}


// --------------------------------------------------
// Run All Timekeeping Tests
// --------------------------------------------------

bool time_tests_run(void)
{
    if (!test_uptime_monotonicity())
        return false;

    if (!test_zero_sleep())
        return false;

    if (!test_short_sleep())
        return false;

    if (!test_multi_tick_sleep())
        return false;

    serial_print("DEBUG: All timekeeping tests passed\r\n");

    return true;
}
