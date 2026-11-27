; Shared BLACKJACK syscall and MMIO adapters from legacy applications.
; Returns: r0 per routine contract.
; Preserves: r8-r14 per T32 ABI.
.section .text
.global blackjack_extra
blackjack_extra:
; Origin: apps/sh/start.s
.global blackjack_spawn
blackjack_spawn:
mov r2, r1
    mov r1, r0
    movi r0, 16
    svc
    ret

; Origin: apps/sh/start.s
.global blackjack_wait
blackjack_wait:
mov r2, r1
    mov r1, r0
    movi r0, 17
    svc
    ret

; Origin: apps/sh/start.s
.global blackjack_chdir
blackjack_chdir:
mov r1, r0
    movi r0, 18
    svc
    ret

; Origin: apps/sh/start.s
.global blackjack_peek
blackjack_peek:
ldb r0, [r0]
    ret

; Origin: apps/sh/start.s
.global blackjack_poke
blackjack_poke:
stb r1, [r0]
    movi r0, 0
    ret

; Origin: apps/sh/start.s
.global blackjack_yield
blackjack_yield:
movi r0, 2
    svc
    ret

; Origin: apps/sh/start.s
.global blackjack_kill
blackjack_kill:
mov r2, r1
    mov r1, r0
    movi r0, 19
    svc
    ret

; Origin: apps/sh/start.s
.global blackjack_waitnohang
blackjack_waitnohang:
movi r0, 20
    svc
    ret

; Origin: apps/sh/start.s
.global blackjack_ps
blackjack_ps:
    movi r1, 0
    movi r0, 23
    svc
    ret

.global blackjack_ps_aux
blackjack_ps_aux:
    movi r1, 1
    movi r0, 23
    svc
    ret

.global blackjack_getuid
blackjack_getuid:
    movi r0, 31
    svc
    ret

.global blackjack_set_child_uid
blackjack_set_child_uid:
    mov r2, r1
    mov r1, r0
    movi r0, 32
    svc
    ret

; Origin: apps/sh/start.s
.global blackjack_pipe
blackjack_pipe:
mov r1,r0
 movi r0,29
 svc
 ret

; Origin: apps/sh/start.s
.global blackjack_dup2
blackjack_dup2:
mov r2,r1
 mov r1,r0
 movi r0,30
 svc
 ret

; Origin: apps/arp/start.s
.global blackjack_now
blackjack_now:
movi r2, 0x90003008
    ldw r0, [r2]
    ret

; Origin: apps/arp/start.s
.global net_mmio_read32
net_mmio_read32:
ldw r0, [r0]
    ret

; Origin: apps/arp/start.s
.global net_mmio_write32
net_mmio_write32:
stw r1, [r0]
    movi r0, 0
    ret

; Origin: apps/arp/start.s
.global net_mmio_read8
net_mmio_read8:
ldb r0, [r0]
    ret

; Origin: apps/arp/start.s
.global net_mmio_write8
net_mmio_write8:
stb r1, [r0]
    movi r0, 0
    ret

; Origin: apps/arp/start.s
.global blackjack_ioctl
blackjack_ioctl:
mov r3, r2
    mov r2, r1
    mov r1, r0
    movi r0, 26
    svc
    ret

; Origin: apps/vi/start.s
.global vi_mem_get
vi_mem_get:
ldb r0, [r0]
    ret

; Origin: apps/vi/start.s
.global vi_mem_set
vi_mem_set:
stb r1, [r0]
    movi r0, 0
    ret

; Origin: apps/vi/start.s
.global vi_mem_getw
vi_mem_getw:
ldw r0, [r0]
    ret

; Origin: apps/vi/start.s
.global vi_mem_setw
vi_mem_setw:
stw r1, [r0]
    movi r0, 0
    ret

; Origin: apps/cpubench/start.s
.global t32_rtc_epoch
t32_rtc_epoch:
movi r2, 0x90003008
    ldw  r0, [r2]
    ret

; Origin: apps/ls/start.s
.global blackjack_getdents
blackjack_getdents:
mov r3, r2
    mov r2, r1
    mov r1, r0
    movi r0, 24
    svc
    ret

; Origin: apps/ls/start.s
.global blackjack_stat
blackjack_stat:
mov r2, r1
    mov r1, r0
    movi r0, 25
    svc
    ret

; Origin: apps/mem/start.s
.global blackjack_memsize
blackjack_memsize:
movi r0, 21
    svc
    ret

; Origin: apps/ping/start.s
.global blackjack_ping
blackjack_ping:
mov r1, r0
    movi r0, 27
    svc
    ret

; Origin: apps/shutdown/start.s
.global blackjack_poweroff
blackjack_poweroff:
movi r0, 22
    svc
    ret


; UDP datagram transport ABI (packet fields are five 32-bit words plus bytes).
.global blackjack_udp_bind
blackjack_udp_bind:
    mov r1, r0
    movi r0, 33
    svc
    ret

.global blackjack_udp_send
blackjack_udp_send:
    mov r1, r0
    movi r0, 34
    svc
    ret

.global blackjack_udp_recv
blackjack_udp_recv:
    mov r1, r0
    movi r0, 35
    svc
    ret

.global blackjack_netstat
blackjack_netstat:
    mov r1, r0
    movi r0, 36
    svc
    ret

.global blackjack_console_cell
blackjack_console_cell:
    mov r1, r0
    movi r0, 37
    svc
    ret
