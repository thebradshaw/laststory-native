// SETUP's music (music/setup.ogg, made by music/make-music.py), put into the program as it is, and its decoder.
#ifdef _WIN32
#define SECTION ".section .rdata,\"dr\"\n"
#else
#define SECTION ".section .rodata\n"
#endif
__asm__(SECTION
        ".globl setup_music, setup_music_end\n"
        ".balign 16\nsetup_music: .incbin \"music/setup.ogg\"\n"
        "setup_music_end:\n"
        ".text\n");
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
