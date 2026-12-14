// License: GPLv3
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <windows.h>
#include <shellapi.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static void
strip_last_path_component(wchar_t *path) {
    size_t len = wcslen(path);
    while (len > 0 && (path[len - 1] == L'\\' || path[len - 1] == L'/')) {
        path[--len] = 0;
    }
    while (len > 0 && path[len - 1] != L'\\' && path[len - 1] != L'/') {
        path[--len] = 0;
    }
    while (len > 1 && (path[len - 1] == L'\\' || path[len - 1] == L'/')) {
        path[--len] = 0;
    }
}

static bool
path_exists(const wchar_t *path) {
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static bool
setup_kitty_runtime(const wchar_t *exe_dir, const wchar_t *repo_root, bool from_source) {
    // Register DLL search directory (exe_dir for portable bundle, libpython dir for source)
    wchar_t dll_dir[4096] = {0};
    if (!from_source) {
        wcscpy(dll_dir, exe_dir);
    } else {
        wchar_t py_dll[64] = {0};
        swprintf(py_dll, 64, L"libpython%d.%d.dll", PY_MAJOR_VERSION, PY_MINOR_VERSION);
        HMODULE py_mod = GetModuleHandleW(py_dll);
        if (py_mod) {
            DWORD n = GetModuleFileNameW(py_mod, dll_dir, (DWORD)(sizeof(dll_dir) / sizeof(dll_dir[0]) - 1));
            if (n > 0 && n < sizeof(dll_dir) / sizeof(dll_dir[0]) - 1) {
                strip_last_path_component(dll_dir);
            } else {
                dll_dir[0] = 0;
            }
        }
    }
    if (dll_dir[0]) {
        SetDllDirectoryW(dll_dir);
        PyObject *os_mod = PyImport_ImportModule("os");
        if (os_mod) {
            PyObject *add_fn = PyObject_GetAttrString(os_mod, "add_dll_directory");
            Py_DECREF(os_mod);
            if (add_fn) {
                PyObject *dir_s = PyUnicode_FromWideChar(dll_dir, -1);
                if (dir_s) {
                    PyObject *cookie = PyObject_CallOneArg(add_fn, dir_s);
                    if (cookie) {
                        PySys_SetObject("_kitty_win32_dll_dir", cookie);
                        Py_DECREF(cookie);
                    } else {
                        PyErr_Clear();
                    }
                    Py_DECREF(dir_s);
                }
                Py_DECREF(add_fn);
            }
        }
    }

    PyObject *sys_path = PySys_GetObject("path");
    if (!sys_path || !PyList_Check(sys_path)) return false;

    PyObject *root_str = PyUnicode_FromWideChar(repo_root, -1);
    if (!root_str) return false;
    int rc = PyList_Insert(sys_path, 0, root_str);
    Py_DECREF(root_str);
    if (rc != 0) return false;

    PyObject *run_data = PyDict_New();
    if (!run_data) return false;

    PyObject *dir_obj = PyUnicode_FromWideChar(exe_dir, -1);
    if (!dir_obj) {
        Py_DECREF(run_data);
        return false;
    }
    PyDict_SetItemString(run_data, "bundle_exe_dir", dir_obj);
    Py_DECREF(dir_obj);

    PyDict_SetItemString(run_data, "from_source", from_source ? Py_True : Py_False);
    PyDict_SetItemString(run_data, "launched_by_launch_services", Py_False);
    PyDict_SetItemString(run_data, "is_quick_access_terminal_app", Py_False);

    rc = PySys_SetObject("kitty_run_data", run_data);
    Py_DECREF(run_data);
    return rc == 0;
}

static void
attach_parent_console_if_needed(void) {
    // Preserve piped/redirected stdout/stderr (e.g. `kitty.exe --version` in scripts/CI).
    // When launched interactively from a terminal without redirection, attach to
    // the parent console so CLI flags like --version / --help print cleanly.
    // When double-clicked from Explorer / Start Menu, AttachConsole returns FALSE
    // and no extra console window is created.
    HANDLE h_in = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE h_out = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE h_err = GetStdHandle(STD_ERROR_HANDLE);
    bool in_valid = (h_in && h_in != INVALID_HANDLE_VALUE && GetFileType(h_in) != FILE_TYPE_UNKNOWN);
    bool out_valid = (h_out && h_out != INVALID_HANDLE_VALUE && GetFileType(h_out) != FILE_TYPE_UNKNOWN);
    bool err_valid = (h_err && h_err != INVALID_HANDLE_VALUE && GetFileType(h_err) != FILE_TYPE_UNKNOWN);
    if (!in_valid || !out_valid || !err_valid) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            if (!in_valid) (void)freopen("CONIN$", "r", stdin);
            if (!out_valid) (void)freopen("CONOUT$", "w", stdout);
            if (!err_valid) (void)freopen("CONOUT$", "w", stderr);
        } else {
            // GUI launch from Explorer / Start Menu with no parent console:
            // bind unbound std streams to NUL so Python initializes real
            // sys.stdin / sys.stdout / sys.stderr objects (never None),
            // preventing AttributeError on sys.stdout.isatty() etc.
            if (!in_valid) (void)freopen("NUL", "r", stdin);
            if (!out_valid) (void)freopen("NUL", "w", stdout);
            if (!err_valid) (void)freopen("NUL", "w", stderr);
        }
    }
}

int
main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    attach_parent_console_if_needed();

    wchar_t exe_path[4096] = {0};
    DWORD n = GetModuleFileNameW(NULL, exe_path, (DWORD)(sizeof(exe_path) / sizeof(exe_path[0]) - 1));
    if (n == 0 || n >= sizeof(exe_path) / sizeof(exe_path[0]) - 1) {
        fprintf(stderr, "kitty: failed to resolve executable path\n");
        return 1;
    }

    wchar_t exe_dir[4096] = {0};
    wcscpy(exe_dir, exe_path);
    strip_last_path_component(exe_dir);

    // Detect portable bundle layout (kitty/entry_points.py next to kitty.exe)
    // vs source checkout layout (kitty/launcher/kitty.exe -> repo root is ../..)
    wchar_t probe[4096] = {0};
    swprintf(probe, sizeof(probe) / sizeof(probe[0]), L"%ls\\kitty\\entry_points.py", exe_dir);
    bool is_bundle = path_exists(probe);

    wchar_t repo_root[4096] = {0};
    wcscpy(repo_root, exe_dir);
    if (!is_bundle) {
        strip_last_path_component(repo_root);
        strip_last_path_component(repo_root);
    } else {
        // Point Fontconfig to bundled etc/fonts/fonts.conf if present
        wchar_t fc_conf[4096] = {0};
        swprintf(fc_conf, sizeof(fc_conf) / sizeof(fc_conf[0]), L"%ls\\etc\\fonts\\fonts.conf", exe_dir);
        if (path_exists(fc_conf)) {
            SetEnvironmentVariableW(L"FONTCONFIG_FILE", fc_conf);
            wchar_t fc_dir[4096] = {0};
            swprintf(fc_dir, sizeof(fc_dir) / sizeof(fc_dir[0]), L"%ls\\etc\\fonts", exe_dir);
            SetEnvironmentVariableW(L"FONTCONFIG_PATH", fc_dir);
        }
    }

    int wargc = 0;
    LPWSTR *wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
    if (!wargv) {
        fprintf(stderr, "kitty: CommandLineToArgvW failed\n");
        return 1;
    }

    PyPreConfig preconfig;
    PyPreConfig_InitPythonConfig(&preconfig);
    preconfig.utf8_mode = 1;
    PyStatus status = Py_PreInitialize(&preconfig);
    if (PyStatus_Exception(status)) {
        LocalFree(wargv);
        Py_ExitStatusException(status);
    }

    PyConfig config;
    PyConfig_InitPythonConfig(&config);
    config.parse_argv = 0;
    if (is_bundle) {
        wchar_t py_stdlib[4096] = {0};
        swprintf(py_stdlib, sizeof(py_stdlib) / sizeof(py_stdlib[0]), L"%ls\\lib\\python%d.%d", exe_dir, PY_MAJOR_VERSION, PY_MINOR_VERSION);
        if (path_exists(py_stdlib)) {
            config.isolated = 1;
            config.use_environment = 0;
            PyConfig_SetString(&config, &config.home, exe_dir);
            config.module_search_paths_set = 1;
            PyWideStringList_Append(&config.module_search_paths, repo_root);
            PyWideStringList_Append(&config.module_search_paths, py_stdlib);
            wchar_t py_dynload[4096] = {0};
            swprintf(py_dynload, sizeof(py_dynload) / sizeof(py_dynload[0]), L"%ls\\lib-dynload", py_stdlib);
            PyWideStringList_Append(&config.module_search_paths, py_dynload);
        }
    }
    status = PyConfig_SetArgv(&config, wargc, wargv);
    LocalFree(wargv);
    if (PyStatus_Exception(status)) {
        PyConfig_Clear(&config);
        Py_ExitStatusException(status);
    }

    status = Py_InitializeFromConfig(&config);
    PyConfig_Clear(&config);
    if (PyStatus_Exception(status)) {
        Py_ExitStatusException(status);
    }

    int exit_code = 0;
    if (!setup_kitty_runtime(exe_dir, repo_root, !is_bundle)) {
        PyErr_Print();
        exit_code = 1;
    } else {
        PyObject *mod = PyImport_ImportModule("kitty.entry_points");
        if (!mod) {
            PyErr_Print();
            exit_code = 1;
        } else {
            PyObject *fn = PyObject_GetAttrString(mod, "main");
            Py_DECREF(mod);
            if (!fn) {
                PyErr_Print();
                exit_code = 1;
            } else {
                PyObject *res = PyObject_CallNoArgs(fn);
                Py_DECREF(fn);
                if (!res) {
                    if (PyErr_ExceptionMatches(PyExc_SystemExit)) {
                        PyObject *exc = PyErr_GetRaisedException();
                        PyObject *code_obj = exc ? PyObject_GetAttrString(exc, "code") : NULL;
                        if (code_obj) {
                            if (code_obj == Py_None) {
                                exit_code = 0;
                            } else if (PyLong_Check(code_obj)) {
                                exit_code = (int)PyLong_AsLong(code_obj);
                            } else {
                                PyObject *s = PyObject_Str(code_obj);
                                if (s) {
                                    const char *msg = PyUnicode_AsUTF8(s);
                                    if (msg) fprintf(stderr, "%s\n", msg);
                                    Py_DECREF(s);
                                }
                                exit_code = 1;
                            }
                            Py_DECREF(code_obj);
                        }
                        Py_XDECREF(exc);
                    } else {
                        PyErr_Print();
                        exit_code = 1;
                    }
                } else {
                    Py_DECREF(res);
                }
            }
        }
    }

    if (Py_FinalizeEx() < 0 && exit_code == 0) exit_code = 1;
    return exit_code;
}
