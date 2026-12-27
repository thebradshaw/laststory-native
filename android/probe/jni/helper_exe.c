// A tiny program shipped as lib/arm64-v8a/libprobeexe.so. Stands in for the compiler:
// the phone check starts it the way the app would start clang.
#include <stdio.h>
int main(int argc, char** argv) { printf("helper ran with %d args\n", argc); return 7; }
