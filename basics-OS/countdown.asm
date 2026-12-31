PRINT R0    ;   'Print current count'
CMP R0, 0   ;   'Is R0 == 0?'
JZ 6        ;   'If yes, jump to index 6 to HALT'
SUB R0, 1   ;   'R0 = R0 - 1'
JMP 0       ;   'Jump back to loop start at index 0'
HALT