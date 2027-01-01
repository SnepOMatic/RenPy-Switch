/*
 * switch_live2d.c — Live2D's Cubism Core on the Switch.
 *
 * Takes the place of Ren'Py's src/live2dcsm.c (the functions of live2dcsm.h). Cubism Core
 * is Live2D's own closed library, and it is not part of this port: the user gets the
 * Android arm64 one from Live2D and puts it on the SD card (renpy/gl2/live2d.py has the
 * path). It only calculates: models in, vertices out, so a few C functions are all it
 * needs from Android.
 *
 * Its code is used as it is. The one thing Android code expects that the Switch doesn't
 * have is a pointer in tpidr_el0 (the stack protector's value is behind it), so Ren'Py
 * gets a small stub for each function that sets that register, in whatever thread it's
 * called from, and then jumps to the function.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <malloc.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <switch.h>

#include "live2dcsm.h"
#include "switch_android_elf.h"
#include "switch_live2d.h"

typedef struct {
    size_t offset, size;
    int flags;
} Range;

static AndroidElf library;
static void *library_heap = NULL;
static Range ranges[32];
static int range_count = 0;
static bool loaded = false;

/* ---- What the library calls ----------------------------------------------------------- */

static int a_log_print(int priority, const char *tag, const char *format, ...)
{
    va_list args;
    (void)priority;
    printf("[live2d] %s: ", tag ? tag : "");
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
    fflush(stdout);
    return 1;
}

/* stdout and stderr, whatever the library's idea of a FILE is: both are our log. */
static u8 a_sF[3][152] __attribute__((aligned(16)));
static void *a_stdout = a_sF[1], *a_stderr = a_sF[2];

static int a_fprintf(void *file, const char *format, ...)
{
    va_list args;
    (void)file;
    va_start(args, format);
    int n = vprintf(format, args);
    va_end(args);
    return n;
}

static int a_vfprintf(void *file, const char *format, va_list args) { (void)file; return vprintf(format, args); }
static int a_fputs(const char *text, void *file) { (void)file; return printf("%s", text); }
static int a_fputc(int c, void *file) { (void)file; return putchar(c); }
static size_t a_fwrite(const void *data, size_t size, size_t count, void *file) { (void)file; return fwrite(data, size, count, stdout); }
static int a_fflush(void *file) { (void)file; return fflush(stdout); }

static void a_abort(void)
{
    printf("[live2d] the library called abort()\n");
    fflush(stdout);
    abort();
}

static void a_stack_chk_fail(void)
{
    printf("[live2d] stack corruption detected in the library\n");
    fflush(stdout);
    abort();
}

static int a_zero(void) { return 0; }
static void *a_null(void) { return NULL; }
static const char *a_dlerror(void) { return "not available on the Switch"; }

/* It looks at /proc for the processor's features: there isn't one. */
static int a_open(void) { errno = ENOENT; return -1; }
static long a_read(void) { errno = EBADF; return -1; }

static int a_once(u32 *once, void (*function)(void))
{
    for (;;) {
        u32 state = 0;
        if (__atomic_compare_exchange_n(once, &state, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE)) {
            function();
            __atomic_store_n(once, 2, __ATOMIC_RELEASE);
            return 0;
        }
        if (state == 2)
            return 0;
        svcSleepThread(100000);
    }
}

static unsigned long a_getauxval(unsigned long type)
{
    return type == 16 ? 0xfb : 0;   /* AT_HWCAP of the Cortex-A57. */
}

static int *a_errno(void) { return &errno; }

static int64_t a_missing(const char *name)
{
    printf("[live2d] the library called %s(), which isn't available\n", name);
    fflush(stdout);
    errno = ENOSYS;
    return -1;
}

typedef struct {
    const char *name;
    void *address;
} Symbol;

#define S(name) { #name, (void *)(uintptr_t)&name }
#define A(name, function) { #name, (void *)(uintptr_t)&function }

static const Symbol symbols[] = {
    A(__android_log_print, a_log_print), A(__sF, a_sF), A(stdout, a_stdout), A(stderr, a_stderr),
    A(fprintf, a_fprintf), A(vfprintf, a_vfprintf), A(fputs, a_fputs), A(fputc, a_fputc), A(fwrite, a_fwrite), A(fflush, a_fflush),
    A(abort, a_abort), A(__stack_chk_fail, a_stack_chk_fail), A(__errno, a_errno), A(pthread_once, a_once),
    A(__cxa_atexit, a_zero), A(__cxa_finalize, a_zero), A(getauxval, a_getauxval),
    A(dlopen, a_null), A(dlsym, a_null), A(dlclose, a_zero), A(dlerror, a_dlerror),
    A(open, a_open), A(__open_2, a_open), A(read, a_read), A(__read_chk, a_read), A(close, a_zero),
    S(malloc), S(calloc), S(realloc), S(free),
    S(memcpy), S(memmove), S(memset), S(memcmp), S(memchr), S(strlen), S(strnlen), S(strcmp), S(strncmp), S(strstr), S(strchr),
    S(snprintf), S(vsnprintf), S(printf), S(puts), S(qsort),
    S(acosf), S(asinf), S(atanf), S(atan2f), S(cosf), S(sinf), S(tanf), S(sincosf), S(expf), S(logf), S(powf), S(fmodf), S(sqrtf),
    S(cos), S(sin), S(sincos), S(atan2), S(pow), S(fmod), S(sqrt),
};

static uint64_t resolve(const char *name, void *user)
{
    (void)user;
    for (size_t i = 0; i < sizeof(symbols) / sizeof(symbols[0]); i++) {
        if (strcmp(symbols[i].name, name) == 0)
            return (uint64_t)symbols[i].address;
    }
    return 0;
}

static void report_missing(const char *name, void *user)
{
    (void)user;
    printf("[live2d] not available: %s()\n", name);
}

/* ---- Loading ------------------------------------------------------------------------------ */

static bool find_ranges(void)
{
    size_t start = 0;
    int flags = android_elf_page_flags(&library, 0);
    range_count = 0;
    for (size_t at = ANDROID_ELF_PAGE; at <= library.image_size; at += ANDROID_ELF_PAGE) {
        const int now = at < library.image_size ? android_elf_page_flags(&library, at) : -1;
        if (now == flags)
            continue;
        if (range_count == (int)(sizeof(ranges) / sizeof(ranges[0])))
            return false;
        ranges[range_count++] = (Range){ start, at - start, flags };
        start = at;
        flags = now;
    }
    return true;
}

/* False if some of it is still mapped: that heap block can't be used again then. Piece by
   piece, as the kernel wants all pages of a call in the same state. */
static bool unmap(void)
{
    bool ok = true;
    for (int i = range_count - 1; i >= 0; i--) {
        ok = R_SUCCEEDED(svcUnmapProcessCodeMemory(envGetOwnProcessHandle(), library.base + ranges[i].offset,
                                                   (u64)library_heap + ranges[i].offset, ranges[i].size)) && ok;
    }
    return ok;
}

static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    uint8_t *data = NULL;
    fseek(f, 0, SEEK_END);
    const long length = ftell(f);
    rewind(f);
    if (length > 0 && length < 64 * 1024 * 1024 && (data = malloc(length)) != NULL && fread(data, 1, length, f) != (size_t)length) {
        free(data);
        data = NULL;
    }
    fclose(f);
    *size = data ? (size_t)length : 0;
    return data;
}

void *load_live2d_object(const char *path)
{
    char error[200] = "";
    size_t file_size = 0;
    Result rc = 0;

    if (loaded)
        return &library;
    if (envGetOwnProcessHandle() == INVALID_HANDLE) {
        printf("[live2d] the homebrew loader doesn't allow loading code\n");
        return NULL;
    }
    uint8_t *file = read_file(path, &file_size);
    if (!file) {
        printf("[live2d] can't read %s\n", path);
        return NULL;
    }

    const size_t size = android_elf_measure(file, file_size, error, sizeof(error));
    library_heap = size ? memalign(ANDROID_ELF_PAGE, size) : NULL;
    if (!library_heap) {
        printf("[live2d] %s can't be used: %s\n", path, size ? "not enough memory" : error);
        free(file);
        return NULL;
    }
    memset(library_heap, 0, size);

    /* Keep the address free until the library is mapped there. */
    virtmemLock();
    void *address = virtmemFindCodeMemory(size, 0x1000);
    VirtmemReservation *reservation = address ? virtmemAddReservation(address, size) : NULL;
    virtmemUnlock();

    bool ok = reservation != NULL
        && android_elf_load(&library, "libLive2DCubismCore.so", file, file_size, library_heap, (uint64_t)address, error, sizeof(error))
        && android_elf_link(&library, resolve, report_missing, NULL, (uint64_t)&a_missing, error, sizeof(error))
        && find_ranges();
    free(file);

    bool mapped = false;
    if (ok) {
        armDCacheFlush(library_heap, size);
        rc = svcMapProcessCodeMemory(envGetOwnProcessHandle(), (u64)address, (u64)library_heap, size);
        mapped = ok = R_SUCCEEDED(rc);
        for (int i = 0; ok && i < range_count; i++) {
            if (ranges[i].flags == 0)
                continue;   /* A gap. */
            const u32 perm = (ranges[i].flags & ANDROID_ELF_W) ? Perm_Rw : ((ranges[i].flags & ANDROID_ELF_X) ? Perm_Rx : Perm_R);
            rc = svcSetProcessMemoryPermission(envGetOwnProcessHandle(), (u64)address + ranges[i].offset, ranges[i].size, perm);
            ok = R_SUCCEEDED(rc);
        }
        if (!ok)
            snprintf(error, sizeof(error), "mapping its code failed (0x%x)", rc);
    }

    virtmemLock();
    if (reservation)
        virtmemRemoveReservation(reservation);
    virtmemUnlock();

    if (!ok) {
        printf("[live2d] %s can't be used: %s\n", path, error[0] ? error : "no free address");
        if (!mapped || unmap())
            free(library_heap);
        library_heap = NULL;
        return NULL;
    }

    android_elf_moved(&library);
    for (int i = 0; i < range_count; i++) {
        if (ranges[i].flags & ANDROID_ELF_X)
            armICacheInvalidate((uint8_t *)address + ranges[i].offset, ranges[i].size);
    }
    loaded = true;
    printf("[live2d] loaded %s at %p\n", path, address);
    fflush(stdout);

    if (library.init)
        ((void (*)(void))(library.base + library.init))();
    const uint64_t *init_array = (const uint64_t *)(library.base + library.init_array);
    for (uint64_t i = 0; library.init_array && i < library.init_array_count; i++) {
        if (init_array[i] != 0 && init_array[i] != UINT64_MAX)
            ((void (*)(void))init_array[i])();
    }
    return &library;
}

void *load_live2d_function(void *object, const char *name)
{
    return object ? (void *)android_elf_stub(&library, name) : NULL;
}

/* Only the web version has something to do here. */
void deallocate_live2d_moc(void *moc) { (void)moc; }
void deallocate_live2d_model(void *model) { (void)model; }

void switch_live2d_exit(void)
{
    /* In applet mode the homebrew loader goes on in this process, with this heap. */
    if (loaded) {
        loaded = false;
        unmap();
    }
}
