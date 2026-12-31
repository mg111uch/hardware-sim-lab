; Stage 4 guest OS (disk blocks 12..13 -> RAM 0..255 via TRAP 7).
; BIOS traps: 0 POWER_OFF, 3 RET, 7 LOAD_GUEST_OS, 8/1 PUT_CHAR,
; 9/2 GET_CHAR (0 on EOF), 10 PUT_STR(id in R1), 11 DISK_READ(R1=blk,R2=off->R0),
; 12 EXEC_FILE, 14 PUT_HEX, 15 CALL(R0=addr), 16 PUT_DEC, 17 PUT_WORD_CHARS,
; 18/19 XPU_LOAD_W/A, 20 XPU_EXEC(R1=0 ok/1 missing), 21 XPU_READ(R3=row->R0),
; 22 PUT_XPU_ROW, 27 XPU_SET_MODE(R0=0 NPU/1 GPU/2 FPGA/3 TSU),
; 28 FPGA_RUN(exec programmed FPGA with R2 data, print result), 30 PUT_XPU_HEADER.
;
; Helper contract: SHELL has just read the FIRST character of a command into R0.

; EAT_LINE (CALL): after first command char, consumes rest of command word and
; checks for an extra token. R2=1 clean ("cmd\n"), else 0 ("cmd arg...\n").
; EOF (0) is treated like newline so the shell never hangs.
EAT_LINE:                   ; CALL: after 1st command char; R2=1 clean, else 0
    LOAD R2, 1
EL_WORD:
    TRAP 9
    CMP R0, 0
    JZ EL_RET
    CMP R0, 10
    JZ EL_RET
    CMP R0, 32
    JZ EL_SPACE
    JMP EL_WORD
EL_SPACE:
    TRAP 9
    CMP R0, 0
    JZ EL_RET
    CMP R0, 10
    JZ EL_RET
    CMP R0, 32
    JZ EL_SPACE
    LOAD R2, 0
EL_SKIP:
    TRAP 9
    CMP R0, 0
    JZ EL_RET
    CMP R0, 10
    JZ EL_RET
    JMP EL_SKIP
EL_RET:
    TRAP 3

PARSE_FILE:                 ; CALL: R2=1 clean, R3=0(PROG)/1(TXT)/8(bad)/9(none)
    LOAD R2, 1
    LOAD R3, 9
PF_WORD:
    TRAP 9
    CMP R0, 0
    JZ PF_RET
    CMP R0, 10
    JZ PF_RET
    CMP R0, 32
    JZ PF_SPACE
    JMP PF_WORD
PF_SPACE:
    TRAP 9
    CMP R0, 0
    JZ PF_RET
    CMP R0, 10
    JZ PF_RET
    CMP R0, 32
    JZ PF_SPACE
    LOAD R2, 0
    LOAD R3, 8
    CMP R0, 112             ; 'p'
    JZ PF_PROG
    CMP R0, 116             ; 't'
    JZ PF_TXT
    JMP PF_FNAME
PF_PROG:
    LOAD R3, 0
    JMP PF_FNAME
PF_TXT:
    LOAD R3, 1
PF_FNAME:                   ; consume rest of filename word
    TRAP 9
    CMP R0, 0
    JZ PF_EOL
    CMP R0, 10
    JZ PF_EOL
    CMP R0, 32
    JZ PF_SKIP
    JMP PF_FNAME
PF_EOL:
    LOAD R2, 1
    JMP PF_RET
PF_SKIP:
    TRAP 9
    CMP R0, 0
    JZ PF_RET
    CMP R0, 10
    JZ PF_RET
    JMP PF_SKIP
PF_RET:
    TRAP 3

; FPGA command: consume args, BIOS trap 28 runs programmed fabric and prints
CMD_FPGA:
    LOAD R0, EAT_LINE
    TRAP 15
    TRAP 28
    JMP SHELL
; TINY command: BIOS trap 29 runs SRAM/DMA/NPU fused ReGLU demo -> SCREEN16
CMD_TINY:
    LOAD R0, EAT_LINE
    TRAP 15
    TRAP 29

; ---------- shell ----------
SHELL:
    LOAD R1, 0
    TRAP 10                 ; "\nos> "
    TRAP 9                  ; first character of command
    CMP R0, 0
    JZ POWEROFF
    CMP R0, 104             ; 'h'
    JZ CMD_HELP
    CMP R0, 108             ; 'l'
    JZ CMD_LS
    CMP R0, 99              ; 'c'
    JZ CMD_CAT
    CMP R0, 114             ; 'r'
    JZ CMD_RUN
    CMP R0, 101             ; 'e'
    JZ CMD_EXIT
    CMP R0, 109             ; 'm' (matmul)
    JZ CMD_MATMUL
    CMP R0, 103             ; 'g' (gpumatmul)
    JZ CMD_GPUMATMUL
    CMP R0, 102             ; 'f' (fpga)
    JZ CMD_FPGA
    CMP R0, 116             ; 't' (tiny)
    JZ CMD_TINY
    JMP CMD_UNKNOWN

POWEROFF:
    TRAP 0

CMD_UNKNOWN:
    LOAD R1, 17
    TRAP 10                 ; "Unknown command\n"
    LOAD R1, 18
    TRAP 10                 ; "Type help for available commands.\n"
    LOAD R0, EAT_LINE
    TRAP 15
    JMP SHELL

CMD_HELP:
    LOAD R0, EAT_LINE
    TRAP 15
    CMP R2, 1
    JZ HELP_OK
    LOAD R1, 19
    TRAP 10
    JMP SHELL
HELP_OK:
    LOAD R1, 1
HELP_LOOP:
    TRAP 10
    ADD R1, 1
    CMP R1, 7
    JZ SHELL
    JMP HELP_LOOP

CMD_LS:
    LOAD R0, EAT_LINE
    TRAP 15
    CMP R2, 1
    JZ LS_START
    LOAD R1, 20
    TRAP 10
    JMP SHELL
LS_START:
    LOAD R1, 7
    TRAP 10
    LOAD R2, 129
LS_LOOP:
    LOAD R1, 8
    TRAP 10                 ; "  - "
    LOAD R1, 1
    TRAP 11
    TRAP 17                 ; name chars 0,1
    ADD R2, 1
    TRAP 11
    TRAP 17                 ; name chars 2,3
    LOAD R1, 12
    TRAP 10                 ; " (Block: "
    ADD R2, 1
    LOAD R1, 1
    TRAP 11
    TRAP 16                 ; block
    LOAD R1, 9
    TRAP 10                 ; ", Size: "
    ADD R2, 1
    LOAD R1, 1
    TRAP 11
    TRAP 16                 ; size
    LOAD R1, 10
    TRAP 10                 ; " words)\n"
    ADD R2, 1
    CMP R2, 141
    JZ LS_DONE
    JMP LS_LOOP
LS_DONE:
    LOAD R1, 11
    TRAP 10
    JMP SHELL

CMD_CAT:
    LOAD R0, PARSE_FILE
    TRAP 15
    CMP R3, 9
    JZ CAT_USAGE
    CMP R3, 8
    JZ CAT_NOTFOUND
    CMP R2, 1
    JZ CAT_VALID
CAT_USAGE:
    LOAD R1, 22
    TRAP 10
    JMP SHELL
CAT_NOTFOUND:
    LOAD R1, 24
    TRAP 10
    JMP SHELL
CAT_VALID:
    LOAD R1, 13
    CMP R3, 0
    JZ CAT_DUMP
    LOAD R1, 14
CAT_DUMP:
    TRAP 10
    LOAD R1, 2
    CMP R3, 0
    JZ CAT_LOOP
    LOAD R1, 3
CAT_LOOP:
    LOAD R2, 0
CAT_WLOOP:
    TRAP 11
    TRAP 14
    LOAD R0, 32
    TRAP 8
    ADD R2, 1
    CMP R2, 4
    JZ CAT_END
    JMP CAT_WLOOP
CAT_END:
    LOAD R0, 10
    TRAP 8
    JMP SHELL

CMD_RUN:
    LOAD R0, PARSE_FILE
    TRAP 15
    CMP R3, 9
    JZ RUN_USAGE
    CMP R3, 8
    JZ RUN_NOTFOUND
    CMP R2, 1
    JZ RUN_VALID
RUN_USAGE:
    LOAD R1, 23
    TRAP 10
    JMP SHELL
RUN_NOTFOUND:
    LOAD R1, 24
    TRAP 10
    JMP SHELL
RUN_VALID:
    TRAP 12
    JMP SHELL

CMD_EXIT:
    LOAD R0, EAT_LINE
    TRAP 15
    CMP R2, 1
    JZ EXIT_NOW
    LOAD R1, 21
    TRAP 10
    JMP SHELL
EXIT_NOW:
    LOAD R1, 15
    TRAP 10
    TRAP 0

CMD_MATMUL:
    LOAD R0, 0
    JMP XPU_MODE
CMD_GPUMATMUL:
    LOAD R0, 1
XPU_MODE:
    TRAP 27                 ; XPU_SET_MODE 0 NPU4 / 1 GPU4
XPU_START:
    LOAD R0, EAT_LINE
    TRAP 15
    CMP R2, 1
    JZ XPU_RUN
    JMP SHELL
XPU_RUN:
    TRAP 30                 ; PUT_XPU_HEADER
    LOAD R1, 15
    LOAD R2, 4
XPU_WLOOP:
    TRAP 18
    ADD R2, 1
    CMP R2, 8
    JZ XPU_ASTART
    JMP XPU_WLOOP
XPU_ASTART:
    LOAD R2, 0
XPU_ALOOP:
    TRAP 19
    ADD R2, 1
    CMP R2, 4
    JZ XPU_EXEC
    JMP XPU_ALOOP
XPU_EXEC:
    TRAP 20
    CMP R1, 0
    JZ XPU_ROWS
    JMP SHELL
XPU_ROWS:
    LOAD R3, 0
XPU_OUT:
    TRAP 21
    TRAP 22
    ADD R3, 1
    CMP R3, 4
    JZ SHELL
    JMP XPU_OUT
