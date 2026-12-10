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
/* initguid.h must precede every header that DECLAREs an IID we take the
 * address of, otherwise the GUIDs stay extern and the link fails. */
#include <initguid.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>   /* ShellExecuteW for the ms-settings fallback */
#include <iphlpapi.h>
#include <netioapi.h>
#include <ipexport.h>
#include <icmpapi.h>
#include <wlanapi.h>
#include <roapi.h>
#include <winstring.h>
#include <inspectable.h>
#include <asyncinfo.h>
#include "windows.devices.radios.h"
#include <ole2.h>
#include <oleauto.h>
#include <wbemcli.h>
#include <netlistmgr.h>
#include <nldef.h>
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
/* MinGW has no sockaddr_ll, so the AF_PACKET-ish link entry we synthesise in
 * shim_getifaddrs uses this POD mirror of the Linux layout (20 bytes). */
struct s_sockaddr_ll {
    unsigned short sll_family;
    unsigned short sll_protocol;
    int            sll_ifindex;
    unsigned short sll_hatype;
    unsigned char  sll_pkttype;
    unsigned char  sll_halen;
    unsigned char  sll_addr[8];
};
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
typedef struct s_sockaddr_ll S_sockaddr_ll;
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
S_ASSERT_SIZE(S_sockaddr_ll, 20);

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
/* Link-layer sentinel for the synthesised AF_PACKET-ish entry.  posix_h.lua
 * declares AF_PACKET as 0 on windows_x64 (collides with AF_UNSPEC) and has no
 * AF_LINK at all, so we pick a value that is neither AF_INET (2) nor AF_INET6
 * (23) and therefore routes through NetInfo:_process_ifaddr. */
#define S_AF_LINK      17
/* Private bit: the adapter reports IF_TYPE_IEEE80211.  No Linux IFF_* flag
 * occupies 0x4000, and netinfo.lua only tests IFF_UP/IFF_LOOPBACK. */
#define S_IFF_WIRELESS 0x4000u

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
        /* KOReader's Lua opens downloads with io.open(path, "w") and then feeds
         * them to ltn12.sink.file, i.e. it relies on the POSIX convention that
         * bytes reach the file untouched.  UCRT's default file mode is text,
         * which rewrites every \n as \r\n, so a tar.gz lands on disk a few
         * percent larger and gzip rejects it ("invalid compressed data--format
         * violated").  The mode is process-wide CRT state, and this shim is the
         * only Windows-specific module guaranteed to be loaded before any
         * transfer runs, so flip it here rather than patching each call site. */
        _set_fmode(_O_BINARY);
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
 *
 * Besides the AF_INET/AF_INET6 unicast entries, every adapter that has a
 * physical address also gets one S_AF_LINK entry carrying a sockaddr_ll.
 * That mirrors the Linux AF_PACKET entry ffi/netinfo.lua expects, which is
 * where the interface index and the MAC address come from.
 */
struct if_entry {
    struct s_ifaddrs ifa;
    char             name[S_IFNAMSIZ];
    char             addr[28];     /* struct sockaddr_in6 / sockaddr_ll */
    char             netmask[16];  /* struct sockaddr_in  */
};
typedef struct if_entry S_if_entry;
S_ASSERT_SIZE(S_if_entry, 120);

/*
 * Pick the name Lua sees.  AdapterName is a GUID and blows past IFNAMSIZ,
 * which leaves truncated strings that match nothing the user recognises.
 * FriendlyName ("Wi-Fi") is what the network panel should show, so prefer it
 * and fall back to the GUID when it is absent or not representable.
 */
static void adapter_name(const IP_ADAPTER_ADDRESSES *a, char *out, size_t outsz)
{
    int n = 0;
    out[0] = 0;
    if (a->FriendlyName && a->FriendlyName[0]) {
        n = WideCharToMultiByte(CP_UTF8, 0, a->FriendlyName, -1,
                                out, (int)outsz - 1, NULL, NULL);
    }
    if (n <= 0) {
        strncpy(out, a->AdapterName ? a->AdapterName : "unknown", outsz - 1);
        out[outsz - 1] = 0;
    }
}

static void link_entry(struct if_entry *e, const IP_ADAPTER_ADDRESSES *a,
                       unsigned int flags, const char *name)
{
    struct s_sockaddr_ll *sl = (struct s_sockaddr_ll *)e->addr;
    strcpy(e->name, name);
    e->ifa.ifa_name  = e->name;
    e->ifa.ifa_flags = flags;
    sl->sll_family   = S_AF_LINK;
    sl->sll_ifindex  = (int)(a->IfIndex ? a->IfIndex : a->Ipv6IfIndex);
    sl->sll_hatype   = (unsigned short)a->IfType;
    sl->sll_halen    = a->PhysicalAddressLength <= 8
                     ? (unsigned char)a->PhysicalAddressLength : 8;
    memcpy(sl->sll_addr, a->PhysicalAddress, sl->sll_halen);
    e->ifa.ifa_addr = (struct s_sockaddr *)sl;
}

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
        struct if_entry *e;

        if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) flags |= S_IFF_LOOPBACK;
        if (a->IfType == IF_TYPE_IEEE80211) flags |= S_IFF_WIRELESS;
        if (a->OperStatus != IfOperStatusUp) flags &= ~S_IFF_UP;
        adapter_name(a, name, sizeof(name));

        /* Link-layer entry first: netinfo.lua keys interfaces by name, and
         * the unicast entries below carry the identical name string. */
        if (a->PhysicalAddressLength > 0) {
            e = (struct if_entry *)calloc(1, sizeof(*e));
            if (!e) { errno = S_ENOMEM; goto fail; }
            link_entry(e, a, flags, name);
            if (last) last->ifa.ifa_next = &e->ifa;
            else first = e;
            last = e;
        }

        for (u = a->FirstUnicastAddress; u; u = u->Next) {
            struct sockaddr *sa = u->Address.lpSockaddr;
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


/* ==================================================================
 * Windows networking helpers
 *
 * KOReader's network stack is written against Linux facilities that do
 * not exist here: /proc/net/route for the default gateway, raw ICMP
 * sockets for ping (which need admin rights), /sys/class/net for radio
 * and carrier state, and wpa_supplicant for SSID and association.
 * The entry points below expose the equivalent Win32 APIs with the
 * plain C calling convention the ffi.C proxy expects.
 * ================================================================== */

/* MinGW does not define the icmp_echo_reply success status. */
#define S_IP_STATUS_SUCCESS 0

/*
 * Maps a POSIX-style interface name (the UTF-8 FriendlyName that
 * shim_getifaddrs publishes) back to a Windows ifindex.  Returns 0 when
 * the name is NULL, empty, or unknown.
 */
static unsigned int ifindex_by_name(const char *name)
{
    ULONG size = 15000, rc, attempt;
    ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                  GAA_FLAG_SKIP_DNS_SERVER;
    IP_ADAPTER_ADDRESSES *a = NULL, *p;
    unsigned int idx = 0;

    if (!name || !*name) return 0;
    ensure_wsa();

    /* Same grow loop shape as shim_getifaddrs: the call has to happen at
     * least once, and ERROR_BUFFER_OVERFLOW (111) is not NO_ERROR (0). */
    for (attempt = 0; attempt < 4; attempt++) {
        a = (IP_ADAPTER_ADDRESSES *)malloc(size);
        if (!a) return 0;
        rc = GetAdaptersAddresses(AF_UNSPEC, flags, NULL, a, &size);
        if (rc == ERROR_SUCCESS) break;
        free(a);
        a = NULL;
        if (rc == ERROR_BUFFER_OVERFLOW) {
            size *= 2;
            continue;
        }
        return 0;
    }
    if (!a) return 0;

    for (p = a; p; p = p->Next) {
        char buf[S_IFNAMSIZ];
        adapter_name(p, buf, sizeof(buf));
        if (strcmp(buf, name) == 0) { idx = p->IfIndex; break; }
    }
    free(a);
    return idx;
}

/*
 * Default gateway, read from the IP forwarding table instead of
 * /proc/net/route.  Writes the dotted-quad into out and returns its
 * length, or -1 when no default route exists.  When `interface` names a
 * real adapter the search is restricted to it, which is what the Lua
 * caller expects.
 */
int shim_get_default_route(const char *ifname, char *out, int outlen)
{
    MIB_IPFORWARD_TABLE2 *tbl = NULL;
    unsigned int want_idx = ifindex_by_name(ifname);
    ULONG i, best = 0;
    int found = 0;
    DWORD rc;

    if (!out || outlen <= 0) { errno = S_EINVAL; return -1; }
    out[0] = 0;

    rc = GetIpForwardTable2(AF_INET, &tbl);
    if (rc != NO_ERROR || !tbl) return -1;

    for (i = 0; i < tbl->NumEntries; i++) {
        const MIB_IPFORWARD_ROW2 *r = &tbl->Table[i];
        if (r->DestinationPrefix.PrefixLength != 0) continue;
        if (r->Loopback) continue;
        if (r->NextHop.Ipv4.sin_family != AF_INET) continue;
        if (r->NextHop.Ipv4.sin_addr.s_addr == 0) continue;
        if (want_idx && r->InterfaceIndex != want_idx) continue;
        if (!found || r->Metric < tbl->Table[best].Metric) {
            best = i;
            found = 1;
        }
    }

    rc = (DWORD)-1;
    if (found) {
        const MIB_IPFORWARD_ROW2 *r = &tbl->Table[best];
        if (inet_ntop(AF_INET, &r->NextHop.Ipv4.sin_addr, out,
                      (socklen_t)outlen) != NULL) {
            out[outlen - 1] = 0;
            rc = (DWORD)strlen(out);
        }
    }
    FreeMibTable(tbl);
    return (int)rc;
}

/*
 * ICMP echo via IcmpSendEcho2 -- works unprivileged, unlike the SOCK_RAW
 * path in Device:ping4.  Returns 1 on a reply, 0 on timeout or no answer,
 * and -1 when the ICMP subsystem itself could not be used (errno set);
 * stores the round trip in *rtt_ms.
 *
 * The reply buffer has to hold an ICMP_ECHO_REPLY, the echoed payload and
 * the original IP header.  Handing it a bare struct makes every send fail
 * with IP_GENERAL_FAILURE (11050), which looks exactly like a dead host.
 */
int shim_icmp_ping(const char *ip, unsigned int timeout_ms, unsigned int *rtt_ms)
{
    HANDLE h;
    S_in_addr dst;
    union {
        ICMP_ECHO_REPLY reply;
        char buf[sizeof(ICMP_ECHO_REPLY) + 64 + 20];
    } rb;
    static const char payload[32] = "koreader-win32-ping";
    DWORD ok, gle;

    if (rtt_ms) *rtt_ms = 0;
    if (!ip || !*ip) { errno = S_EINVAL; return -1; }
    if (timeout_ms == 0) timeout_ms = 2000;
    ensure_wsa();
    if (inet_pton(AF_INET, ip, &dst) != 1) { errno = S_EINVAL; return -1; }

    h = IcmpCreateFile();
    if (h == INVALID_HANDLE_VALUE) { errno = (int)GetLastError(); return -1; }

    memset(&rb, 0, sizeof(rb));
    ok = IcmpSendEcho2(h, NULL, NULL, NULL, dst.a, (LPVOID)payload,
                       (WORD)sizeof(payload), NULL, &rb.reply, sizeof(rb),
                       timeout_ms);
    gle = GetLastError();
    IcmpCloseHandle(h);
    if (ok != 0 && rb.reply.Status == S_IP_STATUS_SUCCESS) {
        if (rtt_ms) *rtt_ms = rb.reply.RoundTripTime;
        return 1;
    }
    /* Nothing answered, as opposed to the subsystem failing: report it as a
     * plain timeout so callers can say "no gateway to ping" accurately. */
    errno = (int)rb.reply.Status ? (int)rb.reply.Status : (int)gle;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Wi-Fi radio / association via wlanapi                              */
/* ------------------------------------------------------------------ */
/*
 * These helpers address the first 802.11 interface the OS reports that
 * is not in the "not ready" state, which is the only sensible target on a
 * desktop machine and matches the single-interface model KOReader uses.
 * They return 0 on success and a Win32 error code otherwise, so the Lua
 * side can log something useful.
 */
typedef struct {
    HANDLE client;
    GUID   guid;
    int    opened;
} wlan_session;

static int wlan_open(wlan_session *s)
{
    DWORD ver = 0, rc;
    PWLAN_INTERFACE_INFO_LIST list = NULL;
    DWORD i;

    memset(s, 0, sizeof(*s));
    rc = WlanOpenHandle(1, NULL, &ver, &s->client);
    if (rc != ERROR_SUCCESS) { memset(s, 0, sizeof(*s)); return (int)rc; }
    s->opened = 1;

    rc = WlanEnumInterfaces(s->client, NULL, &list);
    if (rc != ERROR_SUCCESS || !list) {
        if (list) WlanFreeMemory(list);
        WlanCloseHandle(s->client, NULL);
        memset(s, 0, sizeof(*s));
        return rc ? (int)rc : (int)ERROR_NO_SUCH_DEVICE;
    }
    s->guid = list->InterfaceInfo[0].InterfaceGuid;
    for (i = 0; i < list->dwNumberOfItems; i++) {
        if (list->InterfaceInfo[i].isState != wlan_interface_state_not_ready) {
            s->guid = list->InterfaceInfo[i].InterfaceGuid;
            break;
        }
    }
    WlanFreeMemory(list);
    return 0;
}

static void wlan_close(wlan_session *s)
{
    if (s->opened && s->client) WlanCloseHandle(s->client, NULL);
    memset(s, 0, sizeof(*s));
}

/*
 * Queries one opcode into a caller-supplied POD of known size.  ppData is
 * allocated by wlanapi, so it has to come back out of the API and be
 * released with WlanFreeMemory rather than pointing at caller storage.
 * Returns 0 on success.
 */
static int wlan_query(wlan_session *s, WLAN_INTF_OPCODE op, void *buf, DWORD size, DWORD *got)
{
    PVOID data = NULL;
    DWORD len = 0, rc;

    if (got) *got = 0;
    rc = WlanQueryInterface(s->client, &s->guid, op, NULL, &len, &data, NULL);
    if (rc != ERROR_SUCCESS || !data) return (int)(rc ? rc : ERROR_GEN_FAILURE);
    if (len > size) len = size;
    memcpy(buf, data, len);
    WlanFreeMemory(data);
    /* Callers must be able to tell a short read from an exact one: the
     * radio_state opcode silently handed back a 772 byte WLAN_RADIO_STATE
     * where a 4 byte DOT11_RADIO_STATE was expected. */
    if (got) *got = len;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Wi-Fi radio control via WinRT Windows.Devices.Radios                */
/* ------------------------------------------------------------------ */
/*
 * wlanapi cannot switch the radio on current drivers: WlanSetInterface with
 * wlan_intf_opcode_radio_state returns ERROR_INVALID_PARAMETER for every
 * payload size, even though the matching query succeeds.  The WinRT radio
 * API does work from an unprivileged desktop process, so the toggle goes
 * through it.  MinGW's IRadio declarations are wrong in places (get_State
 * takes a RadioState**), so methods are called by vtable index instead of
 * through the generated prototypes.
 */
#define IU_VT_QI             0
#define IU_VT_RELEASE        2
#define RADIO_VT_SET_STATE   6   /* IRadio::SetStateAsync            */
#define RADIO_VT_GET_STATE   9   /* IRadio::get_State                */
#define RADIO_VT_GET_NAME   10   /* IRadio::get_Name                 */
#define RADIO_VT_GET_KIND   11   /* IRadio::get_Kind                 */
#define VVIEW_VT_GET_AT      6   /* IVectorView<T>::GetAt            */
#define VVIEW_VT_GET_SIZE    7   /* IVectorView<T>::get_Size         */
#define AOP_VT_GET_RESULTS   8   /* IAsyncOperation<T>::GetResults   */
#define AINFO_VT_GET_STATUS  7   /* IAsyncInfo::get_Status           */

/* AsyncStatus, spelled out because MinGW's enumerators are unprefixed. */
#define ASYNC_STARTED   0
#define ASYNC_COMPLETED 1

typedef HRESULT (STDMETHODCALLTYPE *vt_int_getter)(void *, int *);
typedef HRESULT (STDMETHODCALLTYPE *vt_u32_getter)(void *, unsigned int *);
typedef HRESULT (STDMETHODCALLTYPE *vt_hstr_getter)(void *, HSTRING *);
typedef HRESULT (STDMETHODCALLTYPE *vt_set_state)(void *, int, void **);
typedef HRESULT (STDMETHODCALLTYPE *vt_get_at)(void *, unsigned int, void **);
typedef HRESULT (STDMETHODCALLTYPE *vt_results_int)(void *, int *);
typedef HRESULT (STDMETHODCALLTYPE *vt_results_obj)(void *, void **);
typedef HRESULT (STDMETHODCALLTYPE *vt_release)(void *);
typedef HRESULT (STDMETHODCALLTYPE *vt_query)(void *, REFIID, void **);

static inline void **vtbl_of(void *obj)
{
    return *(void ***)obj;
}
#define VT_SLOT(obj, i) (vtbl_of(obj)[i])

static void radios_release(void *obj)
{
    if (obj) ((vt_release)VT_SLOT(obj, IU_VT_RELEASE))(obj);
}

/*
 * Polls an IAsyncOperation until it leaves the Started state and returns the
 * AsyncStatus, or -1.  The operation must not be closed here: calling
 * GetResults afterwards fails with E_UNEXPECTED.
 */
static int radios_wait(void *op)
{
    IAsyncInfo *info = NULL;
    void **ivtbl;
    HRESULT hr;
    int status = -1, i;

    if (!op) return -1;
    hr = ((vt_query)VT_SLOT(op, IU_VT_QI))(op, &IID_IAsyncInfo, (void **)&info);
    if (FAILED(hr) || !info) return -1;
    ivtbl = vtbl_of(info);
    for (i = 0; i < 200; i++) {
        hr = ((vt_int_getter)ivtbl[AINFO_VT_GET_STATUS])(info, &status);
        if (FAILED(hr) || status != ASYNC_STARTED) break;
        Sleep(50);
    }
    radios_release(info);
    return status;
}

static CRITICAL_SECTION radios_cs;
static LONG radios_cs_ready = 0;
static void *radios_statics;          /* IRadioStatics*, lives for the process */
static int radios_statics_failed;
static int radios_access = -1;        /* RadioAccessStatus of the factory */

static void radios_lock(void)
{
    if (InterlockedCompareExchange(&radios_cs_ready, 1, 0) == 0)
        InitializeCriticalSection(&radios_cs);
    EnterCriticalSection(&radios_cs);
}

static void radios_unlock(void) { LeaveCriticalSection(&radios_cs); }

/*
 * Cached IRadioStatics factory, or NULL when WinRT is unavailable (no
 * runtime, blocked by policy, ...).  RoInitialize returning
 * RPC_E_CHANGED_MODE only means the host process already picked another
 * apartment model, which is fine -- but then we must not uninitialise it.
 */
static void *radios_factory(void)
{
    __x_ABI_CWindows_CDevices_CRadios_CIRadioStatics *st = NULL;
    __FIAsyncOperation_1_RadioAccessStatus *aop = NULL;
    HSTRING cls = NULL;
    HRESULT hr;

    radios_lock();
    if (radios_statics || radios_statics_failed) {
        void *cached = radios_statics;
        radios_unlock();
        return cached;
    }

    /* NOTE: S_FALSE must be accepted. It means the process already has a
     * multithreaded apartment, which is exactly what the WMI backlight probe
     * leaves behind when the frontlight runs first -- treating it as a failure
     * made radio control look unavailable and degraded the Wi-Fi toggle to
     * opening ms-settings. RPC_E_CHANGED_MODE means someone else picked a
     * different apartment model; WinRT calls still work from our threads, so we
     * accept that too but must not uninitialise the apartment on the way out. */
    hr = RoInitialize(RO_INIT_MULTITHREADED);
    if (hr != S_OK && hr != S_FALSE && hr != RPC_E_CHANGED_MODE) {
        radios_statics_failed = 1;
        radios_unlock();
        return NULL;
    }

    hr = WindowsCreateString(RuntimeClass_Windows_Devices_Radios_Radio,
                             (UINT32)wcslen(RuntimeClass_Windows_Devices_Radios_Radio), &cls);
    if (SUCCEEDED(hr)) {
        hr = RoGetActivationFactory(cls, &IID___x_ABI_CWindows_CDevices_CRadios_CIRadioStatics,
                                    (void **)&st);
    }
    if (cls) WindowsDeleteString(cls);
    if (FAILED(hr) || !st) {
        radios_statics_failed = 1;
        radios_unlock();
        return NULL;
    }

    /* Grant is per-process and remembered by the OS, so ask exactly once. */
    hr = st->lpVtbl->RequestAccessAsync(st, &aop);
    if (SUCCEEDED(hr) && aop) {
        int acc = -1;
        if (radios_wait(aop) == ASYNC_COMPLETED &&
            ((vt_results_int)VT_SLOT(aop, AOP_VT_GET_RESULTS))(aop, &acc) == S_OK) {
            radios_access = acc;
        }
        radios_release(aop);
    }

    radios_statics = st;
    radios_unlock();
    return st;
}

/*
 * A fresh IRadio* for the Wi-Fi adapter, or NULL.  Matched on RadioKind
 * because adapter names are host specific.  The pointer is deliberately not
 * cached: it goes stale as soon as the device is disabled or unplugged.
 * Caller releases it.
 */
static void *radios_wifi(void)
{
    __x_ABI_CWindows_CDevices_CRadios_CIRadioStatics *st;
    __FIAsyncOperation_1___FIVectorView_1_Windows__CDevices__CRadios__CRadio *vop = NULL;
    void *list = NULL, *found = NULL, *radio = NULL;
    unsigned int n = 0, i;
    HRESULT hr;

    st = (__x_ABI_CWindows_CDevices_CRadios_CIRadioStatics *)radios_factory();
    if (!st) return NULL;

    hr = st->lpVtbl->GetRadiosAsync(st, &vop);
    if (FAILED(hr) || !vop) return NULL;
    if (radios_wait(vop) != ASYNC_COMPLETED ||
        ((vt_results_obj)VT_SLOT(vop, AOP_VT_GET_RESULTS))(vop, &list) != S_OK || !list) {
        radios_release(vop);
        return NULL;
    }
    radios_release(vop);

    ((vt_u32_getter)VT_SLOT(list, VVIEW_VT_GET_SIZE))(list, &n);
    for (i = 0; i < n; i++) {
        int kind = -1;

        hr = ((vt_get_at)VT_SLOT(list, VVIEW_VT_GET_AT))(list, i, &radio);
        if (FAILED(hr) || !radio) continue;
        ((vt_int_getter)VT_SLOT(radio, RADIO_VT_GET_KIND))(radio, &kind);
        if (kind == RadioKind_WiFi) {
            found = radio;
            radio = NULL;
            break;
        }
        radios_release(radio);
        radio = NULL;
    }
    radios_release(list);
    return found;
}

/*
 * WinRT radio state as RadioState_*, or -1 when unknown.
 */
static int radios_state(void)
{
    void *radio = radios_wifi();
    int state = -1;

    if (!radio) return -1;
    if (((vt_int_getter)VT_SLOT(radio, RADIO_VT_GET_STATE))(radio, &state) != S_OK)
        state = -1;
    radios_release(radio);
    return state;
}

/*
 * Turns the radio on or off.  Returns 0 on success, ERROR_ACCESS_DENIED when
 * the user or the system refused the grant, and a Win32/COM style code
 * otherwise.
 */
static int radios_set(int on)
{
    void *radio = radios_wifi();
    void *op = NULL;
    int access = -1, status, hr;

    if (!radio) return ERROR_DEVICE_UNREACHABLE;
    hr = (int)((vt_set_state)VT_SLOT(radio, RADIO_VT_SET_STATE))(
        radio, on ? RadioState_On : RadioState_Off, &op);
    if (FAILED(hr) || !op) {
        radios_release(radio);
        return hr ? (int)(hr & 0xffff) : ERROR_GEN_FAILURE;
    }
    status = radios_wait(op);
    if (status == ASYNC_COMPLETED) {
        ((vt_results_int)VT_SLOT(op, AOP_VT_GET_RESULTS))(op, &access);
    }
    radios_release(op);
    radios_release(radio);

    if (status != ASYNC_COMPLETED) return ERROR_GEN_FAILURE;
    if (access == RadioAccessStatus_Allowed) return 0;
    if (access == RadioAccessStatus_DeniedByUser || access == RadioAccessStatus_DeniedBySystem)
        return ERROR_ACCESS_DENIED;
    return ERROR_GEN_FAILURE;
}

/*
 * 1 when the radio can actually be toggled from here, 0 when it cannot (no
 * WinRT, no Wi-Fi radio, or the grant was refused).  The Lua backend uses
 * this to decide between flipping the radio and opening the OS panel.
 */
int shim_wlan_radio_control(void)
{
    if (!radios_factory()) return 0;
    if (radios_access != -1 && radios_access != RadioAccessStatus_Allowed) return 0;
    return radios_wifi() ? 1 : 0;
}

/*
 * Opens the Windows Wi-Fi settings page.  Fallback for the case where the
 * radio cannot be driven programmatically: the user still gets one tap to the
 * real switch.  Returns 1 when the shell accepted the request.
 */
int shim_open_wifi_settings(void)
{
    HINSTANCE h;

    h = ShellExecuteW(NULL, L"open", L"ms-settings:network-wifi", NULL, NULL, SW_SHOWNORMAL);
    return ((INT_PTR)h > 32) ? 1 : 0;
}

/*
 * Radio state.  Returns 1 = on, 0 = off, -1 = unavailable or error.
 *
 * WinRT is the authoritative source: the wlanapi opcode answers with a
 * WLAN_RADIO_STATE struct rather than the DOT11_RADIO_STATE scalar the
 * opcode's documentation suggests, and its per-PHY software state is not
 * always what the user perceives.  The struct read stays as a fallback for
 * hosts where WinRT is unavailable.
 */
int shim_wlan_is_on(const char *ifname)
{
    wlan_session s;
    WLAN_RADIO_STATE rs;
    DOT11_RADIO_STATE radio = dot11_radio_state_unknown;
    DWORD got = 0;
    int state = -1, winrt;

    (void)ifname;
    winrt = radios_state();
    if (winrt == RadioState_On) return 1;
    if (winrt == RadioState_Off || winrt == RadioState_Disabled) return 0;

    if (wlan_open(&s) != 0) return -1;
    if (wlan_query(&s, wlan_intf_opcode_radio_state, &rs, sizeof(rs), &got) == 0 &&
        got == sizeof(rs) && rs.dwNumberOfPhys > 0) {
        radio = rs.PhyRadioState[0].dot11SoftwareRadioState;
    } else if (wlan_query(&s, wlan_intf_opcode_radio_state, &radio, sizeof(radio), &got) != 0 ||
               got != sizeof(radio)) {
        radio = dot11_radio_state_unknown;
    }
    wlan_close(&s);

    if (radio == dot11_radio_state_on) state = 1;
    else if (radio == dot11_radio_state_off) state = 0;
    return state;
}

/*
 * Sets the 802.11 radio.  Returns 0 on success and a Win32 error code
 * otherwise.  Goes through WinRT because WlanSetInterface refuses the radio
 * opcode on current drivers; wlanapi is only tried when the radio cannot be
 * found through the runtime at all.
 */
int shim_wlan_set_radio(const char *ifname, int on)
{
    wlan_session s;
    DOT11_RADIO_STATE radio;
    DWORD got = 0;
    int rc;

    (void)ifname;
    rc = radios_set(on);
    if (rc == 0) return 0;
    if (rc != ERROR_DEVICE_UNREACHABLE) return rc;

    /* No WinRT: last resort, the documented wlanapi path. */
    if (wlan_open(&s) != 0) return rc;
    radio = on ? dot11_radio_state_on : dot11_radio_state_off;
    rc = (int)WlanSetInterface(s.client, &s.guid, wlan_intf_opcode_radio_state,
                               sizeof(radio), (PVOID)&radio, NULL);
    if (rc == 0) {
        WLAN_RADIO_STATE rs;

        if (wlan_query(&s, wlan_intf_opcode_radio_state, &rs, sizeof(rs), &got) == 0 &&
            got == sizeof(rs) && rs.dwNumberOfPhys > 0) {
            rc = (rs.PhyRadioState[0].dot11SoftwareRadioState == radio) ? 0 : ERROR_GEN_FAILURE;
        }
    }
    wlan_close(&s);
    return rc;
}

/*
 * Association state: 1 when connected, 0 otherwise, -1 on error.
 */
int shim_wlan_is_connected(const char *ifname)
{
    wlan_session s;
    WLAN_INTERFACE_STATE st = wlan_interface_state_not_ready;
    DWORD got = 0;
    int connected = -1;

    (void)ifname;
    if (wlan_open(&s) != 0) return -1;
    if (wlan_query(&s, wlan_intf_opcode_interface_state, &st, sizeof(st), &got) == 0 &&
        got == sizeof(st)) {
        connected = (st == wlan_interface_state_connected) ? 1 : 0;
    }
    wlan_close(&s);
    return connected;
}

/*
 * SSID of the current association, copied into out as UTF-8.  Returns its
 * length, 0 for an empty SSID, -1 when unavailable.
 *
 * WlanQueryInterface(wlan_intf_opcode_current_connection) answers
 * ERROR_ACCESS_DENIED for a non-elevated process on some hosts, so the
 * available-network list is used as a fallback: exactly one entry carries
 * WLAN_AVAILABLE_NETWORK_CONNECTED while associated.
 */
static int wlan_copy_ssid(const unsigned char *ssid, DWORD len, char *out, int outlen)
{
    int ulen = (int)len;

    if (ulen < 0) ulen = 0;
    if (ulen > DOT11_SSID_MAX_LENGTH) ulen = DOT11_SSID_MAX_LENGTH;
    if (ulen > outlen - 1) ulen = outlen - 1;
    memcpy(out, ssid, (size_t)ulen);
    out[ulen] = 0;
    return ulen;
}

static int wlan_ssid_from_available(wlan_session *s, char *out, int outlen)
{
    PWLAN_AVAILABLE_NETWORK_LIST list = NULL;
    int n = -1, i;

    if (WlanGetAvailableNetworkList(s->client, &s->guid, 0, NULL, &list) != ERROR_SUCCESS || !list)
        return -1;
    for (i = 0; i < (int)list->dwNumberOfItems; i++) {
        PWLAN_AVAILABLE_NETWORK net = &list->Network[i];

        if (!(net->dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED)) continue;
        n = wlan_copy_ssid(net->dot11Ssid.ucSSID, net->dot11Ssid.uSSIDLength, out, outlen);
        break;
    }
    WlanFreeMemory(list);
    return n;
}

/*
 * Last resort: the Network List Manager reports the profile of the connected
 * network under its friendly name.  Both WlanQueryInterface(current_connection)
 * and WlanGetAvailableNetworkList answer ERROR_ACCESS_DENIED unless the process
 * is elevated *and* Windows location services are on, while NLM answers for any
 * interactive user, so this is what actually yields an SSID on a stock desktop.
 * The network is matched to our radio by comparing INetworkConnection's adapter
 * GUID against the WLAN interface GUID.  Returns the copied length or -1.
 */
static int wlan_guid_eq(const GUID *a, const GUID *b)
{
    return memcmp(a, b, sizeof(GUID)) == 0;
}

static int wlan_ssid_from_nlm(const GUID *adapter, char *out, int outlen)
{
    INetworkListManager *nlm = NULL;
    IEnumNetworks *networks = NULL;
    HRESULT hr;
    int n = -1, co_started = 0;

    if (!adapter) return -1;
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr)) {
        co_started = 1;
    } else if (hr != RPC_E_CHANGED_MODE) {
        return -1;
    }

    hr = CoCreateInstance(&CLSID_NetworkListManager, NULL, CLSCTX_INPROC_SERVER,
                          &IID_INetworkListManager, (void **)&nlm);
    if (FAILED(hr) || !nlm) goto done;

    hr = nlm->lpVtbl->GetNetworks(nlm, NLM_ENUM_NETWORK_CONNECTED, &networks);
    if (FAILED(hr) || !networks) goto done;

    for (;;) {
        INetwork *net = NULL;
        IEnumNetworkConnections *conns = NULL;
        ULONG fetched = 0;
        int matched = 0;

        if (FAILED(networks->lpVtbl->Next(networks, 1, &net, &fetched)) || !fetched || !net)
            break;
        if (SUCCEEDED(net->lpVtbl->GetNetworkConnections(net, &conns)) && conns) {
            for (;;) {
                INetworkConnection *conn = NULL;
                GUID id;

                fetched = 0;
                if (FAILED(conns->lpVtbl->Next(conns, 1, &conn, &fetched)) || !fetched || !conn)
                    break;
                if (SUCCEEDED(conn->lpVtbl->GetAdapterId(conn, &id)) && wlan_guid_eq(&id, adapter))
                    matched = 1;
                conn->lpVtbl->Release(conn);
                if (matched) break;
            }
            conns->lpVtbl->Release(conns);
        }
        if (matched) {
            BSTR name = NULL;

            if (SUCCEEDED(net->lpVtbl->GetName(net, &name)) && name) {
                int used = WideCharToMultiByte(CP_UTF8, 0, name, -1, out, outlen, NULL, NULL);

                if (used > 0) n = (int)strlen(out);
                SysFreeString(name);
            }
            net->lpVtbl->Release(net);
            break;
        }
        net->lpVtbl->Release(net);
    }
    networks->lpVtbl->Release(networks);
done:
    if (nlm) nlm->lpVtbl->Release(nlm);
    if (co_started) CoUninitialize();
    return n;
}

int shim_wlan_ssid(const char *ifname, char *out, int outlen)
{
    wlan_session s;
    WLAN_CONNECTION_ATTRIBUTES ca;
    DWORD got = 0;
    int n = -1;

    if (!out || outlen <= 0) return -1;
    out[0] = 0;
    (void)ifname;
    if (wlan_open(&s) != 0) return -1;

    memset(&ca, 0, sizeof(ca));
    if (wlan_query(&s, wlan_intf_opcode_current_connection, &ca, sizeof(ca), &got) == 0 &&
        got == sizeof(ca) && ca.isState == wlan_interface_state_connected) {
        DOT11_SSID *ssid = &ca.wlanAssociationAttributes.dot11Ssid;
        n = wlan_copy_ssid(ssid->ucSSID, ssid->uSSIDLength, out, outlen);
    } else {
        n = wlan_ssid_from_available(&s, out, outlen);
        if (n < 0) n = wlan_ssid_from_nlm(&s.guid, out, outlen);
    }
    wlan_close(&s);
    return n;
}

/*
 * Drop the current association.  0 on success.
 */
int shim_wlan_disconnect(const char *ifname)
{
    wlan_session s;
    DWORD rc;

    (void)ifname;
    rc = (DWORD)wlan_open(&s);
    if (rc != 0) return (int)rc;
    rc = WlanDisconnect(s.client, &s.guid, NULL);
    wlan_close(&s);
    return (int)rc;
}

/*
 * Reconnect using the first saved Windows profile.  KOReader's "turn wifi
 * on" is a radio toggle, so there is no SSID/password to pass here;
 * relying on the OS profile list is the closest equivalent to the
 * existing Kindle backends.  Returns 0 on success, -1 when there is no
 * profile to reuse.
 */
int shim_wlan_reconnect(const char *ifname)
{
    wlan_session s;
    WLAN_CONNECTION_PARAMETERS cp;
    PWLAN_PROFILE_INFO_LIST plist = NULL;
    WCHAR first_profile[WLAN_MAX_NAME_LENGTH + 1];
    DWORD rc, i;
    int have = 0;

    (void)ifname;
    rc = (DWORD)wlan_open(&s);
    if (rc != 0) return (int)rc;

    rc = WlanGetProfileList(s.client, &s.guid, NULL, &plist);
    if (rc == ERROR_SUCCESS && plist) {
        for (i = 0; i < plist->dwNumberOfItems; i++) {
            const WLAN_PROFILE_INFO *pi = &plist->ProfileInfo[i];
            SIZE_T len = lstrlenW(pi->strProfileName);
            if (len > 0 && len <= WLAN_MAX_NAME_LENGTH) {
                memcpy(first_profile, pi->strProfileName, len * sizeof(WCHAR));
                first_profile[len] = 0;
                have = 1;
                break;
            }
        }
        WlanFreeMemory(plist);
    }
    if (!have) {
        wlan_close(&s);
        return -1;
    }

    memset(&cp, 0, sizeof(cp));
    cp.wlanConnectionMode = wlan_connection_mode_profile;
    cp.strProfile = first_profile;
    cp.dot11BssType = dot11_BSS_type_infrastructure;
    cp.dwFlags = 0;
    rc = WlanConnect(s.client, &s.guid, &cp, NULL);
    wlan_close(&s);
    return (int)rc;
}

/*
 * Name of the Wi-Fi adapter, as UTF-8 in out; returns its length or -1.
 * Device:getNetworkInterfaceName needs this before any interface
 * enumeration has happened.
 */
int shim_wlan_interface_name(char *out, int outlen)
{
    ULONG size = 15000, rc, attempt;
    ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                  GAA_FLAG_SKIP_DNS_SERVER;
    IP_ADAPTER_ADDRESSES *a = NULL, *p;
    int n = -1;

    if (!out || outlen <= 0) { errno = S_EINVAL; return -1; }
    out[0] = 0;
    ensure_wsa();

    for (attempt = 0; attempt < 4; attempt++) {
        a = (IP_ADAPTER_ADDRESSES *)malloc(size);
        if (!a) return -1;
        rc = GetAdaptersAddresses(AF_UNSPEC, flags, NULL, a, &size);
        if (rc == ERROR_SUCCESS) break;
        free(a);
        a = NULL;
        if (rc == ERROR_BUFFER_OVERFLOW) {
            size *= 2;
            continue;
        }
        return -1;
    }
    if (!a) return -1;

    /* Prefer an operating 802.11 adapter, then any 802.11 adapter. */
    for (p = a; p; p = p->Next) {
        char buf[S_IFNAMSIZ];
        if (p->IfType != IF_TYPE_IEEE80211) continue;
        if (p->OperStatus == IfOperStatusDown && n >= 0) continue;
        adapter_name(p, buf, sizeof(buf));
        if (!buf[0]) continue;
        strncpy(out, buf, (size_t)outlen - 1);
        out[outlen - 1] = 0;
        n = (int)strlen(out);
        if (p->OperStatus != IfOperStatusDown) break;
    }
    free(a);
    return n;
}

/* ------------------------------------------------------------------ */
/* Monitor backlight via WMI (Root\wmi)                                */
/* ------------------------------------------------------------------ */
/*
 * A laptop's internal panel is a WmiMonitorBrightness instance: it
 * exposes CurrentBrightness and the discrete Levels[] array the panel
 * steps through, and the companion WmiMonitorBrightnessMethods class
 * carries WmiSetBrightness(Timeout, Brightness).  State and method are
 * separate WMI objects sharing their InstanceName, so the two are
 * matched on that property (provider enumeration order is not stable).
 *
 * All entry points run on the single Lua thread, so the cached
 * IWbemServices never crosses a thread or apartment boundary.  COM is
 * initialised as the host process pleases: SDL may already have picked
 * an apartment, which is why CoInitializeEx tolerates
 * RPC_E_CHANGED_MODE / RPC_E_TOO_LATE instead of failing on them.
 *
 * CoSetProxyBlanket is not optional here: without an explicit proxy
 * blanket on the cached IWbemServices, every semi-sync query on this
 * machine returns an empty enumerator (S_FALSE from Next) in
 * Root\wmi and in Root\cimv2 alike, even though ConnectServer and
 * ExecQuery report S_OK.  .NET's WMI stack sets the blanket
 * implicitly; a raw C client must do it itself.
 *
 * Return convention follows the koreader_* net helpers: 0 on success,
 * -1 on failure, with the HRESULT available through the last_error
 * entry point.  probe() is the exception: it returns the number of
 * WmiMonitorBrightness instances, 0 when Root\wmi has none (desktop PC
 * without a WMI brightness provider) and -1 on COM/WMI errors.
 */

#define WMI_MAX_LEVELS   1024
#define WMI_MAX_MONITORS 8

static CRITICAL_SECTION wmi_cs;
static LONG wmi_cs_ready = 0;
static IWbemServices *wmi_services;
static HRESULT wmi_last_hr = E_UNEXPECTED;
static int wmi_unsupported;
static int wmi_sec_done;

static void wmi_lock(void)
{
    if (InterlockedCompareExchange(&wmi_cs_ready, 1, 0) == 0)
        InitializeCriticalSection(&wmi_cs);
    EnterCriticalSection(&wmi_cs);
}

static void wmi_unlock(void) { LeaveCriticalSection(&wmi_cs); }

static void wmi_drop_services(void)
{
    if (wmi_services) {
        wmi_services->lpVtbl->Release(wmi_services);
        wmi_services = NULL;
    }
}

static HRESULT wmi_ensure_connected(void)
{
    IWbemLocator *loc = NULL;
    HRESULT hr;

    if (wmi_services) return S_OK;
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE && hr != RPC_E_TOO_LATE)
        return hr;
    /* S_FALSE, RPC_E_CHANGED_MODE and RPC_E_TOO_LATE all mean the process
     * already owns a COM apartment; single-threaded callers can use it as
     * is, and we must not uninitialise someone else's. */
    if (!wmi_sec_done) {
        /* Best effort: some hosts reject CoInitializeSecurity outright
         * (e.g. RPC_E_TOO_LATE when the CLR is loaded); the proxy blanket
         * below is what actually gates result delivery. */
        CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_IMP_LEVEL_IMPERSONATE,
                             RPC_C_AUTHN_LEVEL_CONNECT, NULL, EOAC_NONE, 0);
        wmi_sec_done = 1;
    }
    hr = CoCreateInstance(&CLSID_WbemLocator, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IWbemLocator, (void **)&loc);
    if (FAILED(hr)) return hr;
    hr = loc->lpVtbl->ConnectServer(loc, (BSTR)L"Root\\wmi", NULL, NULL, NULL,
                                    0, NULL, NULL, &wmi_services);
    loc->lpVtbl->Release(loc);
    if (SUCCEEDED(hr)) {
        hr = CoSetProxyBlanket((IUnknown *)wmi_services, RPC_C_AUTHN_WINNT,
                               RPC_C_AUTHZ_NONE, NULL, RPC_C_AUTHN_LEVEL_CALL,
                               RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE);
        if (FAILED(hr)) wmi_drop_services();
    }
    if (FAILED(hr)) wmi_drop_services();
    if (FAILED(hr)) wmi_last_hr = hr;
    return hr;
}

static HRESULT wmi_query(IEnumWbemClassObject **penum, const wchar_t *wql)
{
    HRESULT hr = wmi_ensure_connected();
    if (SUCCEEDED(hr)) {
        hr = wmi_services->lpVtbl->ExecQuery(wmi_services, (BSTR)L"WQL", (BSTR)wql,
                WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                NULL, penum);
        if (FAILED(hr)) wmi_drop_services();
    }
    if (FAILED(hr)) wmi_last_hr = hr;
    return hr;
}

/* 1 on a fresh instance, 0 at end of enumeration, -1 on error. */
static int wmi_enum_next(IEnumWbemClassObject *en, IWbemClassObject **obj)
{
    ULONG got = 0;
    HRESULT hr = en->lpVtbl->Next(en, WBEM_INFINITE, 1, obj, &got);

    if (hr == S_FALSE || !got) {
        *obj = NULL;
        return 0;
    }
    if (FAILED(hr)) {
        *obj = NULL;
        wmi_last_hr = hr;
        return -1;
    }
    return 1;
}

/* The n-th instance of the enumeration, or NULL when it holds fewer. */
static IWbemClassObject *wmi_nth(IEnumWbemClassObject *en, int n)
{
    IWbemClassObject *o = NULL;

    for (int i = 0; i <= n; i++) {
        int r = wmi_enum_next(en, &o);
        if (r != 1) return NULL;
        if (i < n) {
            o->lpVtbl->Release(o);
            o = NULL;
        }
    }
    return o;
}

static int wmi_variant_to_int(const VARIANT *v, int *out)
{
    switch (v->vt & VT_TYPEMASK) {
    case VT_I1:  *out = (char)v->cVal;      break;
    case VT_I2:  *out = v->iVal;            break;
    case VT_I4:  *out = v->lVal;            break;
    case VT_UI1: *out = v->bVal;            break;
    case VT_UI2: *out = v->uiVal;           break;
    case VT_UI4: *out = (int)v->ulVal;      break;
    case VT_R4:  *out = (int)v->fltVal;     break;
    case VT_R8:  *out = (int)v->dblVal;     break;
    default: return -1;
    }
    return 0;
}

static int wmi_get_int(IWbemClassObject *obj, const wchar_t *name, int *out)
{
    VARIANT v;
    HRESULT hr;

    VariantInit(&v);
    hr = obj->lpVtbl->Get(obj, (BSTR)name, 0, &v, NULL, NULL);
    if (SUCCEEDED(hr) && out)
        hr = wmi_variant_to_int(&v, out) ? E_UNEXPECTED : S_OK;
    VariantClear(&v);
    if (FAILED(hr)) wmi_last_hr = hr;
    return SUCCEEDED(hr) ? 0 : -1;
}

static int wmi_get_str(IWbemClassObject *obj, const wchar_t *name,
                       wchar_t *out, int outlen)
{
    VARIANT v;
    int n = -1;

    if (!out || outlen <= 0) return -1;
    out[0] = 0;
    VariantInit(&v);
    if (SUCCEEDED(obj->lpVtbl->Get(obj, (BSTR)name, 0, &v, NULL, NULL)) &&
        v.vt == VT_BSTR && v.bstrVal) {
        wcsncpy(out, v.bstrVal, (size_t)outlen - 1);
        out[outlen - 1] = 0;
        n = (int)wcslen(out);
    }
    VariantClear(&v);
    return n;
}

/*
 * The discrete brightness steps the panel accepts, in provider order.
 * Returns the entries copied (0 when the provider has no Levels array)
 * or -1 on failure.
 */
static int wmi_get_levels(IWbemClassObject *obj, int *levels, int max)
{
    VARIANT v;
    int n = 0;

    VariantInit(&v);
    if (SUCCEEDED(obj->lpVtbl->Get(obj, (BSTR)L"Levels", 0, &v, NULL, NULL)) &&
        (v.vt & ~VT_ARRAY) == VT_UI1 && v.parray) {
        SAFEARRAY *sa = v.parray;
        void *data = NULL;
        long lb, ub, i;

        if (SafeArrayGetLBound(sa, 1, &lb) == S_OK &&
            SafeArrayGetUBound(sa, 1, &ub) == S_OK &&
            SafeArrayAccessData(sa, &data) == S_OK) {
            for (i = lb; i <= ub && n < max; i++)
                levels[n++] = (int)((const unsigned char *)data)[i];
            SafeArrayUnaccessData(sa);
        }
    }
    VariantClear(&v);
    return n;
}

/* Nearest discrete level to `brightness`; an empty table passes through. */
static int wmi_snap(int levels[], int n, int brightness)
{
    int best = -1, bestd = 0;

    for (int i = 0; i < n; i++) {
        int d = brightness - levels[i];
        if (d < 0) d = -d;
        if (best < 0 || d < bestd) {
            best = levels[i];
            bestd = d;
        }
    }
    return best < 0 ? brightness : best;
}

int shim_wmi_brightness_probe(void)
{
    int count = -1;

    wmi_lock();
    if (!wmi_unsupported) {
        for (int attempt = 0; attempt < 2 && count < 0; attempt++) {
            IEnumWbemClassObject *en = NULL;

            if (wmi_query(&en, L"SELECT * FROM WmiMonitorBrightness") != S_OK)
                continue;
            count = 0;
            for (;;) {
                IWbemClassObject *o = NULL;
                if (wmi_enum_next(en, &o) != 1)
                    break;
                o->lpVtbl->Release(o);
                count++;
            }
            en->lpVtbl->Release(en);
            if (count == 0) {
                /* The dynamic Root\wmi provider transiently answers zero
                 * instances after boot and after display-mode changes, so
                 * one empty enumeration is not proof the namespace is
                 * absent: drop the possibly stale connection and retry
                 * once before classifying the host as a desktop without a
                 * WMI brightness provider. */
                count = -1;
                wmi_drop_services();
                Sleep(200);
            }
        }
        if (count == 0)
            wmi_unsupported = 1;
    }
    wmi_unlock();
    return count;
}

int shim_wmi_brightness_info(int idx, int *current, int *level_min,
                             int *level_max, int *level_count)
{
    IEnumWbemClassObject *en = NULL;
    IWbemClassObject *o = NULL;
    int levels[WMI_MAX_LEVELS];
    int rc = -1;

    wmi_lock();
    if (idx >= 0 && wmi_query(&en, L"SELECT * FROM WmiMonitorBrightness") == S_OK) {
        o = wmi_nth(en, idx);
        if (o) {
            int n = wmi_get_levels(o, levels, WMI_MAX_LEVELS);
            if (current && wmi_get_int(o, L"CurrentBrightness", current) == 0) {
                rc = 0;
                if (n > 0) {
                    if (level_min) *level_min = levels[0];
                    if (level_max) *level_max = levels[n - 1];
                }
                if (level_count) *level_count = n;
            }
            o->lpVtbl->Release(o);
        }
        en->lpVtbl->Release(en);
    }
    wmi_unlock();
    return rc;
}

int shim_wmi_brightness_set(int idx, int brightness, int *applied)
{
    IEnumWbemClassObject *en = NULL, *men = NULL;
    IWbemClassObject *o = NULL, *mo = NULL, *cls = NULL, *sig = NULL, *in = NULL;
    IWbemClassObject *mi[WMI_MAX_MONITORS];
    wchar_t name[512] = {0};
    int levels[WMI_MAX_LEVELS];
    int mi_n = 0, mi_pick = -1, target = brightness;
    int rc = -1;

    wmi_lock();
    if (idx >= 0 && wmi_query(&en, L"SELECT * FROM WmiMonitorBrightness") == S_OK &&
        (o = wmi_nth(en, idx))) {
        wmi_get_str(o, L"InstanceName", name, sizeof(name) / sizeof(name[0]));
        int n = wmi_get_levels(o, levels, WMI_MAX_LEVELS);
        if (n > 0)
            target = wmi_snap(levels, n, brightness);
        o->lpVtbl->Release(o);
        o = NULL;

        if (name[0] &&
            wmi_query(&men, L"SELECT * FROM WmiMonitorBrightnessMethods") == S_OK) {
            for (;;) {
                IWbemClassObject *c = NULL;
                if (wmi_enum_next(men, &c) != 1)
                    break;
                if (mi_n < WMI_MAX_MONITORS)
                    mi[mi_n++] = c;
                else
                    c->lpVtbl->Release(c);
            }
            for (int i = 0; i < mi_n; i++) {
                wchar_t mname[512] = {0};
                if (wmi_get_str(mi[i], L"InstanceName", mname, sizeof(mname) / sizeof(mname[0])) >= 0 &&
                    wcscmp(name, mname) == 0) {
                    mi_pick = i;
                    break;
                }
            }
            /* Single-monitor hosts: fall back to the lone method instance. */
            if (mi_pick < 0 && mi_n == 1)
                mi_pick = 0;
            if (mi_pick < 0 && mi_n > 0)
                mi_pick = idx < mi_n ? idx : 0;
        }
    }
    if (mi_pick >= 0) {
        mo = mi[mi_pick];
        /* The documented method-call recipe: take the input signature from
         * GetMethod (spawning from the class object itself would produce
         * an object without the Timeout/Brightness properties), fill it,
         * and ExecMethod against the instance's own __PATH.  WMI maps MOF
         * uint32 to signed VT_I4, and Put's Type argument is a CIMTYPE,
         * so the only hint that survives both quirks is CIM_EMPTY: let
         * the VARIANT describe the value. */
        if (wmi_ensure_connected() == S_OK &&
            wmi_services->lpVtbl->GetObject(wmi_services,
                (BSTR)L"WmiMonitorBrightnessMethods", 0, NULL, &cls, NULL) == S_OK &&
            cls->lpVtbl->GetMethod(cls, (BSTR)L"WmiSetBrightness", 0, &sig, NULL) == S_OK &&
            sig->lpVtbl->SpawnInstance(sig, 0, &in) == S_OK) {
            VARIANT v;
            int ok = 0;

            VariantInit(&v);
            v.vt = VT_I4;
            v.lVal = 1;
            if (in->lpVtbl->Put(in, (BSTR)L"Timeout", 0, &v, CIM_EMPTY) == S_OK) {
                VariantClear(&v);
                VariantInit(&v);
                v.vt = VT_UI1;
                v.bVal = (UCHAR)target;
                if (in->lpVtbl->Put(in, (BSTR)L"Brightness", 0, &v, CIM_EMPTY) == S_OK)
                    ok = 1;
                VariantClear(&v);
            } else {
                VariantClear(&v);
            }
            if (ok) {
                wchar_t path[512];
                IWbemClassObject *outp = NULL;
                HRESULT hr = E_UNEXPECTED;

                if (wmi_get_str(mo, L"__PATH", path, (int)(sizeof(path) / sizeof(path[0]))) >= 0 &&
                    path[0]) {
                    hr = wmi_services->lpVtbl->ExecMethod(wmi_services,
                        (BSTR)path, (BSTR)L"WmiSetBrightness", 0, NULL, in, &outp, NULL);
                    if (outp)
                        outp->lpVtbl->Release(outp);
                    if (FAILED(hr) &&
                        (hr == RPC_E_DISCONNECTED || hr == RPC_E_SERVER_DIED))
                        wmi_drop_services();
                    if (SUCCEEDED(hr)) {
                        /* WmiSetBrightness carries no success code, so the
                         * write is confirmed by re-reading CurrentBrightness;
                         * the dynamic namespace needs a moment to reflect it,
                         * so poll briefly before giving up on the readback. */
                        if (applied) {
                            int seen = -1;

                            for (int wait = 0; wait < 4 && seen != target; wait++) {
                                IEnumWbemClassObject *ren = NULL;
                                IWbemClassObject *ro = NULL;

                                Sleep(150);
                                if (wmi_query(&ren,
                                        L"SELECT * FROM WmiMonitorBrightness") == S_OK) {
                                    ro = wmi_nth(ren, idx);
                                    if (ro)
                                        wmi_get_int(ro, L"CurrentBrightness", &seen);
                                }
                                if (ro) ro->lpVtbl->Release(ro);
                                if (ren) ren->lpVtbl->Release(ren);
                            }
                            *applied = seen;
                            rc = seen >= 0 ? 0 : -1;
                        } else {
                            rc = 0;
                        }
                    }
                }
                if (FAILED(hr))
                    wmi_last_hr = hr;
            }
        }
    }
    if (en) en->lpVtbl->Release(en);
    if (men) men->lpVtbl->Release(men);
    for (int i = 0; i < mi_n; i++)
        mi[i]->lpVtbl->Release(mi[i]);
    if (cls) cls->lpVtbl->Release(cls);
    if (sig) sig->lpVtbl->Release(sig);
    if (in) in->lpVtbl->Release(in);
    wmi_unlock();
    return rc;
}

int shim_wmi_brightness_last_error(void)
{
    int e;

    wmi_lock();
    e = (int)wmi_last_hr;
    wmi_unlock();
    return e;
}
