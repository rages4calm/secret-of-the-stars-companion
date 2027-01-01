/* Start the CPython bundled with the Windows package. Its folder is setup/bin, and the standard library is beside it in
 * setup/pyhome, so a Python the player has installed is neither needed nor used.
 */
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <windows.h>

PyMODINIT_FUNC PyInit__sots_digest_snapshot(void);

int wmain(int argc, wchar_t **argv) {
    static wchar_t program[32768], home[32768];
    DWORD length = GetModuleFileNameW(NULL, program, 32760);
    if (length == 0 || length >= 32760) return 2;
    wcscpy(home, program);
    for (int level = 0; level < 2; ++level) {
        wchar_t *slash = wcsrchr(home, L'\\');
        if (!slash) return 2;
        *slash = 0;
    }
    wcscat(home, L"\\pyhome");
    if (PyImport_AppendInittab("_sots_digest_snapshot", PyInit__sots_digest_snapshot) != 0) return 2;

    /* UTF-8 whatever the system's language is: paths and progress lines may hold any letter. */
    PyPreConfig before;
    PyPreConfig_InitPythonConfig(&before);
    before.utf8_mode = 1;
    PyStatus status = Py_PreInitialize(&before);
    if (PyStatus_Exception(status)) Py_ExitStatusException(status);

    PyConfig config;
    PyConfig_InitPythonConfig(&config);
    config.write_bytecode = 0;
    config.buffered_stdio = 0;
    status = PyConfig_SetString(&config, &config.home, home);
    if (!PyStatus_Exception(status)) status = PyConfig_SetString(&config, &config.program_name, program);
    if (!PyStatus_Exception(status)) status = PyConfig_SetString(&config, &config.executable, program);
    if (!PyStatus_Exception(status)) status = PyConfig_SetArgv(&config, argc, argv);
    if (!PyStatus_Exception(status)) status = Py_InitializeFromConfig(&config);
    PyConfig_Clear(&config);
    if (PyStatus_Exception(status)) Py_ExitStatusException(status);
    return Py_RunMain();
}
