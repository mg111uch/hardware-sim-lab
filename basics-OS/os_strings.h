#ifndef OHL_OS_STRINGS_H
#define OHL_OS_STRINGS_H

/* Guest OS text stored in disk.img blocks 4..11 (2 ASCII chars per 16-bit word,
 * 32-word slots, up to 32 string ids). BIOS PUT_STR (TRAP 10) streams these
 * strings from disk to the display; no OS messages are hardcoded in C. */
static const char *const OHL_OS_STRINGS[] = {
    "\nos> ",                                    /* 0  shell prompt */
    "\nAvailable commands:\n",                   /* 1  HELP header */
    "  HELP          Show commands\n",           /* 2  */
    "  LS            List files\n",              /* 3  */
    "  RUN filename  Execute program\n",         /* 4  */
    "  CAT filename  Display file as hex\n",     /* 5  */
    "  EXIT          Shutdown OS\n",             /* 6  */
    "\n[FS DIRECTORY - FILES ON DISK]:\n",       /* 7  LS header */
    "  - ",                                      /* 8  LS name prefix */
    ", Size: ",                                  /* 9  LS size label */
    " words)\n",                                 /* 10 LS line end */
    "\n",                                        /* 11 newline */
    " (Block: ",                                 /* 12 LS block label */
    "\n[HEX DUMP: PROG]\n",                      /* 13 CAT PROG header */
    "\n[HEX DUMP: TXT]\n",                       /* 14 CAT TXT header */
    "Shutting down MCS...\n",                    /* 15 EXIT message */
    "OS BOOTED!\n",                              /* 16 boot banner */
    "Unknown command\n",                         /* 17 unknown command */
    "Type help for available commands.\n",       /* 18 */
    "Usage: help\n",                             /* 19 */
    "Usage: ls\n",                               /* 20 */
    "Usage: exit\n",                             /* 21 */
    "Usage: cat filename\n",                     /* 22 */
    "Usage: run filename\n",                     /* 23 */
    "File not found: PROG\n",                    /* 24 */
    "File not found: TXT\n",                     /* 25 */
    "\n[INT4 NPU4 4x4 MATMUL]:\n",               /* 26 */
    "NPU4 not present\n",                        /* 27 */
    "\n[GPU4 SIMT 4x4 MATMUL]:\n",               /* 28 */
    "GPU4 not present\n",                        /* 29 */
};
#define OHL_OS_STRING_COUNT ((int)(sizeof(OHL_OS_STRINGS) / sizeof(OHL_OS_STRINGS[0])))
#define OHL_OS_STRING_BLOCK 4
#define OHL_OS_STRING_SLOT_WORDS 32
#define OHL_OS_CODE_BLOCK 12
#define OHL_OS_CODE_WORDS 256

#endif
