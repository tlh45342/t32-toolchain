; BLACKJACK/T32 C ABI to SVC ABI. Shared runtime, not application startup.
; Returns: syscall return in r0; exit never returns.
; Preserves: r8-r14 per T32 ABI; r0-r7 caller-saved.
.section .text
.global blackjack_syscalls
.global _exit
.global exit
.global blackjack_write
.global blackjack_read
.global blackjack_open
.global blackjack_close
.global blackjack_getargs
.global blackjack_mkdir
.global blackjack_rmdir
.global blackjack_unlink
.global blackjack_list
blackjack_syscalls:
_exit:
exit:
    mov r1, r0
    movi r0, 3
    svc
    halt
blackjack_write:
    mov r3, r2
    mov r2, r1
    mov r1, r0
    movi r0, 1
    svc
    ret
blackjack_read:
    mov r3, r2
    mov r2, r1
    mov r1, r0
    movi r0, 4
    svc
    ret
blackjack_open:
    mov r2, r1
    mov r1, r0
    movi r0, 9
    svc
    ret
blackjack_close:
    mov r1, r0
    movi r0, 10
    svc
    ret
blackjack_getargs:
    mov r2, r1
    mov r1, r0
    movi r0, 11
    svc
    ret
blackjack_mkdir:
    mov r1, r0
    movi r0, 12
    svc
    ret
blackjack_rmdir:
    mov r1, r0
    movi r0, 13
    svc
    ret
blackjack_unlink:
    mov r1, r0
    movi r0, 14
    svc
    ret
blackjack_list:
    mov r2, r1
    mov r1, r0
    movi r0, 15
    svc
    ret
