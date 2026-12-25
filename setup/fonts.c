// The two fonts (SIL Open Font License, see fonts/), put into the program as they are.
#ifdef _WIN32
#define SECTION ".section .rdata,\"dr\"\n"
#else
#define SECTION ".section .rodata\n"
#endif
__asm__(SECTION
        ".globl setup_serif, setup_sans\n"
        ".balign 16\nsetup_serif: .incbin \"fonts/CormorantSC-SemiBold.ttf\"\n"
        ".balign 16\nsetup_sans: .incbin \"fonts/Jura-SemiBold.ttf\"\n"
        ".text\n");
