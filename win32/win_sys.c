#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <direct.h>
#include <errno.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "compat_inc/dlfcn.h"
#include "compat_inc/sys/statvfs.h"
#include "compat_inc/sys/file.h"

/* Hint hybrid-GPU drivers (NVIDIA Optimus / AMD PowerXpress) to run on dGPU. */
#ifdef _WIN32
__declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
#endif

/* ---- dlfcn -------------------------------------------------------------- */
static _Thread_local char g_dl_err[256];

static void set_dl_err_win32(DWORD err) {
  if (!err) { g_dl_err[0] = 0; return; }
  DWORD n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                           NULL, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                           g_dl_err, (DWORD)sizeof g_dl_err - 1, NULL);
  while (n > 0 && (g_dl_err[n - 1] == '\r' || g_dl_err[n - 1] == '\n')) n--;
  g_dl_err[n] = 0;
}

void *dlopen(const char *filename, int flag) {
  (void)flag;
  g_dl_err[0] = 0;
  if (!filename) return (void *)GetModuleHandleA(NULL);
  HMODULE mod = LoadLibraryA(filename);
  if (!mod) set_dl_err_win32(GetLastError());
  return (void *)mod;
}

void *dlsym(void *handle, const char *symbol) {
  g_dl_err[0] = 0;
  if (!handle || !symbol || handle == RTLD_NEXT) {
    snprintf(g_dl_err, sizeof g_dl_err, "invalid handle or symbol");
    return NULL;
  }
  FARPROC fn = GetProcAddress((HMODULE)handle, symbol);
  if (!fn) set_dl_err_win32(GetLastError());
  return (void *)(uintptr_t)fn;
}

int dlclose(void *handle) {
  if (!handle || handle == RTLD_NEXT) return 0;
  if (handle == (void *)GetModuleHandleA(NULL)) return 0;
  return FreeLibrary((HMODULE)handle) ? 0 : -1;
}

const char *dlerror(void) {
  if (!g_dl_err[0]) return NULL;
  return g_dl_err;
}

/* ---- filesystem / sync / mkdir / rename --------------------------------- */
int nv_win_rename(const char *oldpath, const char *newpath) {
  if (!oldpath || !newpath) { errno = EINVAL; return -1; }
  if (MoveFileExA(oldpath, newpath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    return 0;
  DWORD e = GetLastError();
  if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) errno = ENOENT;
  else if (e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION) errno = EACCES;
  else errno = EIO;
  return -1;
}

int nv_win_fsync(int fd) {
  if (fd < 0) { errno = EBADF; return -1; }
  return _commit(fd);
}

int nv_win_mkdir(const char *path, int mode) {
  char buf[1024];
  size_t len;
  (void)mode;
  if (!path || !*path) { errno = EINVAL; return -1; }
  snprintf(buf, sizeof buf, "%s", path);
  len = strlen(buf);
  while (len > 1 && (buf[len - 1] == '/' || buf[len - 1] == '\\')) {
    if (len == 3 && buf[1] == ':') break;
    buf[--len] = 0;
  }
  return _mkdir(buf);
}

int statvfs(const char *path, struct statvfs *buf) {
  ULARGE_INTEGER avail, total, free_bytes;
  char dir[1024];
  if (!path || !*path || !buf) { errno = EINVAL; return -1; }
  snprintf(dir, sizeof dir, "%s", path);
  DWORD attr = GetFileAttributesA(dir);
  if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
    char *s1 = strrchr(dir, '/'), *s2 = strrchr(dir, '\\');
    char *sep = (s1 && s2) ? (s1 > s2 ? s1 : s2) : (s1 ? s1 : s2);
    if (sep && sep > dir) *sep = 0;
  }
  if (!GetDiskFreeSpaceExA(dir, &avail, &total, &free_bytes)) {
    errno = ENOENT;
    return -1;
  }
  memset(buf, 0, sizeof *buf);
  buf->f_bsize = 4096;
  buf->f_frsize = 4096;
  buf->f_blocks = total.QuadPart / 4096ULL;
  buf->f_bfree = free_bytes.QuadPart / 4096ULL;
  buf->f_bavail = avail.QuadPart / 4096ULL;
  return 0;
}

int flock(int fd, int operation) {
  HANDLE h = (HANDLE)_get_osfhandle(fd);
  OVERLAPPED ov;
  if (h == INVALID_HANDLE_VALUE) { errno = EBADF; return -1; }
  memset(&ov, 0, sizeof ov);
  if (operation & LOCK_UN) {
    if (!UnlockFileEx(h, 0, MAXDWORD, MAXDWORD, &ov)) {
      DWORD e = GetLastError();
      if (e != ERROR_NOT_LOCKED) { errno = EIO; return -1; }
    }
    return 0;
  }
  DWORD flags = 0;
  if (operation & LOCK_EX) flags |= LOCKFILE_EXCLUSIVE_LOCK;
  if (operation & LOCK_NB) flags |= LOCKFILE_FAIL_IMMEDIATELY;
  if (!LockFileEx(h, flags, 0, MAXDWORD, MAXDWORD, &ov)) {
    DWORD e = GetLastError();
    errno = (e == ERROR_LOCK_VIOLATION) ? EWOULDBLOCK : EIO;
    return -1;
  }
  return 0;
}

/* ---- networking / device id --------------------------------------------- */
static volatile LONG g_wsa_ready = 0;

static void ensure_wsa(void) {
  if (InterlockedCompareExchange(&g_wsa_ready, 0, 0) == 2) return;
  if (InterlockedCompareExchange(&g_wsa_ready, 1, 0) == 0) {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    InterlockedExchange(&g_wsa_ready, 2);
  } else {
    while (InterlockedCompareExchange(&g_wsa_ready, 0, 0) != 2) Sleep(1);
  }
}

uint32_t nv_win_ntohl(uint32_t netlong) {
  return ((netlong & 0x000000ffu) << 24) |
         ((netlong & 0x0000ff00u) << 8)  |
         ((netlong & 0x00ff0000u) >> 8)  |
         ((netlong & 0xff000000u) >> 24);
}

int nv_win_inet_pton(int af, const char *src, void *dst) {
  ensure_wsa();
  return InetPtonA(af, src, dst);
}

int nv_win_tls_wait(int fd, int escrever, int ms) {
  if (fd < 0) return -1;
  ensure_wsa();
  WSAPOLLFD pfd;
  pfd.fd = (SOCKET)(uintptr_t)fd;
  pfd.events = escrever ? POLLOUT : POLLIN;
  pfd.revents = 0;
  return WSAPoll(&pfd, 1, ms);
}

char *nv_win_realpath(const char *path, char *resolved) {
  if (!path || !*path) { errno = EINVAL; return NULL; }
  if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) { errno = ENOENT; return NULL; }
  return _fullpath(resolved, path, MAX_PATH);
}

int nv_win_device_id(char *dst, size_t tam) {
  HKEY hk = NULL;
  DWORD sz;
  if (!dst || tam == 0) return 0;
  dst[0] = 0;
  if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography",
                    0, KEY_READ | KEY_WOW64_64KEY, &hk) == ERROR_SUCCESS) {
    sz = (DWORD)tam;
    if (RegQueryValueExA(hk, "MachineGuid", NULL, NULL, (LPBYTE)dst, &sz) == ERROR_SUCCESS && dst[0]) {
      RegCloseKey(hk);
      return 1;
    }
    RegCloseKey(hk);
  }
  sz = (DWORD)tam;
  if (GetComputerNameA(dst, &sz) && dst[0]) return 1;
  return 0;
}

/* ---- external media player discovery & launch --------------------------- */
typedef struct {
  const char *pkg;
  const char *nome;
} WinPlayerInfo;

static int file_exists(const char *path) {
  DWORD a = path && *path ? GetFileAttributesA(path) : INVALID_FILE_ATTRIBUTES;
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static int find_in_path_or_list(const char *exe, const char *const *candidates, char *out, size_t out_sz) {
  if (candidates) {
    for (int i = 0; candidates[i]; i++) {
      char exp[MAX_PATH];
      if (ExpandEnvironmentStringsA(candidates[i], exp, (DWORD)sizeof exp) > 0 && file_exists(exp)) {
        snprintf(out, out_sz, "%s", exp);
        return 1;
      }
    }
  }
  if (exe && *exe) {
    if (SearchPathA(NULL, exe, NULL, (DWORD)out_sz, out, NULL) > 0 && file_exists(out))
      return 1;
  }
  return 0;
}

static int find_vlc_exe(char *out, size_t out_sz) {
  const char *env = getenv("NUVIO_VLC_PATH");
  if (env && file_exists(env)) { snprintf(out, out_sz, "%s", env); return 1; }
  HKEY hk = NULL;
  const char *regKeys[] = {
    "SOFTWARE\\VideoLAN\\VLC",
    "SOFTWARE\\WOW6432Node\\VideoLAN\\VLC",
    NULL
  };
  for (int i = 0; regKeys[i]; i++) {
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, regKeys[i], 0, KEY_READ, &hk) == ERROR_SUCCESS) {
      char dir[MAX_PATH];
      DWORD sz = sizeof dir;
      if (RegQueryValueExA(hk, "InstallDir", NULL, NULL, (LPBYTE)dir, &sz) == ERROR_SUCCESS && dir[0]) {
        size_t dlen = strlen(dir);
        while (dlen > 0 && (dir[dlen - 1] == '\\' || dir[dlen - 1] == '/')) dir[--dlen] = 0;
        snprintf(out, out_sz, "%s\\vlc.exe", dir);
        if (file_exists(out)) { RegCloseKey(hk); return 1; }
      }
      RegCloseKey(hk);
    }
  }
  static const char *const paths[] = {
    "%ProgramFiles%\\VideoLAN\\VLC\\vlc.exe",
    "%ProgramFiles(x86)%\\VideoLAN\\VLC\\vlc.exe",
    "%LOCALAPPDATA%\\Programs\\VideoLAN\\VLC\\vlc.exe",
    NULL
  };
  return find_in_path_or_list("vlc.exe", paths, out, out_sz);
}

static int find_mpv_exe(char *out, size_t out_sz) {
  const char *env = getenv("NUVIO_MPV_PATH");
  if (env && file_exists(env)) { snprintf(out, out_sz, "%s", env); return 1; }
  static const char *const paths[] = {
    "%LOCALAPPDATA%\\Programs\\mpv\\mpv.exe",
    "%ProgramFiles%\\mpv\\mpv.exe",
    "%USERPROFILE%\\scoop\\apps\\mpv\\current\\mpv.exe",
    NULL
  };
  return find_in_path_or_list("mpv.exe", paths, out, out_sz);
}

static int find_mpchc_exe(char *out, size_t out_sz) {
  static const char *const paths[] = {
    "%ProgramFiles%\\MPC-HC\\mpc-hc64.exe",
    "%ProgramFiles(x86)%\\MPC-HC\\mpc-hc.exe",
    "%ProgramFiles(x86)%\\K-Lite Codec Pack\\MPC-HC64\\mpc-hc64.exe",
    NULL
  };
  return find_in_path_or_list("mpc-hc64.exe", paths, out, out_sz);
}

static int find_potplayer_exe(char *out, size_t out_sz) {
  static const char *const paths[] = {
    "%ProgramFiles%\\DAUM\\PotPlayer\\PotPlayerMini64.exe",
    "%ProgramFiles(x86)%\\DAUM\\PotPlayer\\PotPlayerMini.exe",
    NULL
  };
  return find_in_path_or_list("PotPlayerMini64.exe", paths, out, out_sz);
}

static int resolve_player_exe(const char *pkg, char *exe, size_t exe_sz, const char **resolved_pkg) {
  const char *override = getenv("NUVIO_EXT_PLAYER");
  if (override && file_exists(override)) {
    snprintf(exe, exe_sz, "%s", override);
    if (resolved_pkg) {
      *resolved_pkg = strstr(override, "mpv") ? "mpv" :
                      strstr(override, "vlc") ? "vlc" : "custom";
    }
    return 1;
  }
  if (!pkg || !*pkg) {
    if (find_vlc_exe(exe, exe_sz)) { if (resolved_pkg) *resolved_pkg = "vlc"; return 1; }
    if (find_mpv_exe(exe, exe_sz)) { if (resolved_pkg) *resolved_pkg = "mpv"; return 1; }
    if (find_mpchc_exe(exe, exe_sz)) { if (resolved_pkg) *resolved_pkg = "mpc-hc"; return 1; }
    if (find_potplayer_exe(exe, exe_sz)) { if (resolved_pkg) *resolved_pkg = "potplayer"; return 1; }
    exe[0] = 0;
    if (resolved_pkg) *resolved_pkg = "default";
    return 1;
  }
  if (!strcmp(pkg, "vlc") && find_vlc_exe(exe, exe_sz)) {
    if (resolved_pkg) *resolved_pkg = "vlc";
    return 1;
  }
  if (!strcmp(pkg, "mpv") && find_mpv_exe(exe, exe_sz)) {
    if (resolved_pkg) *resolved_pkg = "mpv";
    return 1;
  }
  if (!strcmp(pkg, "mpc-hc") && find_mpchc_exe(exe, exe_sz)) {
    if (resolved_pkg) *resolved_pkg = "mpc-hc";
    return 1;
  }
  if (!strcmp(pkg, "potplayer") && find_potplayer_exe(exe, exe_sz)) {
    if (resolved_pkg) *resolved_pkg = "potplayer";
    return 1;
  }
  if (!strcmp(pkg, "default")) {
    exe[0] = 0;
    if (resolved_pkg) *resolved_pkg = "default";
    return 1;
  }
  if (file_exists(pkg)) {
    snprintf(exe, exe_sz, "%s", pkg);
    if (resolved_pkg) *resolved_pkg = "custom";
    return 1;
  }
  return 0;
}

static char g_custom_player[MAX_PATH];

void nv_win_extplayer_set_custom(const char *path) {
  if (!path || !*path) return;
  if (!strcmp(path, "vlc") || !strcmp(path, "mpv") ||
      !strcmp(path, "mpc-hc") || !strcmp(path, "potplayer") ||
      !strcmp(path, "default")) {
    return;
  }
  if (file_exists(path))
    snprintf(g_custom_player, sizeof g_custom_player, "%s", path);
}

int nv_win_extplayer_list(char *dst, size_t tam) {
  char exe[MAX_PATH];
  size_t w = 0;
  if (!dst || tam == 0) return 0;
  dst[0] = 0;
  if (find_vlc_exe(exe, sizeof exe))
    w += (size_t)snprintf(dst + w, w < tam ? tam - w : 0, "vlc\tVLC media player\n");
  if (find_mpv_exe(exe, sizeof exe))
    w += (size_t)snprintf(dst + w, w < tam ? tam - w : 0, "mpv\tmpv\n");
  if (find_mpchc_exe(exe, sizeof exe))
    w += (size_t)snprintf(dst + w, w < tam ? tam - w : 0, "mpc-hc\tMPC-HC\n");
  if (find_potplayer_exe(exe, sizeof exe))
    w += (size_t)snprintf(dst + w, w < tam ? tam - w : 0, "potplayer\tPotPlayer\n");
  if (g_custom_player[0] && file_exists(g_custom_player)) {
    const char *base = strrchr(g_custom_player, '\\');
    const char *slash = strrchr(g_custom_player, '/');
    if (slash && (!base || slash > base)) base = slash;
    base = base ? base + 1 : g_custom_player;
    w += (size_t)snprintf(dst + w, w < tam ? tam - w : 0, "%s\tCustom (%s)\n", g_custom_player, base);
  }
  if (w < tam)
    w += (size_t)snprintf(dst + w, tam - w, "default\tWindows Default\n");
  return 1;
}

static void append_quoted_arg(char *cmd, size_t cap, size_t *pos, const char *arg) {
  if (!arg || *pos + 4 >= cap) return;
  if (*pos > 0 && *pos + 1 < cap) cmd[(*pos)++] = ' ';
  cmd[(*pos)++] = '"';
  for (const char *p = arg; *p && *pos + 6 < cap; p++) {
    if (*p == '"') {
      cmd[(*pos)++] = '\\';
      cmd[(*pos)++] = '"';
    } else if (*p == '\\') {
      size_t bs = 0;
      while (p[bs] == '\\') bs++;
      if (p[bs] == '"' || p[bs] == '\0') {
        for (size_t j = 0; j < bs * 2 && *pos + 4 < cap; j++) cmd[(*pos)++] = '\\';
      } else {
        for (size_t j = 0; j < bs && *pos + 4 < cap; j++) cmd[(*pos)++] = '\\';
      }
      p += bs - 1;
    } else if (*p != '\r' && *p != '\n') {
      cmd[(*pos)++] = *p;
    }
  }
  if (*pos + 2 < cap) cmd[(*pos)++] = '"';
  cmd[*pos] = 0;
}

static int ci_starts_with(const char *s, const char *prefix) {
  while (*prefix) {
    if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return 0;
    s++; prefix++;
  }
  return 1;
}

static void extract_header_value(const char *cabs, const char *key, char *out, size_t out_sz) {
  size_t klen = strlen(key);
  out[0] = 0;
  if (!cabs || !*cabs) return;
  const char *p = cabs;
  while (*p) {
    const char *eol = p + strcspn(p, "\r\n");
    if ((size_t)(eol - p) > klen + 1 && ci_starts_with(p, key) && p[klen] == ':') {
      const char *v = p + klen + 1;
      while (v < eol && (*v == ' ' || *v == '\t')) v++;
      size_t n = (size_t)(eol - v);
      if (n >= out_sz) n = out_sz - 1;
      memcpy(out, v, n);
      out[n] = 0;
      return;
    }
    p = eol + strspn(eol, "\r\n");
  }
}

static void copy_text_to_clipboard(const char *text) {
  int wlen;
  HGLOBAL hMem;
  wchar_t *wbuf;
  if (!text || !*text) return;
  wlen = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
  if (wlen <= 0) return;
  hMem = GlobalAlloc(GMEM_MOVEABLE, (size_t)wlen * sizeof(wchar_t));
  if (!hMem) return;
  wbuf = (wchar_t *)GlobalLock(hMem);
  if (!wbuf) { GlobalFree(hMem); return; }
  MultiByteToWideChar(CP_UTF8, 0, text, -1, wbuf, wlen);
  GlobalUnlock(hMem);
  if (OpenClipboard(NULL)) {
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, hMem))
      GlobalFree(hMem);
    CloseClipboard();
  } else {
    GlobalFree(hMem);
  }
}

int nv_win_extplayer_open(const char *url, const char *titulo, const char *pkg, const char *cabecalhos) {
  char exe[MAX_PATH];
  const char *kind = "default";
  if (!url || !*url) return 0;
  if (!resolve_player_exe(pkg, exe, sizeof exe, &kind)) return 0;

  if (!strcmp(kind, "default") || !exe[0]) {
    INT_PTR r = (INT_PTR)ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
    return r > 32 ? 1 : 0;
  }

  char cmd[8192];
  size_t pos = 0;
  cmd[0] = 0;
  append_quoted_arg(cmd, sizeof cmd, &pos, exe);

  if (!strcmp(kind, "vlc")) {
    char ua[512], ref[1024], flag[1200];
    extract_header_value(cabecalhos, "User-Agent", ua, sizeof ua);
    extract_header_value(cabecalhos, "Referer", ref, sizeof ref);
    if (ua[0]) {
      snprintf(flag, sizeof flag, "--http-user-agent=%s", ua);
      append_quoted_arg(cmd, sizeof cmd, &pos, flag);
    }
    if (ref[0]) {
      snprintf(flag, sizeof flag, "--http-referrer=%s", ref);
      append_quoted_arg(cmd, sizeof cmd, &pos, flag);
    }
    if (titulo && *titulo) {
      snprintf(flag, sizeof flag, "--meta-title=%s", titulo);
      append_quoted_arg(cmd, sizeof cmd, &pos, flag);
    }
  } else if (!strcmp(kind, "mpv")) {
    char flag[1200];
    if (titulo && *titulo) {
      snprintf(flag, sizeof flag, "--force-media-title=%s", titulo);
      append_quoted_arg(cmd, sizeof cmd, &pos, flag);
    }
    if (cabecalhos && *cabecalhos) {
      char joined[2048];
      size_t jw = 0;
      const char *p = cabecalhos;
      while (*p && jw + 8 < sizeof joined) {
        const char *eol = p + strcspn(p, "\r\n");
        if (eol > p && strchr(p, ':')) {
          if (jw > 0) joined[jw++] = ',';
          size_t seg = (size_t)(eol - p);
          if (jw + seg >= sizeof joined) seg = sizeof joined - jw - 1;
          memcpy(joined + jw, p, seg);
          jw += seg;
        }
        p = eol + strspn(eol, "\r\n");
      }
      joined[jw] = 0;
      if (joined[0]) {
        char hflag[2200];
        snprintf(hflag, sizeof hflag, "--http-header-fields=%s", joined);
        append_quoted_arg(cmd, sizeof cmd, &pos, hflag);
      }
    }
  }

  append_quoted_arg(cmd, sizeof cmd, &pos, url);

  STARTUPINFOA si;
  PROCESS_INFORMATION pi;
  memset(&si, 0, sizeof si);
  si.cb = sizeof si;
  memset(&pi, 0, sizeof pi);
  if (!CreateProcessA(exe, cmd, NULL, NULL, FALSE,
                      DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP,
                      NULL, NULL, &si, &pi)) {
    printf("[extplayer] CreateProcessA failed (%lu) for %s\n", (unsigned long)GetLastError(), exe);
    fflush(stdout);
    return 0;
  }
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  printf("[extplayer] launched %s (%s)\n", exe, kind);
  fflush(stdout);
  return 1;
}

/* ---- startup external player chooser dialog ----------------------------- */
#define ID_DLG_COMBO    1001
#define ID_DLG_PATH     1002
#define ID_DLG_BROWSE   1003
#define ID_DLG_REMEMBER 1004
#define ID_DLG_OK       IDOK
#define ID_DLG_CANCEL   IDCANCEL

typedef struct {
  HWND hwndCombo;
  HWND hwndPath;
  HWND hwndBrowse;
  HWND hwndRemember;
  int done;
  int accepted;
  char customPath[MAX_PATH];
} StartupPlayerDlg;

static const char *const STARTUP_PKGS[] = { "internal", "vlc", "mpv", "mpc-hc", "potplayer", "default", "custom" };

static void startup_dlg_sync(StartupPlayerDlg *st) {
  int sel = (int)SendMessageA(st->hwndCombo, CB_GETCURSEL, 0, 0);
  char exe[MAX_PATH];
  const char *pkg = (sel >= 0 && sel < 7) ? STARTUP_PKGS[sel] : "internal";
  int isCustom = !strcmp(pkg, "custom");
  EnableWindow(st->hwndBrowse, isCustom);
  SendMessageA(st->hwndPath, EM_SETREADONLY, (WPARAM)(!isCustom), 0);
  if (isCustom) {
    SetWindowTextA(st->hwndPath, st->customPath);
  } else if (!strcmp(pkg, "internal")) {
    SetWindowTextA(st->hwndPath, "Built-in libmpv player (plays inside Nuvio)");
  } else if (!strcmp(pkg, "default")) {
    SetWindowTextA(st->hwndPath, "Uses Windows default media association");
  } else if (resolve_player_exe(pkg, exe, sizeof exe, NULL)) {
    SetWindowTextA(st->hwndPath, exe);
  } else {
    SetWindowTextA(st->hwndPath, "Not found on this system (install it or choose Custom)");
  }
}

static LRESULT CALLBACK startup_dlg_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  StartupPlayerDlg *st = (StartupPlayerDlg *)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
  switch (msg) {
    case WM_CREATE: {
      CREATESTRUCTA *cs = (CREATESTRUCTA *)lp;
      SetWindowLongPtrA(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
      return 0;
    }
    case WM_COMMAND: {
      WORD id = LOWORD(wp);
      WORD code = HIWORD(wp);
      if (!st) break;
      if (id == ID_DLG_COMBO && code == CBN_SELCHANGE) {
        startup_dlg_sync(st);
        return 0;
      }
      if (id == ID_DLG_BROWSE && code == BN_CLICKED) {
        OPENFILENAMEA ofn;
        char buf[MAX_PATH];
        snprintf(buf, sizeof buf, "%s", st->customPath);
        memset(&ofn, 0, sizeof ofn);
        ofn.lStructSize = sizeof ofn;
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = "Executables (*.exe)\0*.exe\0All Files (*.*)\0*.*\0";
        ofn.lpstrFile = buf;
        ofn.nMaxFile = sizeof buf;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameA(&ofn)) {
          snprintf(st->customPath, sizeof st->customPath, "%s", buf);
          SetWindowTextA(st->hwndPath, st->customPath);
        }
        return 0;
      }
      if (id == ID_DLG_OK) {
        int sel = (int)SendMessageA(st->hwndCombo, CB_GETCURSEL, 0, 0);
        const char *pkg = (sel >= 0 && sel < 7) ? STARTUP_PKGS[sel] : "internal";
        if (!strcmp(pkg, "custom")) {
          GetWindowTextA(st->hwndPath, st->customPath, sizeof st->customPath);
          if (!file_exists(st->customPath)) {
            MessageBoxA(hwnd, "Please select an existing player executable (.exe).",
                        "Nuvio - External Player", MB_ICONWARNING | MB_OK);
            return 0;
          }
        } else if (strcmp(pkg, "internal") != 0 && strcmp(pkg, "default") != 0) {
          char exe[MAX_PATH];
          if (!resolve_player_exe(pkg, exe, sizeof exe, NULL)) {
            MessageBoxA(hwnd,
                        "The selected player was not found on your system.\n"
                        "Please install it first or choose another player.",
                        "Nuvio - External Player", MB_ICONWARNING | MB_OK);
            return 0;
          }
        }
        st->accepted = 1;
        st->done = 1;
        DestroyWindow(hwnd);
        return 0;
      }
      if (id == ID_DLG_CANCEL) {
        st->accepted = 0;
        st->done = 1;
        DestroyWindow(hwnd);
        return 0;
      }
      break;
    }
    case WM_CLOSE:
      if (st) { st->accepted = 0; st->done = 1; }
      DestroyWindow(hwnd);
      return 0;
  }
  return DefWindowProcA(hwnd, msg, wp, lp);
}

int nv_win_startup_player_prompt(char *out_pkg, size_t out_sz, int *out_remember) {
  StartupPlayerDlg st;
  WNDCLASSA wc;
  HWND hwnd, hTitle, hNote, hOk, hCancel;
  HFONT hFont;
  NONCLIENTMETRICSA ncm;
  MSG msg;
  int sw, sh, ww = 460, wh = 250;
  int initialSel = 0;
  char exe[MAX_PATH];

  if (!out_pkg || out_sz == 0) return 1;
  memset(&st, 0, sizeof st);
  if (out_pkg[0] && strcmp(out_pkg, "internal") && strcmp(out_pkg, "vlc") &&
      strcmp(out_pkg, "mpv") && strcmp(out_pkg, "mpc-hc") &&
      strcmp(out_pkg, "potplayer") && strcmp(out_pkg, "default") && file_exists(out_pkg)) {
    snprintf(st.customPath, sizeof st.customPath, "%s", out_pkg);
    initialSel = 6;
  } else if (!strcmp(out_pkg, "vlc")) initialSel = 1;
  else if (!strcmp(out_pkg, "mpv")) initialSel = 2;
  else if (!strcmp(out_pkg, "mpc-hc")) initialSel = 3;
  else if (!strcmp(out_pkg, "potplayer")) initialSel = 4;
  else if (!strcmp(out_pkg, "default")) initialSel = 5;
  else initialSel = 0; /* Native Player (built-in libmpv) default */

  memset(&wc, 0, sizeof wc);
  wc.lpfnWndProc = startup_dlg_proc;
  wc.hInstance = GetModuleHandleA(NULL);
  wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
  wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
  wc.lpszClassName = "NuvioStartupPlayerDlg";
  RegisterClassA(&wc);

  sw = GetSystemMetrics(SM_CXSCREEN);
  sh = GetSystemMetrics(SM_CYSCREEN);
  hwnd = CreateWindowExA(WS_EX_DLGMODALFRAME, wc.lpszClassName,
                         "Nuvio - Choose External Player",
                         WS_POPUP | WS_CAPTION | WS_SYSMENU,
                         (sw - ww) / 2, (sh - wh) / 2, ww, wh,
                         NULL, NULL, wc.hInstance, &st);
  if (!hwnd) {
    snprintf(out_pkg, out_sz, "vlc");
    return 1;
  }

  memset(&ncm, 0, sizeof ncm);
  ncm.cbSize = sizeof ncm;
  if (SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0))
    hFont = CreateFontIndirectA(&ncm.lfMessageFont);
  else
    hFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

  hTitle = CreateWindowA("STATIC", "Select the video player for playback:",
                         WS_CHILD | WS_VISIBLE, 18, 16, 418, 20, hwnd, NULL, wc.hInstance, NULL);
  hNote  = CreateWindowA("STATIC", "Note: External players must be installed; Native Player is built-in.",
                         WS_CHILD | WS_VISIBLE, 18, 38, 418, 18, hwnd, NULL, wc.hInstance, NULL);
  st.hwndCombo = CreateWindowA("COMBOBOX", "",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                               18, 66, 414, 200, hwnd, (HMENU)(INT_PTR)ID_DLG_COMBO, wc.hInstance, NULL);
  st.hwndPath = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                18, 100, 324, 24, hwnd, (HMENU)(INT_PTR)ID_DLG_PATH, wc.hInstance, NULL);
  st.hwndBrowse = CreateWindowA("BUTTON", "Browse...",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                350, 99, 82, 26, hwnd, (HMENU)(INT_PTR)ID_DLG_BROWSE, wc.hInstance, NULL);
  st.hwndRemember = CreateWindowA("BUTTON", "Remember my choice (don't ask on startup)",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                  18, 138, 414, 22, hwnd, (HMENU)(INT_PTR)ID_DLG_REMEMBER, wc.hInstance, NULL);
  hOk = CreateWindowA("BUTTON", "Launch Nuvio",
                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                      236, 176, 108, 28, hwnd, (HMENU)(INT_PTR)ID_DLG_OK, wc.hInstance, NULL);
  hCancel = CreateWindowA("BUTTON", "Cancel",
                          WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                          352, 176, 80, 28, hwnd, (HMENU)(INT_PTR)ID_DLG_CANCEL, wc.hInstance, NULL);

  HWND ctrls[] = { hTitle, hNote, st.hwndCombo, st.hwndPath, st.hwndBrowse, st.hwndRemember, hOk, hCancel };
  for (int i = 0; i < (int)(sizeof ctrls / sizeof ctrls[0]); i++)
    SendMessageA(ctrls[i], WM_SETFONT, (WPARAM)hFont, TRUE);

  SendMessageA(st.hwndCombo, CB_ADDSTRING, 0, (LPARAM)"Native Player (Built-in libmpv - Default)");
  SendMessageA(st.hwndCombo, CB_ADDSTRING, 0,
               (LPARAM)(find_vlc_exe(exe, sizeof exe) ? "VLC media player (Installed)" : "VLC media player (Not found)"));
  SendMessageA(st.hwndCombo, CB_ADDSTRING, 0,
               (LPARAM)(find_mpv_exe(exe, sizeof exe) ? "mpv (Installed)" : "mpv (Not found)"));
  SendMessageA(st.hwndCombo, CB_ADDSTRING, 0,
               (LPARAM)(find_mpchc_exe(exe, sizeof exe) ? "MPC-HC (Installed)" : "MPC-HC (Not found)"));
  SendMessageA(st.hwndCombo, CB_ADDSTRING, 0,
               (LPARAM)(find_potplayer_exe(exe, sizeof exe) ? "PotPlayer (Installed)" : "PotPlayer (Not found)"));
  SendMessageA(st.hwndCombo, CB_ADDSTRING, 0, (LPARAM)"Windows Default Player");
  SendMessageA(st.hwndCombo, CB_ADDSTRING, 0, (LPARAM)"Custom player (.exe)...");

  SendMessageA(st.hwndCombo, CB_SETCURSEL, (WPARAM)initialSel, 0);
  startup_dlg_sync(&st);
  ShowWindow(hwnd, SW_SHOW);
  UpdateWindow(hwnd);
  SetFocus(hOk);

  while (!st.done && GetMessageA(&msg, NULL, 0, 0) > 0) {
    if (!IsDialogMessageA(hwnd, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageA(&msg);
    }
  }

  if (st.accepted) {
    int sel = (int)SendMessageA(st.hwndCombo, CB_GETCURSEL, 0, 0);
    const char *pkg = (sel >= 0 && sel < 7) ? STARTUP_PKGS[sel] : "internal";
    if (!strcmp(pkg, "custom")) snprintf(out_pkg, out_sz, "%s", st.customPath);
    else snprintf(out_pkg, out_sz, "%s", pkg);
    if (out_remember)
      *out_remember = (SendMessageA(st.hwndRemember, BM_GETCHECK, 0, 0) == BST_CHECKED) ? 1 : 0;
  }

  if (hFont && hFont != (HFONT)GetStockObject(DEFAULT_GUI_FONT))
    DeleteObject(hFont);
  return st.accepted;
}
