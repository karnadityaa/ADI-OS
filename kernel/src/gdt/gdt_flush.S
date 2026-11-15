
.global gdt_flush
.type gdt_flush, @function

gdt_flush:
    # Disable interrupts during GDT replacement.
    cli

    # Load the new GDT.
    # RDI contains the address of the GDT pointer.
    lgdt (%rdi)

    # Load kernel data segment selector (0x10).
    movw $0x10, %ax

    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss

    # Reload CS with kernel code selector (0x08).
    pushq $0x08
    leaq 1f(%rip), %rax
    pushq %rax
    lretq

1:
    ret

.size gdt_flush, .-gdt_flush
