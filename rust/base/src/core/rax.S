/* rax.S — GAS-порт rax.asm (MASM) для zig cc / x86_64-windows-gnu.
   Win64 ABI: rcx, rdx, r8 — как в оригинале. */

.data
g_readSsn:  .long 63
g_writeSsn: .long 58

.text

.globl Rax_SetSsns
Rax_SetSsns:
    movl %ecx, g_readSsn(%rip)
    movl %edx, g_writeSsn(%rip)
    ret

.globl Rax_ReadVirtualMemory
Rax_ReadVirtualMemory:
    movq %rcx, %r10
    movl g_readSsn(%rip), %eax
    syscall
    ret

.globl Rax_WriteVirtualMemory
Rax_WriteVirtualMemory:
    movq %rcx, %r10
    movl g_writeSsn(%rip), %eax
    syscall
    ret

.globl Rax_MemCpy
Rax_MemCpy:
    movq %rcx, %rax
    push %rdi
    push %rsi
    movq %rcx, %rdi
    movq %rdx, %rsi
    movq %r8, %rcx
    rep movsb
    pop %rsi
    pop %rdi
    ret

.globl Rax_MemSet
Rax_MemSet:
    movq %rcx, %r10
    push %rdi
    movq %rcx, %rdi
    movq %rdx, %rax
    movq %r8, %rcx
    rep stosb
    pop %rdi
    movq %r10, %rax
    ret
