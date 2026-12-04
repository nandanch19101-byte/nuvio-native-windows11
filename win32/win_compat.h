#ifndef NV_WIN_COMPAT_H
#define NV_WIN_COMPAT_H

#ifdef _WIN32

#include <ctype.h>
#include <direct.h>
#include <errno.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Implemented in win32/win_sys.c without polluting C translation units with windows.h */
int nv_win_rename(const char *oldpath, const char *newpath);
int nv_win_fsync(int fd);
int nv_win_mkdir(const char *path, int mode);
char *nv_win_realpath(const char *path, char *resolved);
int nv_win_device_id(char *dst, size_t tam);
int nv_win_extplayer_list(char *dst, size_t tam);
int nv_win_extplayer_open(const char *url, const char *titulo, const char *pkg, const char *cabecalhos);
void nv_win_extplayer_set_custom(const char *path);
int nv_win_startup_player_prompt(char *out_pkg, size_t out_sz, int *out_remember);

static inline struct tm *nv_win_localtime_r(const time_t *t, struct tm *out) {
  return (t && out && localtime_s(out, t) == 0) ? out : NULL;
}

static inline struct tm *nv_win_gmtime_r(const time_t *t, struct tm *out) {
  return (t && out && gmtime_s(out, t) == 0) ? out : NULL;
}

static inline int nv_win_rand_r(unsigned int *seed) {
  unsigned int s = seed ? *seed : 1u;
  s = s * 1103515245u + 12345u;
  if (seed) *seed = s;
  return (int)((s >> 16) & 0x7fffu);
}

static inline char *nv_win_strcasestr(const char *haystack, const char *needle) {
  size_t nlen;
  if (!haystack || !needle) return NULL;
  if (!*needle) return (char *)haystack;
  nlen = strlen(needle);
  for (; *haystack; haystack++) {
    size_t i = 0;
    while (i < nlen && haystack[i] &&
           tolower((unsigned char)haystack[i]) == tolower((unsigned char)needle[i])) {
      i++;
    }
    if (i == nlen) return (char *)haystack;
  }
  return NULL;
}

static inline int nv_win_setenv(const char *name, const char *value, int overwrite) {
  if (!name || !*name || !value) return -1;
  if (!overwrite && getenv(name) != NULL) return 0;
  return _putenv_s(name, value) == 0 ? 0 : -1;
}

static inline int nv_win_unsetenv(const char *name) {
  if (!name || !*name) return -1;
  return _putenv_s(name, "") == 0 ? 0 : -1;
}

#ifndef EDQUOT
#define EDQUOT ENOSPC
#endif
#ifndef S_ISLNK
#define S_ISLNK(m) 0
#endif
#ifndef localtime_r
#define localtime_r(t, tm) nv_win_localtime_r((t), (tm))
#endif
#ifndef gmtime_r
#define gmtime_r(t, tm) nv_win_gmtime_r((t), (tm))
#endif
#ifndef timegm
#define timegm(tm) _mkgmtime(tm)
#endif
#ifndef rand_r
#define rand_r(s) nv_win_rand_r(s)
#endif
#ifndef strcasestr
#define strcasestr(h, n) nv_win_strcasestr((h), (n))
#endif
#ifndef setenv
#define setenv(k, v, ov) nv_win_setenv((k), (v), (ov))
#endif
#ifndef unsetenv
#define unsetenv(k) nv_win_unsetenv(k)
#endif
#ifndef fchmod
#define fchmod(fd, mode) ((void)(fd), (void)(mode), 0)
#endif
#ifndef lstat
#define lstat(path, st) stat((path), (st))
#endif
#ifndef fsync
#define fsync(fd) nv_win_fsync(fd)
#endif
#ifndef mkdir
#define mkdir(path, mode) nv_win_mkdir((path), (mode))
#endif
#ifndef rename
#define rename(oldp, newp) nv_win_rename((oldp), (newp))
#endif
#ifndef realpath
#define realpath(p, d) nv_win_realpath((p), (d))
#endif
#ifndef fmemopen
#define fmemopen(b, s, m) ((void)(b), (void)(s), (void)(m), (FILE *)NULL)
#endif

#endif /* _WIN32 */
#endif /* NV_WIN_COMPAT_H */
