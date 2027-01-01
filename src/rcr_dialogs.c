/* The launcher's four file dialogs for Windows, straight from the system's own
 * calls. They stand in for the bundled tinyfiledialogs.c, which also carries
 * code to run cmd and PowerShell that this program never needs. Text is UTF-8. */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <commdlg.h>
#include <objbase.h>
#include <shlobj.h>
#include <string.h>

static char s_path[4096 * 3];

static wchar_t *wide(const char *text, wchar_t *out, int cap)
{
    out[0] = 0;
    if (text && !MultiByteToWideChar(CP_UTF8, 0, text, -1, out, cap)) out[0] = 0;
    return out;
}
static char *result(const wchar_t *path)
{
    return path[0] && WideCharToMultiByte(CP_UTF8, 0, path, -1, s_path, (int)sizeof s_path, NULL, NULL) ? s_path : NULL;
}
/* "label\0*.a;*.b\0\0" */
static const wchar_t *filter(wchar_t *out, size_t cap, int n, const char *const *patterns, const char *label)
{
    if (n <= 0 || !patterns) return NULL;
    wchar_t part[256]; size_t at;
    memset(out, 0, cap * sizeof *out);
    wide(label && *label ? label : patterns[0], out, 512);
    at = wcslen(out) + 1;
    for (int i = 0; i < n; ++i) {
        size_t len = wcslen(wide(patterns[i], part, 256));
        if (at + len + 4 > cap) break;
        if (i) out[at++] = L';';
        memcpy(out + at, part, len * sizeof *out); at += len;
    }
    return out;
}
static char *pick(int save, const char *title, int n, const char *const *patterns, const char *label)
{
    static wchar_t path[4096], types[2048], head[512];
    OPENFILENAMEW o = { sizeof o };
    path[0] = 0;
    o.hwndOwner = GetActiveWindow();
    o.lpstrFilter = filter(types, 2048, n, patterns, label);
    o.lpstrFile = path; o.nMaxFile = 4096;
    o.lpstrTitle = wide(title, head, 512);
    o.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_HIDEREADONLY |
              (save ? OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST : OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST);
    return (save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o)) ? result(path) : NULL;
}

char *tinyfd_openFileDialog(char const *title, char const *start, int n, char const *const *patterns,
                            char const *label, int several)
{
    (void)start; (void)several;
    return pick(0, title, n, patterns, label);
}
char *tinyfd_saveFileDialog(char const *title, char const *start, int n, char const *const *patterns,
                            char const *label)
{
    (void)start;
    return pick(1, title, n, patterns, label);
}
char *tinyfd_selectFolderDialog(char const *title, char const *start)
{
    wchar_t head[512], path[MAX_PATH] = L"";
    BROWSEINFOW b = { 0 };
    (void)start;
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    b.hwndOwner = GetActiveWindow();
    b.lpszTitle = wide(title, head, 512);
    b.ulFlags = BIF_RETURNONLYFSDIRS | (com == RPC_E_CHANGED_MODE ? 0 : BIF_USENEWUI);
    LPITEMIDLIST id = SHBrowseForFolderW(&b);
    if (id) { if (!SHGetPathFromIDListW(id, path)) path[0] = 0; CoTaskMemFree(id); }
    if (SUCCEEDED(com)) CoUninitialize();
    return result(path);
}
int tinyfd_messageBox(char const *title, char const *text, char const *type, char const *icon, int button)
{
    wchar_t head[512], body[2048];
    (void)type; (void)button; /* the launcher only uses "ok" */
    MessageBoxW(GetActiveWindow(), wide(text, body, 2048), wide(title, head, 512),
                MB_OK | (icon && !strcmp(icon, "error") ? MB_ICONERROR : MB_ICONWARNING));
    return 1;
}
