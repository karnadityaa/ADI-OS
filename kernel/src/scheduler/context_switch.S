.global context_switch
.type context_switch, @function

.section .text

context_switch:
    # Save callee-saved registers on the current stack.
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    pushfq

    # Save the current stack pointer.
    movq %rsp, (%rdi)

    # Switch to the new task's stack.
    movq %rsi, %rsp

    # Restore the new task's registers.
    popfq
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx

    # Return into the new task's saved instruction flow.
    ret

.size context_switch, .-context_switch

.section .note.GNU-stack,"",@progbits
