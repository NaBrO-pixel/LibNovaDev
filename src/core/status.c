/*
 * libNovaDev - status codes: names, descriptions, OS error mapping.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../internal/nova_internal.h"

#include <errno.h>

typedef struct nova_status_entry {
    nova_status status;
    const char *name;
    const char *description;
} nova_status_entry;

#define NOVA_S(code, desc) {code, #code, desc}

/* Sorted by numeric value (verified by the test suite). */
static const nova_status_entry nova_status_table[] = {
    NOVA_S(NOVA_OK, "success"),
    NOVA_S(NOVA_ERR_UNKNOWN, "unknown error"),
    NOVA_S(NOVA_ERR_INVALID_ARGUMENT, "invalid argument"),
    NOVA_S(NOVA_ERR_OUT_OF_MEMORY, "out of memory"),
    NOVA_S(NOVA_ERR_OUT_OF_RANGE, "value out of range"),
    NOVA_S(NOVA_ERR_OVERFLOW, "arithmetic overflow"),
    NOVA_S(NOVA_ERR_NOT_FOUND, "not found"),
    NOVA_S(NOVA_ERR_ALREADY_EXISTS, "already exists"),
    NOVA_S(NOVA_ERR_PERMISSION_DENIED, "permission denied"),
    NOVA_S(NOVA_ERR_UNSUPPORTED, "operation not supported"),
    NOVA_S(NOVA_ERR_INVALID_STATE, "invalid state for operation"),
    NOVA_S(NOVA_ERR_BUFFER_TOO_SMALL, "buffer too small"),
    NOVA_S(NOVA_ERR_PARSE, "parse error"),
    NOVA_S(NOVA_ERR_ENCODING, "invalid encoding"),
    NOVA_S(NOVA_ERR_LIMIT_EXCEEDED, "limit exceeded"),
    NOVA_S(NOVA_ERR_INTEGRITY, "integrity check failed"),
    NOVA_S(NOVA_ERR_END_OF_STREAM, "end of stream"),
    NOVA_S(NOVA_ERR_TIMEOUT, "operation timed out"),
    NOVA_S(NOVA_ERR_WOULD_BLOCK, "operation would block"),
    NOVA_S(NOVA_ERR_INTERRUPTED, "interrupted"),
    NOVA_S(NOVA_ERR_CANCELLED, "operation cancelled"),
    NOVA_S(NOVA_ERR_BUSY, "resource busy"),
    NOVA_S(NOVA_ERR_DEADLOCK, "deadlock would occur"),
    NOVA_S(NOVA_ERR_IO, "input/output error"),
    NOVA_S(NOVA_ERR_IS_DIRECTORY, "is a directory"),
    NOVA_S(NOVA_ERR_NOT_DIRECTORY, "not a directory"),
    NOVA_S(NOVA_ERR_NOT_EMPTY, "directory not empty"),
    NOVA_S(NOVA_ERR_NO_SPACE, "no space left on device"),
    NOVA_S(NOVA_ERR_READ_ONLY, "read-only"),
    NOVA_S(NOVA_ERR_TOO_MANY_OPEN_FILES, "too many open files"),
    NOVA_S(NOVA_ERR_NAME_TOO_LONG, "name too long"),
    NOVA_S(NOVA_ERR_CROSS_DEVICE, "cross-device operation"),
    NOVA_S(NOVA_ERR_BROKEN_PIPE, "broken pipe"),
    NOVA_S(NOVA_ERR_CONNECTION_REFUSED, "connection refused"),
    NOVA_S(NOVA_ERR_CONNECTION_RESET, "connection reset by peer"),
    NOVA_S(NOVA_ERR_CONNECTION_ABORTED, "connection aborted"),
    NOVA_S(NOVA_ERR_NOT_CONNECTED, "not connected"),
    NOVA_S(NOVA_ERR_ADDRESS_IN_USE, "address already in use"),
    NOVA_S(NOVA_ERR_ADDRESS_UNAVAILABLE, "address not available"),
    NOVA_S(NOVA_ERR_NETWORK_UNREACHABLE, "network unreachable"),
    NOVA_S(NOVA_ERR_HOST_UNREACHABLE, "host unreachable"),
    NOVA_S(NOVA_ERR_HOST_NOT_FOUND, "host not found"),
    NOVA_S(NOVA_ERR_PROTOCOL, "protocol error"),
    NOVA_S(NOVA_ERR_TLS, "TLS error"),
    NOVA_S(NOVA_ERR_CRYPTO, "cryptographic error"),
};

#undef NOVA_S

static const nova_status_entry *nova_status_lookup(nova_status status)
{
    /* Binary search over the sorted table. */
    size_t lo = 0, hi = NOVA_ARRAY_SIZE(nova_status_table);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int v = (int)nova_status_table[mid].status;
        if (v == (int)status) {
            return &nova_status_table[mid];
        }
        if (v < (int)status) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

const char *nova_status_name(nova_status status)
{
    const nova_status_entry *e = nova_status_lookup(status);
    return e != NULL ? e->name : "NOVA_ERR_UNRECOGNIZED";
}

const char *nova_status_describe(nova_status status)
{
    const nova_status_entry *e = nova_status_lookup(status);
    return e != NULL ? e->description : "unrecognized status code";
}

bool nova_status_is_valid(nova_status status)
{
    return nova_status_lookup(status) != NULL;
}

bool nova_status_is_retryable(nova_status status)
{
    switch (status) {
    case NOVA_ERR_TIMEOUT:
    case NOVA_ERR_WOULD_BLOCK:
    case NOVA_ERR_INTERRUPTED:
    case NOVA_ERR_BUSY:
        return true;
    default:
        return false;
    }
}

nova_status nova_status_from_errno(int e)
{
    if (e == 0) {
        return NOVA_OK;
    }
    /* Not a switch: several errno names alias each other on some platforms
     * (EAGAIN/EWOULDBLOCK, ENOTSUP/EOPNOTSUPP), which would be duplicate
     * case labels. */
    if (e == ENOMEM) return NOVA_ERR_OUT_OF_MEMORY;
    if (e == EINVAL) return NOVA_ERR_INVALID_ARGUMENT;
    if (e == ENOENT) return NOVA_ERR_NOT_FOUND;
    if (e == ESRCH) return NOVA_ERR_NOT_FOUND;
    if (e == EEXIST) return NOVA_ERR_ALREADY_EXISTS;
    if (e == EACCES || e == EPERM) return NOVA_ERR_PERMISSION_DENIED;
    if (e == ERANGE) return NOVA_ERR_OUT_OF_RANGE;
#ifdef EOVERFLOW
    if (e == EOVERFLOW) return NOVA_ERR_OVERFLOW;
#endif
#ifdef ENOTSUP
    if (e == ENOTSUP) return NOVA_ERR_UNSUPPORTED;
#endif
#ifdef EOPNOTSUPP
    if (e == EOPNOTSUPP) return NOVA_ERR_UNSUPPORTED;
#endif
#ifdef ENOSYS
    if (e == ENOSYS) return NOVA_ERR_UNSUPPORTED;
#endif
#ifdef EAFNOSUPPORT
    if (e == EAFNOSUPPORT) return NOVA_ERR_UNSUPPORTED;
#endif
#ifdef EPROTONOSUPPORT
    if (e == EPROTONOSUPPORT) return NOVA_ERR_UNSUPPORTED;
#endif
#ifdef EILSEQ
    if (e == EILSEQ) return NOVA_ERR_ENCODING;
#endif
    if (e == EDOM) return NOVA_ERR_OUT_OF_RANGE;
#ifdef ETIMEDOUT
    if (e == ETIMEDOUT) return NOVA_ERR_TIMEOUT;
#endif
#ifdef EAGAIN
    if (e == EAGAIN) return NOVA_ERR_WOULD_BLOCK;
#endif
#ifdef EWOULDBLOCK
    if (e == EWOULDBLOCK) return NOVA_ERR_WOULD_BLOCK;
#endif
#ifdef EINPROGRESS
    if (e == EINPROGRESS) return NOVA_ERR_WOULD_BLOCK;
#endif
    if (e == EINTR) return NOVA_ERR_INTERRUPTED;
#ifdef ECANCELED
    if (e == ECANCELED) return NOVA_ERR_CANCELLED;
#endif
#ifdef EBUSY
    if (e == EBUSY) return NOVA_ERR_BUSY;
#endif
#ifdef ETXTBSY
    if (e == ETXTBSY) return NOVA_ERR_BUSY;
#endif
#ifdef EDEADLK
    if (e == EDEADLK) return NOVA_ERR_DEADLOCK;
#endif
#ifdef EIO
    if (e == EIO) return NOVA_ERR_IO;
#endif
#ifdef EBADF
    if (e == EBADF) return NOVA_ERR_INVALID_ARGUMENT;
#endif
#ifdef EFAULT
    if (e == EFAULT) return NOVA_ERR_INVALID_ARGUMENT;
#endif
#ifdef EISDIR
    if (e == EISDIR) return NOVA_ERR_IS_DIRECTORY;
#endif
#ifdef ENOTDIR
    if (e == ENOTDIR) return NOVA_ERR_NOT_DIRECTORY;
#endif
#ifdef ENOTEMPTY
    if (e == ENOTEMPTY) return NOVA_ERR_NOT_EMPTY;
#endif
#ifdef ENOSPC
    if (e == ENOSPC) return NOVA_ERR_NO_SPACE;
#endif
#ifdef EDQUOT
    if (e == EDQUOT) return NOVA_ERR_NO_SPACE;
#endif
#ifdef EFBIG
    if (e == EFBIG) return NOVA_ERR_LIMIT_EXCEEDED;
#endif
#ifdef EROFS
    if (e == EROFS) return NOVA_ERR_READ_ONLY;
#endif
#ifdef EMFILE
    if (e == EMFILE) return NOVA_ERR_TOO_MANY_OPEN_FILES;
#endif
#ifdef ENFILE
    if (e == ENFILE) return NOVA_ERR_TOO_MANY_OPEN_FILES;
#endif
#ifdef ENAMETOOLONG
    if (e == ENAMETOOLONG) return NOVA_ERR_NAME_TOO_LONG;
#endif
#ifdef EXDEV
    if (e == EXDEV) return NOVA_ERR_CROSS_DEVICE;
#endif
#ifdef EPIPE
    if (e == EPIPE) return NOVA_ERR_BROKEN_PIPE;
#endif
#ifdef ELOOP
    if (e == ELOOP) return NOVA_ERR_LIMIT_EXCEEDED;
#endif
#ifdef ECONNREFUSED
    if (e == ECONNREFUSED) return NOVA_ERR_CONNECTION_REFUSED;
#endif
#ifdef ECONNRESET
    if (e == ECONNRESET) return NOVA_ERR_CONNECTION_RESET;
#endif
#ifdef ECONNABORTED
    if (e == ECONNABORTED) return NOVA_ERR_CONNECTION_ABORTED;
#endif
#ifdef ENOTCONN
    if (e == ENOTCONN) return NOVA_ERR_NOT_CONNECTED;
#endif
#ifdef EADDRINUSE
    if (e == EADDRINUSE) return NOVA_ERR_ADDRESS_IN_USE;
#endif
#ifdef EADDRNOTAVAIL
    if (e == EADDRNOTAVAIL) return NOVA_ERR_ADDRESS_UNAVAILABLE;
#endif
#ifdef ENETUNREACH
    if (e == ENETUNREACH) return NOVA_ERR_NETWORK_UNREACHABLE;
#endif
#ifdef ENETDOWN
    if (e == ENETDOWN) return NOVA_ERR_NETWORK_UNREACHABLE;
#endif
#ifdef EHOSTUNREACH
    if (e == EHOSTUNREACH) return NOVA_ERR_HOST_UNREACHABLE;
#endif
#ifdef EPROTO
    if (e == EPROTO) return NOVA_ERR_PROTOCOL;
#endif
#ifdef EMSGSIZE
    if (e == EMSGSIZE) return NOVA_ERR_LIMIT_EXCEEDED;
#endif
#ifdef E2BIG
    if (e == E2BIG) return NOVA_ERR_LIMIT_EXCEEDED;
#endif
    return NOVA_ERR_UNKNOWN;
}

nova_status nova_status_from_win32(uint32_t code)
{
    if (code == 0) {
        return NOVA_OK;
    }
    /* Numeric values from <winerror.h> / <winsock2.h>, written literally so
     * this mapping is available (and testable) on every platform. */
    switch (code) {
    case 2:     /* ERROR_FILE_NOT_FOUND */
    case 3:     /* ERROR_PATH_NOT_FOUND */
    case 15:    /* ERROR_INVALID_DRIVE */
    case 1168:  /* ERROR_NOT_FOUND */
    case 126:   /* ERROR_MOD_NOT_FOUND */
    case 127:   /* ERROR_PROC_NOT_FOUND */
        return NOVA_ERR_NOT_FOUND;
    case 4:     /* ERROR_TOO_MANY_OPEN_FILES */
    case 10024: /* WSAEMFILE */
        return NOVA_ERR_TOO_MANY_OPEN_FILES;
    case 5:     /* ERROR_ACCESS_DENIED */
    case 1314:  /* ERROR_PRIVILEGE_NOT_HELD */
    case 10013: /* WSAEACCES */
        return NOVA_ERR_PERMISSION_DENIED;
    case 6:     /* ERROR_INVALID_HANDLE */
    case 87:    /* ERROR_INVALID_PARAMETER */
    case 123:   /* ERROR_INVALID_NAME */
    case 10009: /* WSAEBADF */
    case 10014: /* WSAEFAULT */
    case 10022: /* WSAEINVAL */
        return NOVA_ERR_INVALID_ARGUMENT;
    case 8:     /* ERROR_NOT_ENOUGH_MEMORY */
    case 14:    /* ERROR_OUTOFMEMORY */
    case 1450:  /* ERROR_NO_SYSTEM_RESOURCES */
    case 10055: /* WSAENOBUFS */
        return NOVA_ERR_OUT_OF_MEMORY;
    case 17:    /* ERROR_NOT_SAME_DEVICE */
        return NOVA_ERR_CROSS_DEVICE;
    case 19:    /* ERROR_WRITE_PROTECT */
        return NOVA_ERR_READ_ONLY;
    case 32:    /* ERROR_SHARING_VIOLATION */
    case 33:    /* ERROR_LOCK_VIOLATION */
    case 170:   /* ERROR_BUSY */
        return NOVA_ERR_BUSY;
    case 38:    /* ERROR_HANDLE_EOF */
        return NOVA_ERR_END_OF_STREAM;
    case 109:   /* ERROR_BROKEN_PIPE */
    case 232:   /* ERROR_NO_DATA (pipe being closed) */
        return NOVA_ERR_BROKEN_PIPE;
    case 39:    /* ERROR_HANDLE_DISK_FULL */
    case 112:   /* ERROR_DISK_FULL */
        return NOVA_ERR_NO_SPACE;
    case 50:    /* ERROR_NOT_SUPPORTED */
    case 120:   /* ERROR_CALL_NOT_IMPLEMENTED */
    case 10045: /* WSAEOPNOTSUPP */
    case 10043: /* WSAEPROTONOSUPPORT */
    case 10047: /* WSAEAFNOSUPPORT */
        return NOVA_ERR_UNSUPPORTED;
    case 80:    /* ERROR_FILE_EXISTS */
    case 183:   /* ERROR_ALREADY_EXISTS */
        return NOVA_ERR_ALREADY_EXISTS;
    case 111:   /* ERROR_BUFFER_OVERFLOW */
    case 122:   /* ERROR_INSUFFICIENT_BUFFER */
    case 234:   /* ERROR_MORE_DATA */
        return NOVA_ERR_BUFFER_TOO_SMALL;
    case 145:   /* ERROR_DIR_NOT_EMPTY */
        return NOVA_ERR_NOT_EMPTY;
    case 206:   /* ERROR_FILENAME_EXCED_RANGE */
        return NOVA_ERR_NAME_TOO_LONG;
    case 267:   /* ERROR_DIRECTORY */
        return NOVA_ERR_NOT_DIRECTORY;
    case 258:   /* WAIT_TIMEOUT */
    case 1460:  /* ERROR_TIMEOUT */
    case 10060: /* WSAETIMEDOUT */
        return NOVA_ERR_TIMEOUT;
    case 995:   /* ERROR_OPERATION_ABORTED */
    case 1223:  /* ERROR_CANCELLED */
        return NOVA_ERR_CANCELLED;
    case 997:   /* ERROR_IO_PENDING */
    case 10035: /* WSAEWOULDBLOCK */
    case 10036: /* WSAEINPROGRESS */
        return NOVA_ERR_WOULD_BLOCK;
    case 10004: /* WSAEINTR */
        return NOVA_ERR_INTERRUPTED;
    case 1113:  /* ERROR_NO_UNICODE_TRANSLATION */
        return NOVA_ERR_ENCODING;
    case 23:    /* ERROR_CRC */
        return NOVA_ERR_INTEGRITY;
    case 1117:  /* ERROR_IO_DEVICE */
        return NOVA_ERR_IO;
    case 10040: /* WSAEMSGSIZE */
        return NOVA_ERR_LIMIT_EXCEEDED;
    case 10048: /* WSAEADDRINUSE */
        return NOVA_ERR_ADDRESS_IN_USE;
    case 10049: /* WSAEADDRNOTAVAIL */
        return NOVA_ERR_ADDRESS_UNAVAILABLE;
    case 10050: /* WSAENETDOWN */
    case 10051: /* WSAENETUNREACH */
        return NOVA_ERR_NETWORK_UNREACHABLE;
    case 10053: /* WSAECONNABORTED */
        return NOVA_ERR_CONNECTION_ABORTED;
    case 10054: /* WSAECONNRESET */
        return NOVA_ERR_CONNECTION_RESET;
    case 10057: /* WSAENOTCONN */
        return NOVA_ERR_NOT_CONNECTED;
    case 10061: /* WSAECONNREFUSED */
        return NOVA_ERR_CONNECTION_REFUSED;
    case 10065: /* WSAEHOSTUNREACH */
        return NOVA_ERR_HOST_UNREACHABLE;
    case 11001: /* WSAHOST_NOT_FOUND */
    case 11004: /* WSANO_DATA */
        return NOVA_ERR_HOST_NOT_FOUND;
    case 11002: /* WSATRY_AGAIN */
        return NOVA_ERR_WOULD_BLOCK;
    default:
        return NOVA_ERR_UNKNOWN;
    }
}
