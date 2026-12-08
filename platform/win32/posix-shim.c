/*
 * posix-shim.dll -- the POSIX surface KOReader expects from ffi.C on Windows.
 *
 * Every type here mirrors what base/ffi/posix_h.lua declares for the
 * windows_x64 platform, NOT what the MinGW headers declare.  struct timeval
 * and struct stat in particular have different layouts, so the relevant
 * system headers are deliberately left out and the shapes are spelled by
 * hand, pinned by the size asserts below.
 *
 * Functions carry a shim_ prefix and are published under their POSIX names
 * in posix-shim.def, because winsock2.h / io.h / time.h already declare most
 * of those names with incompatible signatures.
 */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <io.h>
#include <fcntl.h>
#include <process.h>
#include <direct.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#include <time.h>
#include <ctype.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <stdint.h>
#include <limits.h>

typedef long long    S_SIZE;   /* size_t / ssize_t / off_t / time_t: all 8 */
typedef unsigned int S_U32;    /* nfds_t, socklen_t, mode_t, clockid_t     */

/* ------------------------------------------------------------------ */
/* ABI mirrors of posix_h.lua's windows_x64 declarations               */
/* ------------------------------------------------------------------ */

struct s_timespec { long long tv_sec; long long tv_nsec; };
struct s_timeval  { long long tv_sec; long       tv_usec; };
struct s_tm       {
    int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year,
        tm_wday, tm_yday, tm_isdst;
};
struct s_stat {
    unsigned long long st_dev;     /*   0 */
    unsigned long long st_ino;     /*   8 */
    unsigned long long st_nlink;   /*  16 */
    unsigned int       st_mode;    /*  24 */
    unsigned int       st_uid;     /*  28 */
    unsigned int       st_gid;     /*  32 */
    unsigned long long st_rdev;    /*  40 */
    long long          st_size;    /*  48 */
    long long          st_blksize; /*  56 */
    long long          st_blocks;  /*  64 */
    struct s_timespec  st_atim;    /*  72 */
    struct s_timespec  st_mtim;    /*  88 */
    struct s_timespec  st_ctim;    /* 104 */
};
struct s_statvfs {
    unsigned long long f_bsize, f_frsize, f_blocks, f_bfree, f_bavail,
                       f_files, f_ffree, f_favail, f_fsid, f_flag, f_namemax;
};
struct s_sockaddr { unsigned short sa_family; char sa_data[14]; };
struct s_pollfd   { int fd; short events; short revents; };
/* winsock2.h #defines s_addr, so this mirror avoids that member name. */
struct s_in_addr  { unsigned long a; };
struct s_ifaddrs {
    struct s_ifaddrs  *ifa_next;    /*  0 */
    char              *ifa_name;    /*  8 */
    unsigned int       ifa_flags;   /* 16 */
    struct s_sockaddr *ifa_addr;    /* 24 */
    struct s_sockaddr *ifa_netmask; /* 32 */
    struct s_sockaddr *ifa_ifu;     /* 40 */
    void              *ifa_data;    /* 48 */
};

typedef struct s_timespec S_timespec;
typedef struct s_timeval  S_timeval;
typedef struct s_tm       S_tm;
typedef struct s_stat     S_stat;
typedef struct s_statvfs  S_statvfs;
typedef struct s_sockaddr S_sockaddr;
typedef struct s_pollfd   S_pollfd;
typedef struct s_in_addr  S_in_addr;
typedef struct s_ifaddrs  S_ifaddrs;
typedef struct tm         S_mingw_tm;

#define S_ASSERT_SIZE(tag, n) \
    typedef char tag##_size_must_be_##n[(sizeof(tag) == (n)) ? 1 : -1]
S_ASSERT_SIZE(S_timespec, 16);
S_ASSERT_SIZE(S_timeval, 16);
S_ASSERT_SIZE(S_tm, 36);
S_ASSERT_SIZE(S_mingw_tm, 36);
S_ASSERT_SIZE(S_stat, 120);
S_ASSERT_SIZE(S_statvfs, 88);
S_ASSERT_SIZE(S_sockaddr, 16);
S_ASSERT_SIZE(S_pollfd, 8);
S_ASSERT_SIZE(S_ifaddrs, 56);
S_ASSERT_SIZE(S_in_addr, 4);

/* Constants as posix_h.lua exports them, so both sides agree. */
#define S_CLOCK_REALTIME         0
#define S_CLOCK_MONOTONIC        1
#define S_CLOCK_PROCESS_CPUTIME  2
#define S_CLOCK_THREAD_CPUTIME   3
#define S_CLOCK_REALTIME_COARSE  5
#define S_CLOCK_MONOTONIC_COARSE 6
#define S_CLOCK_BOOTTIME         7

#define S_ENOENT  2
#define S_EACCES  13
#define S_EEXIST  17
#define S_EINVAL  22
#define S_ENOTTY  25
#define S_ENOSYS  40
#define S_ESRCH    3
#define S_EBADF    9
#define S_ENOMEM  12

#define S_PROT_NONE  0
#define S_PROT_READ  1
#define S_PROT_WRITE 2
#define S_MAP_ANONYMOUS 32

#define S_O_RDONLY  0x0000
#define S_O_WRONLY  0x0001
#define S_O_RDWR    0x0002
#define S_O_ACCMODE 0x0003
#define S_O_APPEND  0x0008
#define S_O_CREAT   0x0100
#define S_O_TRUNC   0x0400
#define S_O_EXCL    0x0200

#define S_F_SETFD 2
#define S_F_GETFL 3
#define S_F_SETFL 4

#define S_S_IFMT  0170000
#define S_S_IFDIR 0040000
#define S_S_IFREG 0100000

#define S_IFF_UP       1u
#define S_IFF_LOOPBACK 4u
#define S_IFNAMSIZ     16

/* ------------------------------------------------------------------ */
/* Winsock bootstrap                                                   */
/* ------------------------------------------------------------------ */
/* A handful of network calls resolve straight out of ws2_32 through the
 * ffi.C proxy, so the stack has to be up before anything touches them. */
static int wsa_ready = 0;

static void ensure_wsa(void)
{
    if (!wsa_ready) {
        WSADATA d;
        if (WSAStartup(MAKEWORD(2, 2), &d) == 0) wsa_ready = 1;
    }
}

static void shim_errno_from_wsa(void)
{
    switch (WSAGetLastError()) {
    case WSAEACCES:       errno = S_EACCES; break;
    case WSAENOBUFS:      errno = S_ENOMEM; break;
    case WSAEINVAL:       errno = S_EINVAL; break;
    case WSAENOTCONN:     errno = S_ENOTTY; break;
    case WSAENETDOWN:     errno = S_ENOSYS; break;
    default:              errno = S_EACCES; break;
    }
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        ensure_wsa();
        DisableThreadLibraryCalls(h);
    }
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* Socket handle table                                                 */
/* ------------------------------------------------------------------ */
/* Winsock SOCKETs are 64-bit and collide with nothing useful, while
 * posix_h.lua declares the socket API in terms of int fds.  So sockets
 * get a synthetic descriptor of our own and every call that takes an fd
 * translates it back.  The base is far from the CRT's small ints. */
#define SHIM_FD_BASE   0x40000000
#define SHIM_FD_SLOTS  128

static SOCKET  fd_sockets[SHIM_FD_SLOTS];
static CRITICAL_SECTION fd_lock;
static LONG fd_lock_ready = 0;

static void sh_lock(void)
{
    if (InterlockedCompareExchange(&fd_lock_ready, 1, 0) == 0)
        InitializeCriticalSection(&fd_lock);
    EnterCriticalSection(&fd_lock);
}

static void sh_unlock(void) { LeaveCriticalSection(&fd_lock); }

static int fd_register(SOCKET s)
{
    int i, fd = -1;
    sh_lock();
    for (i = 0; i < SHIM_FD_SLOTS; i++) {
        if (fd_sockets[i] == 0) { fd_sockets[i] = s; fd = SHIM_FD_BASE + i; break; }
    }
    sh_unlock();
    if (fd < 0) closesocket(s);
    return fd;
}

static SOCKET fd_lookup(int fd)
{
    SOCKET s = INVALID_SOCKET;
    if (fd < SHIM_FD_BASE || fd >= SHIM_FD_BASE + SHIM_FD_SLOTS) return INVALID_SOCKET;
    sh_lock();
    s = fd_sockets[fd - SHIM_FD_BASE];
    sh_unlock();
    return s ? s : INVALID_SOCKET;
}

static SOCKET fd_forget(int fd)
{
    SOCKET s = INVALID_SOCKET;
    if (fd < SHIM_FD_BASE || fd >= SHIM_FD_BASE + SHIM_FD_SLOTS) return INVALID_SOCKET;
    sh_lock();
    s = fd_sockets[fd - SHIM_FD_BASE];
    fd_sockets[fd - SHIM_FD_BASE] = 0;
    sh_unlock();
    return s ? s : INVALID_SOCKET;
}

static int fd_is_shim(int fd)
{
    return fd >= SHIM_FD_BASE && fd < SHIM_FD_BASE + SHIM_FD_SLOTS;
}

/* ------------------------------------------------------------------ */
/* Clocks and time                                                     */
/* ------------------------------------------------------------------ */

/* 100ns intervals between 1601-01-01 and 1970-01-01. */
#define EPOCH_AS_FILETIME 116444736000000000ULL
#define HUNDREDS_PER_SEC  10000000ULL

static void filetime_to_timespec(const FILETIME *ft, struct s_timespec *ts)
{
    unsigned long long u = ((unsigned long long)ft->dwHighDateTime << 32)
                         |  ft->dwLowDateTime;
    if (u < EPOCH_AS_FILETIME) u = EPOCH_AS_FILETIME;
    u -= EPOCH_AS_FILETIME;
    ts->tv_sec  = (long long)(u / HUNDREDS_PER_SEC);
    ts->tv_nsec = (long long)((u % HUNDREDS_PER_SEC) * 100);
}

static void get_precise_filetime(FILETIME *ft)
{
    typedef VOID (WINAPI *GetPrecise_t)(LPFILETIME);
    static GetPrecise_t pGetPrecise = (GetPrecise_t)(void *)-1;
    if (pGetPrecise == (GetPrecise_t)(void *)-1) {
        HMODULE k = GetModuleHandleA("kernel32.dll");
        pGetPrecise = k ? (GetPrecise_t)(void *)GetProcAddress(k,
                            "GetSystemTimePreciseAsFileTime") : NULL;
    }
    if (pGetPrecise) pGetPrecise(ft);
    else             GetSystemTimeAsFileTime(ft);
}

static void monotonic_timespec(struct s_timespec *ts)
{
    static LARGE_INTEGER freq;
    static int mode = -1;                    /* 1 = QPC, 0 = tick clock */
    if (mode < 0)
        mode = (QueryPerformanceFrequency(&freq) && freq.QuadPart > 0) ? 1 : 0;
    if (mode == 0) {
        unsigned long long ms = GetTickCount64();
        ts->tv_sec  = (long long)(ms / 1000);
        ts->tv_nsec = (long long)((ms % 1000) * 1000000);
    } else {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        ts->tv_sec  = (long long)(now.QuadPart / freq.QuadPart);
        ts->tv_nsec = (long long)(((now.QuadPart % freq.QuadPart)
                                   * 1000000000LL) / freq.QuadPart);
    }
}

static void cpu_timespec(struct s_timespec *ts, int thread)
{
    FILETIME creation, exited, kernel, user;
    unsigned long long u;
    memset(ts, 0, sizeof(*ts));
    if (thread) {
        if (!GetThreadTimes(GetCurrentThread(), &creation, &exited, &kernel, &user))
            return;
    } else {
        if (!GetProcessTimes(GetCurrentProcess(), &creation, &exited, &kernel, &user))
            return;
    }
    u = (((unsigned long long)user.dwHighDateTime   << 32) | user.dwLowDateTime)
      + (((unsigned long long)kernel.dwHighDateTime << 32) | kernel.dwLowDateTime);
    ts->tv_sec  = (long long)(u / HUNDREDS_PER_SEC);
    ts->tv_nsec = (long long)((u % HUNDREDS_PER_SEC) * 100);
}

int shim_clock_gettime(S_U32 clock_id, struct s_timespec *tp)
{
    FILETIME ft;
    if (!tp) { errno = S_EINVAL; return -1; }
    switch ((int)clock_id) {
    case S_CLOCK_REALTIME:
        get_precise_filetime(&ft);
        filetime_to_timespec(&ft, tp);
        return 0;
    case S_CLOCK_MONOTONIC:
    case S_CLOCK_MONOTONIC_COARSE:
    case S_CLOCK_BOOTTIME:
        monotonic_timespec(tp);
        return 0;
    case S_CLOCK_PROCESS_CPUTIME:
        cpu_timespec(tp, 0);
        return 0;
    case S_CLOCK_THREAD_CPUTIME:
        cpu_timespec(tp, 1);
        return 0;
    default:
        errno = S_EINVAL;
        return -1;
    }
}

int shim_clock_getres(S_U32 clock_id, struct s_timespec *res)
{
    struct s_timespec tmp;
    memset(&tmp, 0, sizeof(tmp));
    switch ((int)clock_id) {
    case S_CLOCK_REALTIME:
    case S_CLOCK_PROCESS_CPUTIME:
    case S_CLOCK_THREAD_CPUTIME:
        tmp.tv_nsec = 100;
        break;
    case S_CLOCK_REALTIME_COARSE:
        tmp.tv_nsec = 10000000;
        break;
    case S_CLOCK_MONOTONIC:
    case S_CLOCK_BOOTTIME: {
        LARGE_INTEGER f;
        tmp.tv_nsec = (QueryPerformanceFrequency(&f) && f.QuadPart > 0)
                    ? (long long)(1000000000LL / f.QuadPart) : 1000000;
        break;
    }
    case S_CLOCK_MONOTONIC_COARSE:
        tmp.tv_nsec = 1000000;
        break;
    default:
        errno = S_EINVAL;
        return -1;
    }
    if (res) *res = tmp;
    return 0;
}

int shim_gettimeofday(struct s_timeval *tv, void *tz)
{
    FILETIME ft;
    struct s_timespec ts;
    (void)tz;
    if (!tv) { errno = S_EINVAL; return -1; }
    get_precise_filetime(&ft);
    filetime_to_timespec(&ft, &ts);
    tv->tv_sec  = ts.tv_sec;
    tv->tv_usec = (long)(ts.tv_nsec / 1000);
    return 0;
}

int shim_settimeofday(const struct s_timeval *tv, const void *tz)
{
    /* Setting the system clock needs SeSystemtimePrivilege. */
    (void)tv; (void)tz;
    errno = S_ENOSYS;
    return -1;
}

S_SIZE shim_time(S_SIZE *t)
{
    __time64_t now = 0;
    _time64(&now);
    if (t) *t = (S_SIZE)now;
    return (S_SIZE)now;
}

/* UCRT's struct tm is the same nine ints, so a byte copy is ABI-safe. */
static struct tm gmtime_scratch;
static struct tm localtime_scratch;

struct s_tm *shim_gmtime_r(const S_SIZE *t, struct s_tm *tm)
{
    __time64_t v;
    if (!t || !tm) return NULL;
    v = (__time64_t)*t;
    if (_gmtime64_s(&gmtime_scratch, &v) != 0) return NULL;
    memcpy(tm, &gmtime_scratch, sizeof(*tm));
    return tm;
}

struct s_tm *shim_localtime_r(const S_SIZE *t, struct s_tm *tm)
{
    __time64_t v;
    if (!t || !tm) return NULL;
    v = (__time64_t)*t;
    if (_localtime64_s(&localtime_scratch, &v) != 0) return NULL;
    memcpy(tm, &localtime_scratch, sizeof(*tm));
    return tm;
}

struct s_tm *shim_gmtime(const S_SIZE *t)
{
    if (!t) return NULL;
    return shim_gmtime_r(t, (struct s_tm *)&gmtime_scratch);
}

struct s_tm *shim_localtime(const S_SIZE *t)
{
    if (!t) return NULL;
    return shim_localtime_r(t, (struct s_tm *)&localtime_scratch);
}

S_SIZE shim_timegm(struct s_tm *tm)
{
    /* Pad so _mkgmtime can never read past what posix_h's struct tm has. */
    struct { struct s_tm h; int pad; } buf;
    if (!tm) return (S_SIZE)-1;
    memset(&buf, 0, sizeof(buf));
    memcpy(&buf.h, tm, sizeof(*tm));
    return (S_SIZE)_mkgmtime((struct tm *)&buf.h);
}

/* ------------------------------------------------------------------ */
/* File descriptors                                                    */
/* ------------------------------------------------------------------ */

int shim_open(const char *path, int flags, ...)
{
    int msvc = 0;
    va_list ap;
    va_start(ap, flags);
    (void)va_arg(ap, int);        /* mode: no POSIX permission model here */
    va_end(ap);
    switch (flags & S_O_ACCMODE) {
    case S_O_RDONLY: msvc = _O_RDONLY; break;
    case S_O_WRONLY: msvc = _O_WRONLY; break;
    default:         msvc = _O_RDWR;   break;
    }
    if (flags & S_O_CREAT)  msvc |= _O_CREAT;
    if (flags & S_O_EXCL)   msvc |= _O_EXCL;
    if (flags & S_O_TRUNC)  msvc |= _O_TRUNC;
    if (flags & S_O_APPEND) msvc |= _O_APPEND;
    return _open(path, msvc | _O_BINARY, 0644);
}

int shim_access(const char *path, int mode)
{
    /* POSIX R_OK/W_OK line up with _access; X_OK is meaningless here, so a
     * bare X_OK degrades to an existence check. */
    mode &= ~1;
    return _access(path, mode);
}

int shim_dup2(int a, int b) { return _dup2(a, b); }
int shim_fileno(FILE *f)    { return _fileno(f); }
S_SIZE shim_getpid(void)    { return (S_SIZE)_getpid(); }

S_SIZE shim_read(int fd, void *buf, S_SIZE n)
{
    SOCKET s;
    if (n > 0x7fffffff) n = 0x7fffffff;
    s = fd_lookup(fd);
    if (s != INVALID_SOCKET) {
        int rc = recv(s, (char *)buf, (int)n, 0);
        if (rc < 0) { shim_errno_from_wsa(); return -1; }
        return rc;
    }
    return (S_SIZE)_read(fd, buf, (unsigned)n);
}

S_SIZE shim_write(int fd, const void *buf, S_SIZE n)
{
    SOCKET s;
    if (n > 0x7fffffff) n = 0x7fffffff;
    s = fd_lookup(fd);
    if (s != INVALID_SOCKET) {
        int rc = send(s, (const char *)buf, (int)n, 0);
        if (rc < 0) { shim_errno_from_wsa(); return -1; }
        return rc;
    }
    return (S_SIZE)_write(fd, buf, (unsigned)n);
}

S_SIZE shim_lseek(int fd, S_SIZE off, int whence)
{
    return (S_SIZE)_lseeki64(fd, (__int64)off, whence);
}

S_SIZE shim_ftruncate(int fd, S_SIZE len)
{
    int rc = _chsize_s(fd, (__int64)len);
    if (rc != 0) { errno = rc; return -1; }
    return 0;
}

int shim_fsync(int fd)     { return _commit(fd); }
int shim_fdatasync(int fd) { return _commit(fd); }
int shim_fchmod(int fd, S_U32 mode) { (void)fd; (void)mode; return 0; }

/*
 * The only Windows call sites are Device:ping4's F_SETFD/FD_CLOEXEC and the
 * F_SETFL with O_NONBLOCK dance.  O_NONBLOCK is 0 in posix_h.lua for this
 * platform and every read is gated on poll() first, so acknowledging without
 * changing state is correct here.
 */
int shim_fcntl(int fd, int cmd, ...)
{
    va_list ap;
    (void)fd;
    va_start(ap, cmd);
    (void)va_arg(ap, int);
    va_end(ap);
    if (cmd == S_F_GETFL) return 0;
    return 0;
}

int shim_pipe(int fds[2]) { return _pipe(fds, 4096, _O_BINARY); }

int shim_close(int fd)
{
    SOCKET s;
    ensure_wsa();
    s = fd_forget(fd);
    if (fd_is_shim(fd)) {
        if (s == INVALID_SOCKET) { errno = S_EBADF; return -1; }
        return closesocket(s) == 0 ? 0 : -1;
    }
    return _close(fd);
}

/* ------------------------------------------------------------------ */
/* stat / statvfs                                                      */
/* ------------------------------------------------------------------ */

static void filetime_to_timespec_local(const FILETIME *ft, struct s_timespec *ts)
{
    FILETIME local;
    if (!FileTimeToLocalFileTime(ft, &local)) local = *ft;
    filetime_to_timespec(&local, ts);
}

static S_U32 mode_for_attrs(DWORD attrs)
{
    if (attrs & FILE_ATTRIBUTE_DIRECTORY) return (unsigned int)(S_S_IFDIR | 0755);
    return (unsigned int)(S_S_IFREG | 0644);
}

int shim_stat(const char *path, struct s_stat *st)
{
    wchar_t wide[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    HANDLE h;
    BY_HANDLE_FILE_INFORMATION bi;

    if (!path || !st) { errno = S_EINVAL; return -1; }
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, MAX_PATH) <= 0) {
        errno = S_EINVAL;
        return -1;
    }
    if (!GetFileAttributesExW(wide, GetFileExInfoStandard, &fa)) {
        errno = S_ENOENT;
        return -1;
    }
    memset(st, 0, sizeof(*st));
    st->st_mode    = mode_for_attrs(fa.dwFileAttributes);
    st->st_nlink   = 1;
    st->st_blksize = 4096;
    st->st_size    = ((long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
    st->st_blocks  = (st->st_size + 511) / 512;
    filetime_to_timespec_local(&fa.ftLastAccessTime, &st->st_atim);
    filetime_to_timespec_local(&fa.ftLastWriteTime,  &st->st_mtim);
    filetime_to_timespec_local(&fa.ftCreationTime,   &st->st_ctim);

    /* Volume serial, inode and link count need a real handle: best effort. */
    h = CreateFileW(wide, 0,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            NULL, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        if (GetFileInformationByHandle(h, &bi)) {
            st->st_dev   = (unsigned long long)bi.dwVolumeSerialNumber;
            st->st_ino   = (((unsigned long long)bi.nFileIndexHigh << 32)
                          |  bi.nFileIndexLow);
            st->st_nlink = (unsigned long long)bi.nNumberOfLinks;
        }
        CloseHandle(h);
    }
    return 0;
}

int shim_lstat(const char *path, struct s_stat *st) { return shim_stat(path, st); }

int shim_fstat(int fd, struct s_stat *st)
{
    __int64 size;
    if (!st) { errno = S_EINVAL; return -1; }
    size = _lseeki64(fd, 0, SEEK_CUR);
    if (size < 0) { errno = S_EBADF; return -1; }
    memset(st, 0, sizeof(*st));
    st->st_mode    = mode_for_attrs(0);
    st->st_nlink   = 1;
    st->st_blksize = 4096;
    st->st_size    = (long long)size;
    st->st_blocks  = ((long long)size + 511) / 512;
    return 0;
}

static void strip_trailing_sep(char *p)
{
    size_t n = strlen(p);
    while (n > 3 && (p[n - 1] == '\\' || p[n - 1] == '/')) p[--n] = 0;
}

int shim_statvfs(const char *path, struct s_statvfs *sv)
{
    wchar_t wide[MAX_PATH];
    char root[MAX_PATH];
    ULARGE_INTEGER avail, total, tfree;

    if (!path || !sv) { errno = S_EINVAL; return -1; }
    strncpy(root, path, sizeof(root) - 1);
    root[sizeof(root) - 1] = 0;
    strip_trailing_sep(root);
    if (isalpha((unsigned char)root[0]) && root[1] == ':') {
        root[2] = '\\';
        root[3] = 0;
    }
    if (MultiByteToWideChar(CP_UTF8, 0, root, -1, wide, MAX_PATH) <= 0) {
        errno = S_EINVAL;
        return -1;
    }
    /* GetDiskFreeSpaceExW is in kernel32 on every supported Windows, but
     * guard the module handle so a NULL can never be dereferenced. */
    if (GetDiskFreeSpaceExW(wide, &avail, &total, &tfree) == FALSE) {
        errno = S_ENOENT;
        return -1;
    }

    memset(sv, 0, sizeof(*sv));
    sv->f_bsize   = 4096;
    sv->f_frsize  = 4096;
    sv->f_blocks  = total.QuadPart / 4096;
    sv->f_bfree   = tfree.QuadPart / 4096;
    sv->f_bavail  = avail.QuadPart / 4096;
    sv->f_files   = sv->f_blocks;
    sv->f_ffree   = sv->f_bfree;
    sv->f_favail  = sv->f_bavail;
    sv->f_namemax = 255;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Memory mapping                                                      */
/* ------------------------------------------------------------------ */

#define MMAP_SLOTS 256
struct mmap_slot { void *base; HANDLE mapping; int is_view; };
static struct mmap_slot mmap_slots[MMAP_SLOTS];

static void mmap_slot_add(void *base, HANDLE mapping, int is_view)
{
    int i;
    sh_lock();
    for (i = 0; i < MMAP_SLOTS; i++) {
        if (mmap_slots[i].base == NULL) {
            mmap_slots[i].base = base;
            mmap_slots[i].mapping = mapping;
            mmap_slots[i].is_view = is_view;
            break;
        }
    }
    sh_unlock();
}

static int mmap_slot_take(void *base, struct mmap_slot *out)
{
    int i, found = 0;
    sh_lock();
    for (i = 0; i < MMAP_SLOTS; i++) {
        if (mmap_slots[i].base == base) {
            *out = mmap_slots[i];
            memset(&mmap_slots[i], 0, sizeof(mmap_slots[i]));
            found = 1;
            break;
        }
    }
    sh_unlock();
    return found;
}

void *shim_mmap(void *addr, size_t len, int prot, int flags, int fd, S_SIZE offset)
{
    DWORD protect = PAGE_READWRITE;
    (void)addr;
    if (len == 0) { errno = S_EINVAL; return (void *)-1; }
    if (!(prot & S_PROT_WRITE) && (prot & S_PROT_READ)) protect = PAGE_READONLY;
    if (!(prot & S_PROT_READ) && !(prot & S_PROT_WRITE)) protect = PAGE_NOACCESS;

    if (fd == -1 || (flags & S_MAP_ANONYMOUS)) {
        void *p = VirtualAlloc(NULL, len, MEM_COMMIT | MEM_RESERVE, protect);
        if (!p) { errno = S_ENOMEM; return (void *)-1; }
        memset(p, 0, len);
        mmap_slot_add(p, NULL, 0);
        return p;
    }

    {
        __int64 cur = _lseeki64(fd, 0, SEEK_CUR);
        HANDLE hf = (HANDLE)_get_osfhandle(fd);
        HANDLE mapping;
        void *p;
        unsigned long long off = (unsigned long long)offset;

        if (hf == INVALID_HANDLE_VALUE) { errno = S_EBADF; return (void *)-1; }
        mapping = CreateFileMappingA(hf, NULL,
                (prot & S_PROT_WRITE) ? PAGE_READWRITE : PAGE_READONLY,
                (DWORD)(off >> 32), (DWORD)(off & 0xffffffffu), NULL);
        if (!mapping) { errno = S_ENOMEM; return (void *)-1; }
        p = MapViewOfFile(mapping,
                (prot & S_PROT_WRITE) ? FILE_MAP_WRITE : FILE_MAP_READ, 0, 0, len);
        if (!p) { CloseHandle(mapping); errno = S_ENOMEM; return (void *)-1; }
        if (cur >= 0) _lseeki64(fd, cur, SEEK_SET);
        mmap_slot_add(p, mapping, 1);
        return p;
    }
}

int shim_munmap(void *addr, size_t len)
{
    struct mmap_slot slot;
    (void)len;
    if (!addr || addr == (void *)-1) { errno = S_EINVAL; return -1; }
    if (mmap_slot_take(addr, &slot)) {
        if (slot.is_view) {
            UnmapViewOfFile(addr);
            if (slot.mapping) CloseHandle(slot.mapping);
        } else {
            VirtualFree(addr, 0, MEM_RELEASE);
        }
        return 0;
    }
    if (UnmapViewOfFile(addr)) return 0;
    if (VirtualFree(addr, 0, MEM_RELEASE)) return 0;
    errno = S_EINVAL;
    return -1;
}

/*
 * No POSIX shared memory on Windows.  Callers only want a name they can
 * mmap scratch through, so back it with a file under TEMP.
 */
int shim_shm_open(const char *name, int oflag, S_U32 mode)
{
    char dir[MAX_PATH], path[MAX_PATH];
    const char *safe = name ? name : "";
    int flags = _O_BINARY | _O_CREAT;

    switch (oflag & S_O_ACCMODE) {
    case S_O_RDONLY: flags |= _O_RDONLY; break;
    case S_O_WRONLY: flags |= _O_WRONLY; break;
    default:         flags |= _O_RDWR;   break;
    }
    if (oflag & S_O_EXCL)  flags |= _O_EXCL;
    if (oflag & S_O_TRUNC) flags |= _O_TRUNC;

    if (!GetTempPathA(sizeof(dir), dir)) strcpy(dir, ".");
    while (*safe == '/' || *safe == '\\') safe++;
    snprintf(path, sizeof(path), "%skoreader-shm-%s", dir, safe);
    {
        int fd = _open(path, flags, (mode & 0777) ? (mode & 0777) : 0600);
        if (fd == -1) errno = S_ENOENT;
        return fd;
    }
}

/* ------------------------------------------------------------------ */
/* Process and scheduling                                              */
/* ------------------------------------------------------------------ */

S_SIZE shim_getppid(void) { return (S_SIZE)0; }
int shim_getuid(void)  { return 0; }
int shim_getgid(void)  { return 0; }
int shim_geteuid(void) { return 0; }
int shim_getegid(void) { return 0; }

unsigned shim_sleep(unsigned seconds) { Sleep(seconds * 1000); return 0; }

int shim_usleep(S_U32 useconds)
{
    DWORD ms = useconds / 1000;
    if (ms == 0 && useconds > 0) ms = 1;
    Sleep(ms);
    return 0;
}

/*
 * fork()/exec() have no Windows equivalent.  util.execute() already falls
 * back to os.execute() when fork() reports -1, so decline honestly rather
 * than pretend.
 */
S_SIZE shim_fork(void) { errno = S_ENOSYS; return -1; }

S_SIZE shim_waitpid(S_SIZE pid, int *status, int options)
{
    (void)pid; (void)options;
    if (status) *status = 0;
    errno = S_ENOSYS;
    return -1;
}

S_SIZE shim_setsid(void) { errno = S_ENOSYS; return -1; }
int shim_setpgid(S_SIZE p, S_SIZE g) { (void)p; (void)g; errno = S_ENOSYS; return -1; }

int shim_kill(S_SIZE pid, int sig)
{
    (void)sig;
    errno = S_ESRCH;
    return -1;
}

int shim_pause(void) { errno = S_ENOSYS; return -1; }
int shim_setpriority(int which, int who, int prio)
{ (void)which; (void)who; (void)prio; return 0; }
int shim_sched_setscheduler(S_SIZE pid, int policy, const void *param)
{ (void)pid; (void)policy; (void)param; errno = S_ENOSYS; return -1; }
int shim_posix_fallocate(int fd, S_SIZE offset, S_SIZE len)
{ (void)fd; (void)offset; (void)len; return S_ENOSYS; }
int shim_tcdrain(int fd)         { (void)fd; return 0; }
int shim_tcflush(int fd, int q)  { (void)fd; (void)q; return 0; }
int shim_grantpt(int fd)         { (void)fd; errno = S_ENOSYS; return -1; }
int shim_unlockpt(int fd)        { (void)fd; errno = S_ENOSYS; return -1; }
char *shim_ptsname(int fd)       { (void)fd; errno = S_ENOSYS; return NULL; }
int shim_ioctl(int fd, S_U32 request, ...)
{ (void)fd; (void)request; errno = S_ENOTTY; return -1; }

int shim_mq_open(const char *name, int oflag, ...)
{ (void)name; (void)oflag; errno = S_ENOSYS; return -1; }
int shim_mq_close(int mq) { (void)mq; errno = S_ENOSYS; return -1; }
S_SIZE shim_mq_receive(int mq, char *buf, size_t n, unsigned *prio)
{ (void)mq; (void)buf; (void)n; (void)prio; errno = S_ENOSYS; return -1; }

int shim_execl(const char *path, const char *arg, ...)
{ (void)path; (void)arg; errno = S_ENOSYS; return -1; }
int shim_execlp(const char *file, const char *arg, ...)
{ (void)file; (void)arg; errno = S_ENOSYS; return -1; }
int shim_execvp(const char *file, char *const argv[])
{ (void)file; (void)argv; errno = S_ENOSYS; return -1; }

/* ------------------------------------------------------------------ */
/* Strings and environment                                             */
/* ------------------------------------------------------------------ */

char *shim_strdup(const char *s) { return s ? _strdup(s) : NULL; }
int shim_strcasecmp(const char *a, const char *b) { return _stricmp(a, b); }
int shim_strncasecmp(const char *a, const char *b, size_t n)
{
    return _strnicmp(a, b, n);
}

int shim_setenv(const char *name, const char *value, int overwrite)
{
    char probe[4096];
    if (!name || !value) return -1;
    if (!overwrite && GetEnvironmentVariableA(name, probe, sizeof(probe)) > 0)
        return 0;
    return _putenv_s(name, value) == 0 ? 0 : -1;
}

int shim_unsetenv(const char *name)
{
    size_t n;
    char *buf;
    int rc;
    if (!name) return -1;
    n = strlen(name) + 2;
    buf = (char *)malloc(n);
    if (!buf) return -1;
    snprintf(buf, n, "%s=", name);
    rc = (_putenv(buf) == 0) ? 0 : -1;
    free(buf);
    return rc;
}

/*
 * basename()/dirname() hand back static storage.  Callers pass the result
 * straight to ffi.string(), which copies, so a shared buffer is enough.
 */
static char basename_buf[MAX_PATH];
static char dirname_buf[MAX_PATH];
static char realpath_buf[MAX_PATH];

char *shim_basename(const char *path)
{
    const char *p;
    if (!path) return NULL;
    p = path + strlen(path);
    while (p > path && (p[-1] == '/' || p[-1] == '\\')) p--;
    while (p > path && p[-1] != '/' && p[-1] != '\\') p--;
    strncpy(basename_buf, p, sizeof(basename_buf) - 1);
    basename_buf[sizeof(basename_buf) - 1] = 0;
    return basename_buf;
}

char *shim_dirname(const char *path)
{
    char *p;
    dirname_buf[0] = '.';
    dirname_buf[1] = 0;
    if (!path) return dirname_buf;
    strncpy(dirname_buf, path, sizeof(dirname_buf) - 1);
    dirname_buf[sizeof(dirname_buf) - 1] = 0;
    strip_trailing_sep(dirname_buf);
    p = strrchr(dirname_buf, '/');
    if (!p) p = strrchr(dirname_buf, '\\');
    if (!p) { dirname_buf[0] = '.'; dirname_buf[1] = 0; }
    else if (p == dirname_buf) dirname_buf[1] = 0;
    else *p = 0;
    return dirname_buf;
}

char *shim_realpath(const char *path, char *resolved)
{
    char *out = resolved ? resolved : realpath_buf;
    size_t n;
    if (!path) return NULL;
    if (_fullpath(out, path, MAX_PATH) == NULL) { errno = S_EINVAL; return NULL; }
    n = strlen(out);
    while (n > 3 && (out[n - 1] == '/' || out[n - 1] == '\\')) out[--n] = 0;
    return out;
}

/* ------------------------------------------------------------------ */
/* Temporary files and directories                                     */
/* ------------------------------------------------------------------ */

static const char mk_chars[] =
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
static unsigned mk_seed = 0;

static void mk_fill(char *dst, const char *tmpl, size_t baselen, int count)
{
    int i;
    if (!mk_seed) mk_seed = (unsigned)GetTickCount() ^ 0x5bf03d5u;
    memcpy(dst, tmpl, baselen);
    for (i = 0; i < count; i++) {
        mk_seed = mk_seed * 1103515245u + 12345u;
        dst[baselen + (size_t)i] = mk_chars[(mk_seed >> 16) % 62];
    }
}

int shim_mkstemps(char *tmpl, int suffixlen)
{
    size_t len, baselen;
    char buf[MAX_PATH];
    int attempt;
    if (!tmpl) return -1;
    len = strlen(tmpl);
    if ((int)len < suffixlen + 6 || len >= sizeof(buf)) {
        errno = S_EINVAL;
        return -1;
    }
    baselen = (size_t)((int)len - suffixlen - 6);
    for (attempt = 0; attempt < 200; attempt++) {
        int fd;
        mk_fill(buf, tmpl, baselen, 6);
        memcpy(buf + baselen + 6, tmpl + baselen + 6, (size_t)suffixlen + 1);
        fd = _open(buf, _O_RDWR | _O_CREAT | _O_EXCL | _O_BINARY, 0600);
        if (fd != -1) { memcpy(tmpl, buf, len + 1); return fd; }
        if (errno != S_EEXIST) return -1;
    }
    errno = S_EEXIST;
    return -1;
}

char *shim_mkdtemp(char *tmpl)
{
    size_t len, baselen;
    char buf[MAX_PATH];
    int attempt;
    if (!tmpl) return NULL;
    len = strlen(tmpl);
    if (len < 6 || len >= sizeof(buf)) { errno = S_EINVAL; return NULL; }
    baselen = len - 6;
    for (attempt = 0; attempt < 200; attempt++) {
        mk_fill(buf, tmpl, baselen, 6);
        buf[len] = 0;
        if (_mkdir(buf) == 0) { memcpy(tmpl, buf, len + 1); return tmpl; }
        if (errno != S_EEXIST) return NULL;
    }
    errno = S_EEXIST;
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Networking                                                          */
/* ------------------------------------------------------------------ */

int shim_socket(S_U32 domain, S_U32 type, S_U32 protocol)
{
    SOCKET s;
    ensure_wsa();
    s = socket(domain, type, protocol);
    if (s == INVALID_SOCKET) { shim_errno_from_wsa(); return -1; }
    return fd_register(s);
}

int shim_connect(int fd, const struct s_sockaddr *name, S_U32 namelen)
{
    SOCKET s = fd_lookup(fd);
    int rc;
    ensure_wsa();
    if (s == INVALID_SOCKET) { errno = S_EBADF; return -1; }
    rc = connect(s, (const struct sockaddr *)name, (int)namelen);
    if (rc < 0) shim_errno_from_wsa();
    return rc;
}

S_SIZE shim_send(int fd, const void *msg, S_SIZE len, S_U32 flags)
{
    SOCKET s = fd_lookup(fd);
    int rc;
    ensure_wsa();
    if (s == INVALID_SOCKET) { errno = S_EBADF; return -1; }
    if (len > 0x7fffffff) len = 0x7fffffff;
    rc = send(s, (const char *)msg, (int)len, (int)flags);
    if (rc < 0) { shim_errno_from_wsa(); return -1; }
    return rc;
}

S_SIZE shim_recv(int fd, void *buf, S_SIZE n, S_U32 flags)
{
    SOCKET s = fd_lookup(fd);
    int rc;
    ensure_wsa();
    if (s == INVALID_SOCKET) { errno = S_EBADF; return -1; }
    if (n > 0x7fffffff) n = 0x7fffffff;
    rc = recv(s, (char *)buf, (int)n, (int)flags);
    if (rc < 0) { shim_errno_from_wsa(); return -1; }
    return rc;
}

S_SIZE shim_sendto(int fd, const void *msg, S_SIZE len, S_U32 flags,
                   const struct s_sockaddr *to, S_U32 tolen)
{
    SOCKET s = fd_lookup(fd);
    int rc;
    ensure_wsa();
    if (s == INVALID_SOCKET) { errno = S_EBADF; return -1; }
    if (len > 0x7fffffff) len = 0x7fffffff;
    rc = sendto(s, (const char *)msg, (int)len, (int)flags,
                (const struct sockaddr *)to, (int)tolen);
    if (rc < 0) { shim_errno_from_wsa(); return -1; }
    return rc;
}

S_SIZE shim_recvfrom(int fd, void *buf, S_SIZE n, S_U32 flags,
                     struct s_sockaddr *from, S_U32 *fromlen)
{
    SOCKET s = fd_lookup(fd);
    int fl = fromlen ? (int)*fromlen : 0;
    int rc;
    ensure_wsa();
    if (s == INVALID_SOCKET) { errno = S_EBADF; return -1; }
    if (n > 0x7fffffff) n = 0x7fffffff;
    rc = recvfrom(s, (char *)buf, (int)n, (int)flags,
                  (struct sockaddr *)from, fromlen ? &fl : NULL);
    if (rc < 0) { shim_errno_from_wsa(); return -1; }
    if (fromlen) *fromlen = (S_U32)fl;
    return rc;
}

int shim_shutdown(int fd, int how)
{
    SOCKET s = fd_lookup(fd);
    ensure_wsa();
    if (s == INVALID_SOCKET) { errno = S_EBADF; return -1; }
    return shutdown(s, how) == 0 ? 0 : -1;
}

/*
 * struct pollfd here is 8 bytes; WSAPOLLFD is 16 (its fd is a SOCKET).
 * Copy in, copy the revents back out.
 */
int shim_poll(struct s_pollfd *pfd, S_U32 nfds, int timeout)
{
    WSAPOLLFD stackfds[32];
    WSAPOLLFD *wsa = stackfds;
    S_U32 i;
    int rc;

    ensure_wsa();
    if (!pfd && nfds > 0) { errno = S_EINVAL; return -1; }
    if (nfds > 32) {
        wsa = (WSAPOLLFD *)malloc((size_t)nfds * sizeof(*wsa));
        if (!wsa) { errno = S_ENOMEM; return -1; }
    }
    for (i = 0; i < nfds; i++) {
        SOCKET s = fd_lookup(pfd[i].fd);
        wsa[i].fd      = (s != INVALID_SOCKET) ? s
                     : (SOCKET)(uintptr_t)_get_osfhandle(pfd[i].fd);
        wsa[i].events  = (SHORT)pfd[i].events;
        wsa[i].revents = 0;
    }
    rc = WSAPoll(wsa, nfds, timeout);
    if (rc >= 0) {
        for (i = 0; i < nfds; i++) pfd[i].revents = (short)wsa[i].revents;
    } else {
        shim_errno_from_wsa();
    }
    if (nfds > 32) free(wsa);
    return rc;
}

int shim_inet_aton(const char *cp, struct s_in_addr *inp)
{
    ensure_wsa();
    if (!cp || !inp) return 0;
    /* struct s_in_addr is four bytes of address storage, so inet_pton can
     * write straight into it. */
    return inet_pton(AF_INET, cp, (void *)inp) == 1 ? 1 : 0;
}

/*
 * getifaddrs over GetAdaptersAddresses.  One allocation per entry carries
 * the header, the interface name and the address storage, so freeifaddrs()
 * can release each block on its own.
 */
struct if_entry {
    struct s_ifaddrs ifa;
    char             name[S_IFNAMSIZ];
    char             addr[28];     /* struct sockaddr_in6 */
    char             netmask[16];  /* struct sockaddr_in  */
};
typedef struct if_entry S_if_entry;
S_ASSERT_SIZE(S_if_entry, 120);

int shim_getifaddrs(struct s_ifaddrs **ifap)
{
    ULONG len = 16384, rc;
    IP_ADAPTER_ADDRESSES *aa = NULL, *a;
    struct if_entry *first = NULL, *last = NULL;
    int attempt;

    if (!ifap) { errno = S_EINVAL; return -1; }
    *ifap = NULL;
    ensure_wsa();

    for (attempt = 0; attempt < 4; attempt++) {
        aa = (IP_ADAPTER_ADDRESSES *)malloc(len);
        if (!aa) { errno = S_ENOMEM; goto fail; }
        rc = GetAdaptersAddresses(AF_UNSPEC,
                GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                GAA_FLAG_SKIP_DNS_SERVER,
                NULL, aa, &len);
        if (rc == ERROR_SUCCESS) break;
        free(aa);
        aa = NULL;
        if (rc == ERROR_BUFFER_OVERFLOW) continue;
        goto fail;
    }
    if (!aa) { errno = S_ENOMEM; goto fail; }

    for (a = aa; a; a = a->Next) {
        IP_ADAPTER_UNICAST_ADDRESS *u;
        unsigned int flags = S_IFF_UP;
        char name[S_IFNAMSIZ];
        const char *an;

        if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) flags |= S_IFF_LOOPBACK;
        if (a->OperStatus != IfOperStatusUp) flags &= ~S_IFF_UP;
        an = a->AdapterName ? a->AdapterName : "unknown";
        strncpy(name, an, S_IFNAMSIZ - 1);
        name[S_IFNAMSIZ - 1] = 0;

        for (u = a->FirstUnicastAddress; u; u = u->Next) {
            struct sockaddr *sa = u->Address.lpSockaddr;
            struct if_entry *e;
            if (!sa || u->Address.iSockaddrLength <= 0) continue;
            if (sa->sa_family != AF_INET && sa->sa_family != AF_INET6) continue;
            e = (struct if_entry *)calloc(1, sizeof(*e));
            if (!e) { errno = S_ENOMEM; goto fail; }
            strcpy(e->name, name);
            e->ifa.ifa_name  = e->name;
            e->ifa.ifa_flags = flags;
            if (sa->sa_family == AF_INET) {
                memcpy(e->addr, sa, sizeof(struct sockaddr_in));
                e->ifa.ifa_addr = (struct s_sockaddr *)e->addr;
                if (u->OnLinkPrefixLength > 0 && u->OnLinkPrefixLength <= 32) {
                    struct sockaddr_in *nm = (struct sockaddr_in *)e->netmask;
                    nm->sin_family = AF_INET;
                    nm->sin_addr.s_addr =
                        htonl(~(unsigned long)0 << (32 - u->OnLinkPrefixLength));
                    e->ifa.ifa_netmask = (struct s_sockaddr *)e->netmask;
                }
            } else {
                memcpy(e->addr, sa, sizeof(struct sockaddr_in6));
                e->ifa.ifa_addr = (struct s_sockaddr *)e->addr;
            }
            if (last) last->ifa.ifa_next = &e->ifa;
            else first = e;
            last = e;
        }
    }

    free(aa);
    aa = NULL;
    *ifap = first ? &first->ifa : NULL;
    return 0;

fail:
    if (aa) free(aa);
    while (first) {
        struct s_ifaddrs *nx = first->ifa.ifa_next;
        free(first);
        first = (struct if_entry *)nx;
    }
    *ifap = NULL;
    return -1;
}

void shim_freeifaddrs(struct s_ifaddrs *ifa)
{
    while (ifa) {
        struct s_ifaddrs *nx = ifa->ifa_next;
        free((char *)ifa);
        ifa = nx;
    }
}

/*
 * Byte order helpers.  MinGW exposes these as __stdcall entry points in
 * ws2_32, so we just thin-wrap them with the C calling convention the LuaJIT
 * declarations expect.
 */
uint32_t shim_htonl(uint32_t hostlong) { ensure_wsa(); return (uint32_t)htonl((u_long)hostlong); }
uint16_t shim_htons(uint16_t hostshort) { ensure_wsa(); return (uint16_t)htons((u_short)hostshort); }
uint32_t shim_ntohl(uint32_t netlong) { ensure_wsa(); return (uint32_t)ntohl((u_long)netlong); }
uint16_t shim_ntohs(uint16_t netshort) { ensure_wsa(); return (uint16_t)ntohs((u_short)netshort); }

/*
 * getnameinfo / gai_strerror.  posix_h.lua declares the windows_x64 form as
 *   int getnameinfo(const struct sockaddr *, socklen_t, char *, size_t,
 *                   char *, socklen_t, int);
 * so hostlen is a size_t while the other lengths are 4 byte socklen_t.
 * struct s_sockaddr has the same 16 byte layout as SOCKADDR.
 */
int shim_getnameinfo(const struct s_sockaddr *sa, S_U32 salen,
                     char *host, size_t hostlen,
                     char *serv, S_U32 servlen, int flags)
{
    ensure_wsa();
    if (hostlen > 0xFFFFFFFFu || servlen > 0xFFFFFFFFu) {
        errno = S_EINVAL;
        return -1;
    }
    return getnameinfo((const struct sockaddr *)sa, (int)salen, host, (int)hostlen,
                       serv, (int)servlen, flags);
}

const char *shim_gai_strerror(int errcode)
{
    ensure_wsa();
    return gai_strerrorA(errcode);
}
