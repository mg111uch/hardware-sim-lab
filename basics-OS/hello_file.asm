LOAD R0, 72   ; 'H'
TRAP 1
LOAD R0, 73   ; 'I'
TRAP 1
LOAD R0, 33   ; '!'
TRAP 1
LOAD R0, 10   ; '\n'
TRAP 1        ; 'OS Service: Print char'  
TRAP 0        ; 'OS Service: Exit'