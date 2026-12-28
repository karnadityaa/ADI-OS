#include "lapic_timer.h"

#include "lapic.h"
#include "pit.h"

#include <stdint.h>

#define LAPIC_LVT_TIMER       0x320
#define LAPIC_TIMER_INITIAL   0x380
#define LAPIC_TIMER_CURRENT   0x390
#define LAPIC_TIMER_DIVIDE    0x3E0

#define LAPIC_TIMER_MASK      (1U << 16)
#define LAPIC_TIMER_PERIODIC  (1U << 17)

#define LAPIC_TIMER_DIVIDE_16 0x3

#define PIT_FREQUENCY         100U
#define CALIBRATION_TICKS     10U

#define UINT32_MAX_VALUE      0xFFFFFFFFU

static volatile uint64_t ticks = 0;
static uint32_t calibrated_frequency = 0;

/*
 * Local APIC timer interrupt handler.
 */
void lapic_timer_handler(void)
{
    ticks++;

    lapic_send_eoi();
}

/*
 * Calibrate the Local APIC timer using the PIT.
 */
static bool lapic_timer_calibrate(void)
{
    // Mask the timer interrupt during calibration.
    lapic_write(
        LAPIC_LVT_TIMER,
        LAPIC_TIMER_MASK | LAPIC_TIMER_VECTOR
    );

    // Select divide-by-16.
    lapic_write(
        LAPIC_TIMER_DIVIDE,
        LAPIC_TIMER_DIVIDE_16
    );

    // Start counting down from the maximum value.
    lapic_write(
        LAPIC_TIMER_INITIAL,
        UINT32_MAX_VALUE
    );

    uint64_t start_ticks = pit_get_ticks();
    uint64_t target_ticks = start_ticks + CALIBRATION_TICKS;

    // Wait until 10 PIT interrupts have occurred.
    while (pit_get_ticks() < target_ticks)
    {
        __asm__ volatile ("pause");
    }

    // Read the remaining APIC timer count.
    uint32_t current_count =
        lapic_read(LAPIC_TIMER_CURRENT);

    uint64_t elapsed_ticks =
        pit_get_ticks() - start_ticks;

    // Stop the calibration countdown.
    lapic_write(LAPIC_TIMER_INITIAL, 0);

    if (elapsed_ticks == 0 || current_count == 0)
        return false;

    uint64_t elapsed_apic_counts =
        (uint64_t)UINT32_MAX_VALUE - current_count;

    // Convert the measured count to counts per second.
    calibrated_frequency =
        (uint32_t)(
            elapsed_apic_counts * PIT_FREQUENCY / elapsed_ticks
        );

    return calibrated_frequency != 0;
}

/*
 * Initialize the Local APIC timer in periodic mode.
 */
bool lapic_timer_init(uint32_t frequency)
{
    if (frequency == 0)
        return false;

    if (!lapic_timer_calibrate())
        return false;

    uint32_t initial_count =
        calibrated_frequency / frequency;

    if (initial_count == 0)
        return false;

    // Configure periodic mode with vector 48.
    lapic_write(
        LAPIC_LVT_TIMER,
        LAPIC_TIMER_PERIODIC | LAPIC_TIMER_VECTOR
    );

    // Set the timer's initial countdown value.
    lapic_write(
        LAPIC_TIMER_INITIAL,
        initial_count
    );

    return true;
}

/*
 * Return the number of APIC timer interrupts received.
 */
uint64_t lapic_timer_get_ticks(void)
{
    return ticks;
}