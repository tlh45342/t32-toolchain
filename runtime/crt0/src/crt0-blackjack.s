; BLACKJACK process startup. Kernel enters at _start with a valid stack.
.section .text
.global _start
.extern main
.extern exit
_start:
    call main
    call exit
    halt
