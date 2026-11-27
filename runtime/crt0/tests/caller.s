; Host-side crt0 integration trampoline.
; Provides the environment Stage3 normally provides: a valid stack and CALL.
movi r15, 0x0000F000
call 0x00040000
halt
