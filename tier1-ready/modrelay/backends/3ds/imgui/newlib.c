/* The few system calls newlib needs for ImGui's text formatting and parsing
 * (vsnprintf, sscanf, strtod) in a 3DS mod, which has no C runtime of its own.
 * ImGui runs on one thread and never touches a file. */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/lock.h>
#include <sys/reent.h>
#include <sys/stat.h>
#include <sys/types.h>

/* newlib's own allocations: number conversions and string streams. */
static uint8_t heap[0x10000] __attribute__((aligned(16)));
static size_t used;

void *_sbrk_r(struct _reent *reent, ptrdiff_t increment) {
    if (increment < 0 || (size_t)increment > sizeof(heap) - used) {
        reent->_errno = ENOMEM;
        return (void *)-1;
    }
    void *start = heap + used;
    used += (size_t)increment;
    return start;
}

void __libc_lock_acquire(_LOCK_T *lock) { (void)lock; }
void __libc_lock_release(_LOCK_T *lock) { (void)lock; }
void __libc_lock_acquire_recursive(_LOCK_RECURSIVE_T *lock) { (void)lock; }
void __libc_lock_release_recursive(_LOCK_RECURSIVE_T *lock) { (void)lock; }

static int no_file(struct _reent *reent) {
    reent->_errno = EBADF;
    return -1;
}

_ssize_t _read_r(struct _reent *reent, int file, void *buffer, size_t size) {
    (void)file, (void)buffer, (void)size;
    return no_file(reent);
}

_ssize_t _write_r(struct _reent *reent, int file, const void *buffer, size_t size) {
    (void)file, (void)buffer, (void)size;
    return no_file(reent);
}

_off_t _lseek_r(struct _reent *reent, int file, _off_t offset, int whence) {
    (void)file, (void)offset, (void)whence;
    return no_file(reent);
}

int _close_r(struct _reent *reent, int file) {
    (void)file;
    return no_file(reent);
}

int _fstat_r(struct _reent *reent, int file, struct stat *status) {
    (void)file, (void)status;
    return no_file(reent);
}

int _isatty_r(struct _reent *reent, int file) {
    (void)file;
    no_file(reent);
    return 0;
}

/* abort() and raise(), which newlib's assertions reach: stop the thread. */
int _getpid_r(struct _reent *reent) {
    (void)reent;
    return 1;
}

int _kill_r(struct _reent *reent, int process, int signal) {
    (void)reent, (void)process, (void)signal;
    return 0;
}

void _exit(int status) {
    (void)status;
    for (;;) __asm__ volatile("bkpt #0");
}
