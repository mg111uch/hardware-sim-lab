; Stage 4 boot kernel (4 words): print "OS BOOTED!\n" from guest string 16,
; then enter the guest shell at TRAP 7.
LOAD R1, 16
TRAP 10
TRAP 7
HALT
