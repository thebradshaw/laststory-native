// SPDX-License-Identifier: GPL-3.0-only
// Android 0.44, 2026-12-29. Run one WiiKit translation and exit.
// The launcher extracts only APK-supplied tools into a private working directory.
// The three arguments point to data, never to module or script search paths.
#include <stdint.h>
#include <stdio.h>

// Public CPython 3.14 initialization API. These declarations keep the cross-build
// independent of host Python headers and avoid mirroring any PyConfig layout.
// The host smoke test also includes Python.h to check the ABI declarations.
typedef struct PyInitConfig PyInitConfig;
typedef struct _object PyObject;
extern PyInitConfig *PyInitConfig_Create(void);
extern void PyInitConfig_Free(PyInitConfig *);
extern int PyInitConfig_SetInt(PyInitConfig *, const char *, int64_t);
extern int PyInitConfig_SetStr(PyInitConfig *, const char *, const char *);
extern int PyInitConfig_SetStrList(PyInitConfig *, const char *, size_t, char *const *);
extern int PyInitConfig_AddModule(PyInitConfig *, const char *, PyObject *(*)(void));
extern int PyInitConfig_GetError(PyInitConfig *, const char **);
extern int Py_InitializeFromInitConfig(PyInitConfig *);
extern int Py_RunMain(void);
extern PyObject *PyInit__struct(void);
extern PyObject *PyInit__bisect(void);
extern PyObject *PyInit_zlib(void);

int main(int argc, char **argv) {
    if (argc != 4) {
        fputs("Expected paths to main.dol, LastWorld.sel and the output directory\n", stderr);
        return 2;
    }

    // PyInitConfig_Create starts in isolated mode. Force the two APK paths and
    // disable site packages, bytecode writes and user-provided interpreter flags.
    PyInitConfig *config = PyInitConfig_Create();
    if (!config) {
        fputs("Could not allocate the Python configuration\n", stderr);
        return 1;
    }
    char *paths[] = {"python314.zip", "."};
    if (PyInitConfig_AddModule(config, "_struct", PyInit__struct) < 0 ||
        PyInitConfig_AddModule(config, "_bisect", PyInit__bisect) < 0 ||
        PyInitConfig_AddModule(config, "zlib", PyInit_zlib) < 0 ||
        PyInitConfig_SetInt(config, "parse_argv", 0) < 0 ||
        PyInitConfig_SetInt(config, "pathconfig_warnings", 0) < 0 ||
        PyInitConfig_SetInt(config, "site_import", 0) < 0 ||
        PyInitConfig_SetInt(config, "write_bytecode", 0) < 0 ||
        PyInitConfig_SetInt(config, "buffered_stdio", 0) < 0 ||
        PyInitConfig_SetStrList(config, "module_search_paths", 2, paths) < 0 ||
        PyInitConfig_SetStrList(config, "argv", (size_t)argc, argv) < 0 ||
        PyInitConfig_SetStr(config, "run_filename", "translate.py") < 0 ||
        Py_InitializeFromInitConfig(config) < 0) {
        const char *error = NULL;
        PyInitConfig_GetError(config, &error);
        fprintf(stderr, "WiiKit Python startup failed. %s\n", error ? error : "Unknown error");
        PyInitConfig_Free(config);
        return 1;
    }
    PyInitConfig_Free(config);
    return Py_RunMain();
}
