# ADI-OS

**ADI-OS** is a hobby operating system for **x86-64**, written from scratch in **C and x86-64 assembly** and booted with **Limine**. It is a learning project, built one kernel subsystem at a time.

> **Status:** The kernel has memory management, interrupt handling, timers, a preemptive scheduler and a kernel heap. It is tested in QEMU. There is no user mode, filesystem or shell yet.

## Features

**Boot and display**
- Limine boot (base revision 6)
- Framebuffer driver, bitmap font and custom boot screen (up to 1920×1080)
- COM1 serial output at 115200 8N1

**CPU and interrupts**
- GDT and TSS, with a separate IST stack for double faults
- IDT, exception reports over serial (including CR2) and a handler for the APIC spurious vector
- Legacy PIC (remapped to vectors 32–47) and IRQ dispatch
- PIT timer and Local APIC (xAPIC mode)
- Local APIC timer at 100 Hz, calibrated against the PIT

**Memory**
- Physical memory manager for 4 KiB pages
- Virtual memory manager with map, unmap and translate
- Kernel heap (`kmalloc` / `kfree`) with block splitting and merging

**Tasks and time**
- Preemptive round-robin scheduler with a 50 ms time slice
- Sleeping, blocking, unblocking and task exit
- Idle task, and a reaper that frees finished tasks
- Task IDs that are not reused, and guard pages below task stacks
- `uptime_ms()` and `sleep_ms()`

**Synchronization**
- Spinlocks and interrupt save/restore
- Locking for the PMM, VMM, heap and serial driver

## Build and run

Developed on Ubuntu (WSL2) with GCC, GNU Make, `xorriso` and QEMU.

```bash
make        # build template.iso
make run    # boot it in QEMU
```

Kernel messages and test results appear in the terminal over serial.

For a clean rebuild:

```bash
make clean && make run
```

## Tests

Tests run at every boot and report over serial. They cover:

- PMM allocation and freeing
- VMM mapping and translation
- Heap allocation, reuse, merging, growth and invalid frees
- Timekeeping and sleeping
- Cooperative switching, sleep/unblock, preemption and stale task IDs

## Source layout

```text
kernel/src/
├── main.c          Kernel entry point and initialization
├── drivers/        Serial, PIC, PIT, Local APIC and APIC timer
├── gdt/            GDT and TSS
├── idt/            IDT, exception stubs, ISR and IRQ dispatch
├── memory/         PMM, VMM and heap
├── scheduler/      Tasks, scheduler and context switch
├── sync/           Spinlock
├── time/           Uptime and sleep
├── tests/          Boot-time tests
├── framebuffer.c   Framebuffer drawing
├── bootscreen.c    Boot screen
└── font.c          Text rendering
```

## Memory layout

| Region | Base address |
|---|---|
| Local APIC registers | `0x0000500000000000` |
| Task stacks | `0x0000600000000000` |
| Kernel heap (1 GiB maximum) | `0x0000700000000000` |

## Known limitations

- Single core only; no SMP or x2APIC support.
- At most 16 tasks, including the idle and reaper tasks. Each has a 16 KiB stack.
- The kernel still uses the page tables and boot stack set up by Limine.
- The heap, task stacks and APIC mapping are in the lower half. They need to move before user mode.
- Large heap allocations keep interrupts disabled while the heap grows.
- Screens larger than 1920×1080 are not supported; the kernel halts.
- Not yet tested on real hardware.

## Roadmap

1. PS/2 keyboard driver
2. Kernel shell
3. User mode and system calls
4. Filesystem and program loading

## License

ADI-OS is released under the Zero-Clause BSD license (0BSD). See [LICENSE](LICENSE).

## Third-party components

The boot screen font bitmap is generated from DejaVu Sans Mono.

- Font source and generation details: `THIRD_PARTY_NOTICES/FONT-SOURCE.md`
- Third-party license: `THIRD_PARTY_NOTICES/DEJAVU-FONTS-LICENSE.html`
- Font generator: `tools/genfont.py`

The original font remains subject to its applicable third-party licensing terms.
