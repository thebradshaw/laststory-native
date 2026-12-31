// PC twin of the phone check's processor test: the same work, one core at a time, so the
// Pixel's numbers can be set beside the ROG Ally's. Windows: pcbench.exe, results in the window
// and in pcbench.txt beside it.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
static double now_s(void) {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / f.QuadPart;
}
#include "bench.h"
int main(void) {
    FILE* log = fopen("pcbench.txt", "w");
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    char cpu[128] = "?";
    DWORD sz = sizeof cpu;
    RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString",
                 RRF_RT_REG_SZ, NULL, cpu, &sz);
    g_arena = calloc(1, ARENA);
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    printf("Last Story phone check, PC twin\n%s, %lu logical cores\n", cpu, si.dwNumberOfProcessors);
    if (log) fprintf(log, "Last Story phone check, PC twin\n%s, %lu logical cores\n", cpu, si.dwNumberOfProcessors);
    double best = 0;
    int n = si.dwNumberOfProcessors > 64 ? 64 : (int)si.dwNumberOfProcessors;
    for (int i = 0; i < n; i++) {
        SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)1 << i);
        bench(0.3);
        double s = bench(1.5);
        if (s > best) best = s;
        printf("core %2d: %.0f rounds/ms\n", i, s);
        if (log) fprintf(log, "core %2d: %.0f rounds/ms\n", i, s);
    }
    printf("Best core: %.0f rounds/ms\nSaved in pcbench.txt. Press Enter to close.\n", best);
    if (log) { fprintf(log, "Best core: %.0f rounds/ms\n", best); fclose(log); }
    getchar();
    return 0;
}
