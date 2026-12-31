// SETUP's music (music/setup.ogg, made by music/make-music.py), put into the program as it is, and its decoder.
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
        ".globl " SYM(setup_music) ", " SYM(setup_music_end) "\n"
        ".balign 16\n" SYM(setup_music) ": .incbin \"music/setup.ogg\"\n"
        SYM(setup_music_end) ":\n"
        ".text\n");
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
