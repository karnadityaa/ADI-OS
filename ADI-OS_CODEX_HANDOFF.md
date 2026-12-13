# ADI-OS — Codex Project Handoff

This document transfers the project context from the ChatGPT conversation to Codex. Treat the actual repository as the source of truth: inspect the files before changing anything, because this handoff describes the latest known state and may not include edits made after it was written.

## Project overview

- **Project:** ADI-OS, a custom x86-64 operating system.
- **Developer context:** 2nd-year B.Tech CSE student; explain concepts as you work.
- **Environment:** Ubuntu running under WSL2 on Windows.
- **Repository in WSL:** `~/ADI-OS`
- **Expected Windows File Explorer path:** `\\wsl$\Ubuntu\home\aditya_karn\ADI-OS`
- **Language:** C and x86-64 assembly.
- **Bootloader:** Limine.
- **Boot protocol:** Limine Base Revision 6.
- **Emulator:** QEMU.

## How to build and run

Open Ubuntu WSL:

```cmd
wsl -d Ubuntu
```

Then:

```bash
cd ~/ADI-OS
make clean
make
make run
```

The root Makefile builds the kernel and creates `template.iso`; `make run` launches QEMU. The kernel ELF is expected at:

```text
kernel/bin/kernel
```

The kernel build file is `kernel/GNUmakefile`. It compiles C, assembly (`.S`) and NASM (`.asm`) sources recursively from the source directories, including `src/` and `freestanding-lgrt/src/`.

The linker script is:

```text
kernel/linker-scripts/x86_64.lds
```

The linker script uses an x86-64 ELF format and the kernel high-half load address around `0xffffffff80000000`. Compiler options include freestanding/kernel options such as `-ffreestanding`, `-m64`, `-mcmodel=kernel`, `-mno-red-zone`, and `-nostdinc`.

## Implemented and tested so far

### Boot and framebuffer
- Limine successfully boots the kernel in QEMU.
- Framebuffer initialization works.
- The custom ADI-OS boot screen has been implemented.
- The boot screen uses a dark navy background, teal accent, logo/wordmark, progress bar and status/log messages.
- It currently reaches the 60% status: `Waiting for system initialization`.
- Relevant files include:
  - `kernel/src/framebuffer.c`
  - `kernel/src/framebuffer.h`
  - `kernel/src/bootscreen.c`
  - `kernel/src/bootscreen.h`
  - `kernel/src/font.c`
  - `kernel/src/font8x16.h`
- `fb_blit_rgb32()` is used to draw the boot screen.

### GDT
- GDT initialization is implemented and has booted successfully.
- Relevant files include `kernel/src/gdt/gdt.c`, `kernel/src/gdt/gdt.h`, and `kernel/src/gdt/gdt_flush.S` (verify exact filenames in the repository).

### IDT and exception handling
- IDT initialization and an initial ISR/exception handler are implemented.
- A deliberate `ud2` invalid-opcode test successfully reached the handler; it displayed a red square.
- The deliberate exception test was subsequently removed and a clean boot was verified.
- Hardware IRQ handling and enabling interrupts with `sti` have not yet been implemented.

### Freestanding memory routines
- `memory.c` and `memory.h` implement `memcpy`, `memset`, `memmove`, and `memcmp`.
- Do not replace or casually modify these routines.

### Physical Memory Manager (PMM)
- A basic PMM is implemented in `kernel/src/memory/pmm.c` and `kernel/src/memory/pmm.h`.
- It uses Limine's memory map and the HHDM offset.
- Known API:

```c
bool pmm_init(const struct limine_memmap_response *memmap, uint64_t hhdm_offset);
uint64_t pmm_alloc(void);
bool pmm_free(uint64_t physical_address);
uint64_t pmm_get_total_pages(void);
uint64_t pmm_get_free_pages(void);
```

- PMM tests have passed:
  - allocate/free round trip
  - three distinct, page-aligned allocations
  - free in a different order
  - reject double-free
  - reject unaligned free
  - restore the original free-page count
- Current PMM is not synchronized and does not zero allocated pages. That is acceptable for the current early, single-core bring-up stage, but should be addressed before concurrency or broader use.

## Current task: inspect Limine's active page tables before implementing VMM

The current goal is to understand and inspect the page tables Limine left active, without replacing CR3 or modifying any page-table entries yet. Build a safe foundation before implementing a Virtual Memory Manager.

### Confirmed observations
- CR3 was read from the CPU and, after masking the low 12 bits, its observed value was `0x7EF9E000` in the current QEMU run.
- CR4 was observed as `0x20`.
  - CR4 bit 5 (PAE) is set.
  - CR4 bit 12 (LA57) is clear.
  - This indicates four-level paging with 48-bit canonical virtual addresses.
- The PML4 has 512 entries.
- PML4 entry bit 0 is the Present bit.
- A scan previously counted two present PML4 entries in that particular run.
- A later log showed `0x...0100` after the code was changed to display the first present PML4 index. This indicates that the first present index encountered was `0x100` (256) in that run.
- Do not assume the exact number of present entries or their indices will be identical in every boot/configuration.

### Important correctness points
1. Mask CR3's low 12 bits **before** using it as the physical PML4 address.
2. The PML4 physical address is being accessed through the HHDM as `hhdm_offset + current_cr3`. Check arithmetic overflow and pointer-width bounds.
3. Do not assume PML4 index `0x100` is the HHDM mapping until comparing it with the index derived from `hhdm_offset`.
4. Do not assume a particular PML4 entry is the kernel mapping without calculating and verifying the kernel virtual address index.
5. Do not hardcode the PML4 present-entry count to exactly two. It is an observation, not an invariant.
6. Do not write to page tables, switch CR3, or enable/alter paging as part of this inspection stage.
7. CR4 was read in earlier debug code but is not currently needed for the HHDM index calculation. If reintroduced, use it meaningfully.

### Last `main.c` shared in the conversation

The user pasted their current `kernel/src/main.c`. Its relevant page-table code, as last shared, was:

```c
uint64_t hhdm_offset = hhdm->offset;
uint64_t current_cr3;

asm volatile (
    "mov %%cr3, %0"
    : "=r"(current_cr3)
);

uint64_t current_cr4;

asm volatile (
    "mov %%cr4, %0"
    : "=r"(current_cr4)
);

// Convert the PML4 physical address into an HHDM virtual address.
if (current_cr3 > UINT64_MAX - hhdm_offset)
    hcf();

uint64_t pml4_virtual =
    hhdm_offset + current_cr3;

if (pml4_virtual > UINTPTR_MAX)
    hcf();

volatile uint64_t *pml4 =
    (volatile uint64_t *)(uintptr_t)pml4_virtual;

current_cr3 &= ~0xFFFULL;
if (current_cr3 == 0)
    hcf();
```

**This ordering is wrong:** the code computes the PML4 HHDM pointer before masking the low 12 CR3 bits. Fix the order so masking happens immediately after reading CR3 and before calculating `pml4_virtual`.

The last shared PML4 scan was:

```c
uint64_t pml4_present_count = 0;
uint64_t first_index = 0;
uint64_t second_index = 0;

for (uint64_t i = 0; i < 512; i++) {
    if (pml4[i] & 1ULL) {
        if (pml4_present_count == 0) {
            first_index = i;
        } else if (pml4_present_count == 1) {
            second_index = i;
        }

        pml4_present_count++;
    }
}

if (pml4_present_count != 2) {
    hcf();
}

if (pml4_present_count != 2)
    hcf();

char cr3_text[19];
uint64_to_hex(first_index, cr3_text);
```

This has a duplicated check and an overly strict assumption that exactly two entries must be present. Remove the duplicate and do not halt merely because the count differs from two. Also remove unused variables if they are not needed.

The last assistant suggested the next diagnostic should derive the HHDM PML4 index and verify that its entry is present:

```c
uint64_t hhdm_index = (hhdm_offset >> 39) & 0x1FFULL;

if ((pml4[hhdm_index] & 1ULL) == 0)
    hcf();

char debug_text[19];
uint64_to_hex(hhdm_index, debug_text);
```

Then use `debug_text` for the third boot log. **The user has not yet confirmed applying this suggested change.** First inspect the actual current repository version before editing.

### Hex formatting helper

`main.c` has this helper:

```c
static void uint64_to_hex(uint64_t value, char *buffer)
{
    const char digits[] = "0123456789ABCDEF";

    buffer[0] = '0';
    buffer[1] = 'x';

    for (int i = 0; i < 16; i++) {
        unsigned shift = (unsigned)(15 - i) * 4;
        buffer[2 + i] = digits[(value >> shift) & 0xF];
    }

    buffer[18] = '\0';
}
```

The boot-screen log text must remain valid until `adi_boot_update()` has consumed/rendered it. A local stack buffer in `kmain()` is valid for this immediate use.

## Boot-screen API

`kernel/src/bootscreen.h` contains:

```c
typedef struct {
    int state;
    const char *text;
} adi_log_line;

typedef struct {
    uint32_t w, h;
    uint32_t accent;
    int32_t ts;
    uint32_t *base;
    uint32_t *back;
} adi_boot;

void adi_boot_init(adi_boot *b, uint32_t w, uint32_t h,
                   uint32_t *base, uint32_t *back, uint32_t accent);

void adi_boot_update(adi_boot *b, unsigned pct, const char *status,
                     const adi_log_line *logs, int nlogs);
```

The current screen displays three log lines. `logs[0]` reports framebuffer initialization, `logs[1]` reports PMM initialization, and `logs[2]` is used for the current diagnostic value.

## Suggested immediate next steps for Codex

1. Inspect the repository and current git status before editing:

```bash
cd ~/ADI-OS
git status --short
find kernel/src -maxdepth 3 -type f | sort
sed -n '1,280p' kernel/src/main.c
```

2. Compare the real `main.c` with the last shared version in this handoff. Do not overwrite newer user changes.
3. Fix the CR3 masking order.
4. Remove the duplicate `pml4_present_count != 2` checks and avoid assuming there must be exactly two present entries.
5. Derive `hhdm_index = (hhdm_offset >> 39) & 0x1FFULL`, verify `pml4[hhdm_index]` is present, and display the index in the third boot log.
6. Build and boot:

```bash
make clean
make
make run
```

7. Ask the user to report the third log's hexadecimal value and any build warnings/errors.
8. Only after confirming the HHDM index, continue read-only inspection of PML4 entries and compare them with the kernel virtual address index.
9. Do not begin modifying page tables or switching CR3 until the existing mappings and memory layout are understood.

## Working style / guardrails

- Work incrementally: one logical change at a time, then build and test.
- Explain what each change does in approachable language; the user is learning OS development.
- Give exact file paths and commands.
- Preserve existing code and working features. Avoid broad rewrites.
- Do not claim a build or QEMU run succeeded unless it was actually run.
- Do not infer unobserved memory-map details or page-table mappings.
- Keep the user in control: show the proposed change and its purpose before applying risky modifications.
- The next milestone is read-only page-table inspection, followed by a carefully designed VMM. Do not jump ahead.
