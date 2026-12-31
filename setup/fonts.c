// The two fonts (SIL Open Font License, see fonts/), put into the program as they are.
#ifdef _WIN32
#define SECTION ".section .rdata,\"dr\"\n"
#define SYM(n) #n
#elif defined(__APPLE__)
#define SECTION ".section __TEXT,__const\n"
#define SYM(n) "_" #n                                  /* (Mach-O's names have an underscore in front) */
#else
#define SECTION ".section .rodata\n"
#define SYM(n) #n
#endif
__asm__(SECTION
        ".globl " SYM(setup_serif) ", " SYM(setup_sans) "\n"
        ".balign 16\n" SYM(setup_serif) ": .incbin \"fonts/CormorantSC-SemiBold.ttf\"\n"
        ".balign 16\n" SYM(setup_sans) ": .incbin \"fonts/Jura-SemiBold.ttf\"\n"
        ".text\n");
