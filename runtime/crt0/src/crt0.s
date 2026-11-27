;
; T32 C runtime startup
;
; ABI 0.1 startup for normal Stage3-loaded flat-binary applications.
;
; The T32 application loader enters this image with CALL.  Therefore the
; caller's stack already contains the return PC.  crt0 must preserve that
; stack, call main(), and RET so execution returns to the loader.
;
; The normal compiler driver links this object first at 0x00040000.
;

.section .text
.global _start
.extern main

_start:
    call main
    ret
