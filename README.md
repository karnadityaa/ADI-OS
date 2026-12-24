# ADI-OS

**ADI-OS** is a hobby operating-system project targeting **x86-64**, written in **C and x86-64 assembly**, and booted with the **Limine** bootloader. It is being developed as a learning project, one kernel subsystem at a time.

> **Status:** Early kernel bring-up. The kernel boots in QEMU, initializes the framebuffer, GDT and IDT, and has a basic Physical Memory Manager (PMM). Current work is focused on read-only inspection of Limine's active page tables before implementing a Virtual Memory Manager (VMM).

## Features implemented

- Limine boot using Base Revision 6.
- Framebuffer initialization and basic drawing/blitting support.
- ADI-OS boot screen with a dark background, teal accent, progress indicator and status logs.
- GDT initialization.
- IDT initialization and an initial exception handler.
- Freestanding `memcpy`, `memset`, `memmove` and `memcmp`.
- Basic PMM using Limine's memory map and HHDM.
- Read-only inspection of the active x86-64 paging structures.

## Technology

| Component | Choice |
|---|---|
| Architecture | x86-64 |
| Languages | C and x86-64 assembly |
| Bootloader | Limine |
| Boot protocol | Limine Base Revision 6 |
| Emulator | QEMU |
| Development environment | Ubuntu on WSL2 |
| Build system | GNU Make |

## Repository layout

Known high-level layout (the actual repository may contain additional files):

```text
ADI-OS/
├── kernel/
│   ├── GNUmakefile
│   ├── linker-scripts/
│   │   └── x86_64.lds
│   ├── src/
│   │   ├── main.c
│   │   ├── framebuffer.c
│   │   ├── framebuffer.h
│   │   ├── bootscreen.c
│   │   ├── bootscreen.h
│   │   ├── font.c
│   │   ├── font8x16.h
│   │   ├── gdt/
│   │   ├── idt/
│   │   └── memory/
│   └── bin/
│       └── kernel
├── freestanding-lgrt/
├── Makefile
└── README.md
```

## Build and run

Open Ubuntu WSL from Windows:

```cmd
wsl -d Ubuntu
```

Then:

```bash
cd ~/ADI-OS
make
make run
```

For a clean rebuild:

```bash
make clean
make
make run
```

The root Makefile builds the bootable `template.iso` and launches QEMU through the run target. The kernel ELF is expected at `kernel/bin/kernel`.

## Physical Memory Manager

The PMM is located in:

```text
kernel/src/memory/pmm.c
kernel/src/memory/pmm.h
```

Its current public interface is:

```c
bool pmm_init(const struct limine_memmap_response *memmap,
              uint64_t hhdm_offset);
uint64_t pmm_alloc(void);
bool pmm_free(uint64_t physical_address);
uint64_t pmm_get_total_pages(void);
uint64_t pmm_get_free_pages(void);
```

The PMM uses Limine's memory map and the Higher Half Direct Map (HHDM) offset.

Basic tests have passed for:
- Allocate/free round trip.
- Three distinct, page-aligned allocations.
- Freeing pages in a different order.
- Rejecting double-free and unaligned free operations.
- Restoring the original free-page count after the tests.

**Known limitations:** The PMM is not synchronized for concurrent use and does not currently zero allocated pages. Address these before relying on it for concurrent kernel execution.

## Active page-table investigation

The kernel is examining the page tables installed by Limine. The goal is to understand and preserve the existing mappings before implementing a VMM.

Values observed during one QEMU run:

| Item | Observed value |
|---|---|
| CR3, after masking low 12 bits | `0x7EF9E000` |
| CR4 | `0x20` |
| Paging mode indicated by CR4 | Four-level paging; LA57 disabled |
| HHDM PML4 index | `0x100` |
| HHDM PML4 entry | `0x000000007EF80027` |
| Physical address extracted from entry | `0x7EF80000` |

These values are observations from one run, **not constants**. They can change with boots, QEMU configuration, or bootloader version. Do not hardcode them.

The HHDM PML4 entry's Present bit was observed to be set. Its address field points to the next-level table (the PDPT). The current task is to inspect that level safely through the HHDM.

**Important:** During this investigation, do not replace CR3, modify page-table entries, or change paging configuration. First understand the current mappings and memory map, then design the VMM.

## Current high-level boot flow

The kernel currently performs these operations:

1. Verify the Limine base revision.
2. Validate Limine memory-map and HHDM responses.
3. Read CR3 and derive the active PML4 address through the HHDM.
4. Initialize the GDT and IDT.
5. Validate and initialize the framebuffer.
6. Initialize and display the ADI-OS boot screen.
7. Initialize the PMM.
8. Run basic PMM allocation/free checks.
9. Display diagnostic information and halt.

See `kernel/src/main.c` for the exact current sequence.

## Planned work

These are goals, not claims of completed functionality:

- Finish read-only inspection of PML4, PDPT, page directories and page tables.
- Design and implement a Virtual Memory Manager.
- Add hardware interrupt handling and PIC/APIC support.
- Improve PMM safety, including page clearing and synchronization as appropriate.
- Continue implementing core kernel services.

## Development guidelines

- Preserve Limine's existing mappings while investigating paging.
- Do not assume a fixed number of present PML4 entries.
- Calculate paging indices from actual virtual addresses instead of hardcoding observed values.
- Make small changes and test each step in QEMU.
- Keep the kernel freestanding and avoid hosted-library dependencies.

## License

ADI-OS is released under the Zero-Clause BSD license (0BSD). See [LICENSE](LICENSE).

## Third-Party Components

The boot screen font bitmap is generated from DejaVu Sans Mono.

- Font source and generation details: `THIRD_PARTY_NOTICES/FONT-SOURCE.md`
- Third-party license: `THIRD_PARTY_NOTICES/DEJAVU-FONTS-LICENSE.html`
- Font generator: `tools/genfont.py`

The original font remains subject to its applicable third-party licensing terms.
