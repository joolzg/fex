// FEX preload library for handling file operations with simulated positions and
// hex tables.

#define _GNU_SOURCE
#include "fex.h"
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define FEX_DEFAULT_BLOCK_SIZE 4096

static const char hex_table[256][7] = {
    "0x00, ", "0x01, ", "0x02, ", "0x03, ", "0x04, ", "0x05, ", "0x06, ", "0x07, ", "0x08, ",
    "0x09, ", "0x0a, ", "0x0b, ", "0x0c, ", "0x0d, ", "0x0e, ", "0x0f, ", "0x10, ", "0x11, ",
    "0x12, ", "0x13, ", "0x14, ", "0x15, ", "0x16, ", "0x17, ", "0x18, ", "0x19, ", "0x1a, ",
    "0x1b, ", "0x1c, ", "0x1d, ", "0x1e, ", "0x1f, ", "0x20, ", "0x21, ", "0x22, ", "0x23, ",
    "0x24, ", "0x25, ", "0x26, ", "0x27, ", "0x28, ", "0x29, ", "0x2a, ", "0x2b, ", "0x2c, ",
    "0x2d, ", "0x2e, ", "0x2f, ", "0x30, ", "0x31, ", "0x32, ", "0x33, ", "0x34, ", "0x35, ",
    "0x36, ", "0x37, ", "0x38, ", "0x39, ", "0x3a, ", "0x3b, ", "0x3c, ", "0x3d, ", "0x3e, ",
    "0x3f, ", "0x40, ", "0x41, ", "0x42, ", "0x43, ", "0x44, ", "0x45, ", "0x46, ", "0x47, ",
    "0x48, ", "0x49, ", "0x4a, ", "0x4b, ", "0x4c, ", "0x4d, ", "0x4e, ", "0x4f, ", "0x50, ",
    "0x51, ", "0x52, ", "0x53, ", "0x54, ", "0x55, ", "0x56, ", "0x57, ", "0x58, ", "0x59, ",
    "0x5a, ", "0x5b, ", "0x5c, ", "0x5d, ", "0x5e, ", "0x5f, ", "0x60, ", "0x61, ", "0x62, ",
    "0x63, ", "0x64, ", "0x65, ", "0x66, ", "0x67, ", "0x68, ", "0x69, ", "0x6a, ", "0x6b, ",
    "0x6c, ", "0x6d, ", "0x6e, ", "0x6f, ", "0x70, ", "0x71, ", "0x72, ", "0x73, ", "0x74, ",
    "0x75, ", "0x76, ", "0x77, ", "0x78, ", "0x79, ", "0x7a, ", "0x7b, ", "0x7c, ", "0x7d, ",
    "0x7e, ", "0x7f, ", "0x80, ", "0x81, ", "0x82, ", "0x83, ", "0x84, ", "0x85, ", "0x86, ",
    "0x87, ", "0x88, ", "0x89, ", "0x8a, ", "0x8b, ", "0x8c, ", "0x8d, ", "0x8e, ", "0x8f, ",
    "0x90, ", "0x91, ", "0x92, ", "0x93, ", "0x94, ", "0x95, ", "0x96, ", "0x97, ", "0x98, ",
    "0x99, ", "0x9a, ", "0x9b, ", "0x9c, ", "0x9d, ", "0x9e, ", "0x9f, ", "0xa0, ", "0xa1, ",
    "0xa2, ", "0xa3, ", "0xa4, ", "0xa5, ", "0xa6, ", "0xa7, ", "0xa8, ", "0xa9, ", "0xaa, ",
    "0xab, ", "0xac, ", "0xad, ", "0xae, ", "0xaf, ", "0xb0, ", "0xb1, ", "0xb2, ", "0xb3, ",
    "0xb4, ", "0xb5, ", "0xb6, ", "0xb7, ", "0xb8, ", "0xb9, ", "0xba, ", "0xbb, ", "0xbc, ",
    "0xbd, ", "0xbe, ", "0xbf, ", "0xc0, ", "0xc1, ", "0xc2, ", "0xc3, ", "0xc4, ", "0xc5, ",
    "0xc6, ", "0xc7, ", "0xc8, ", "0xc9, ", "0xca, ", "0xcb, ", "0xcc, ", "0xcd, ", "0xce, ",
    "0xcf, ", "0xd0, ", "0xd1, ", "0xd2, ", "0xd3, ", "0xd4, ", "0xd5, ", "0xd6, ", "0xd7, ",
    "0xd8, ", "0xd9, ", "0xda, ", "0xdb, ", "0xdc, ", "0xdd, ", "0xde, ", "0xdf, ", "0xe0, ",
    "0xe1, ", "0xe2, ", "0xe3, ", "0xe4, ", "0xe5, ", "0xe6, ", "0xe7, ", "0xe8, ", "0xe9, ",
    "0xea, ", "0xeb, ", "0xec, ", "0xed, ", "0xee, ", "0xef, ", "0xf0, ", "0xf1, ", "0xf2, ",
    "0xf3, ", "0xf4, ", "0xf5, ", "0xf6, ", "0xf7, ", "0xf8, ", "0xf9, ", "0xfa, ", "0xfb, ",
    "0xfc, ", "0xfd, ", "0xfe, ", "0xff, "};

static const char hex_tableCR[256][7] = {
    "0x00,\n", "0x01,\n", "0x02,\n", "0x03,\n", "0x04,\n", "0x05,\n", "0x06,\n", "0x07,\n",
    "0x08,\n", "0x09,\n", "0x0a,\n", "0x0b,\n", "0x0c,\n", "0x0d,\n", "0x0e,\n", "0x0f,\n",
    "0x10,\n", "0x11,\n", "0x12,\n", "0x13,\n", "0x14,\n", "0x15,\n", "0x16,\n", "0x17,\n",
    "0x18,\n", "0x19,\n", "0x1a,\n", "0x1b,\n", "0x1c,\n", "0x1d,\n", "0x1e,\n", "0x1f,\n",
    "0x20,\n", "0x21,\n", "0x22,\n", "0x23,\n", "0x24,\n", "0x25,\n", "0x26,\n", "0x27,\n",
    "0x28,\n", "0x29,\n", "0x2a,\n", "0x2b,\n", "0x2c,\n", "0x2d,\n", "0x2e,\n", "0x2f,\n",
    "0x30,\n", "0x31,\n", "0x32,\n", "0x33,\n", "0x34,\n", "0x35,\n", "0x36,\n", "0x37,\n",
    "0x38,\n", "0x39,\n", "0x3a,\n", "0x3b,\n", "0x3c,\n", "0x3d,\n", "0x3e,\n", "0x3f,\n",
    "0x40,\n", "0x41,\n", "0x42,\n", "0x43,\n", "0x44,\n", "0x45,\n", "0x46,\n", "0x47,\n",
    "0x48,\n", "0x49,\n", "0x4a,\n", "0x4b,\n", "0x4c,\n", "0x4d,\n", "0x4e,\n", "0x4f,\n",
    "0x50,\n", "0x51,\n", "0x52,\n", "0x53,\n", "0x54,\n", "0x55,\n", "0x56,\n", "0x57,\n",
    "0x58,\n", "0x59,\n", "0x5a,\n", "0x5b,\n", "0x5c,\n", "0x5d,\n", "0x5e,\n", "0x5f,\n",
    "0x60,\n", "0x61,\n", "0x62,\n", "0x63,\n", "0x64,\n", "0x65,\n", "0x66,\n", "0x67,\n",
    "0x68,\n", "0x69,\n", "0x6a,\n", "0x6b,\n", "0x6c,\n", "0x6d,\n", "0x6e,\n", "0x6f,\n",
    "0x70,\n", "0x71,\n", "0x72,\n", "0x73,\n", "0x74,\n", "0x75,\n", "0x76,\n", "0x77,\n",
    "0x78,\n", "0x79,\n", "0x7a,\n", "0x7b,\n", "0x7c,\n", "0x7d,\n", "0x7e,\n", "0x7f,\n",
    "0x80,\n", "0x81,\n", "0x82,\n", "0x83,\n", "0x84,\n", "0x85,\n", "0x86,\n", "0x87,\n",
    "0x88,\n", "0x89,\n", "0x8a,\n", "0x8b,\n", "0x8c,\n", "0x8d,\n", "0x8e,\n", "0x8f,\n",
    "0x90,\n", "0x91,\n", "0x92,\n", "0x93,\n", "0x94,\n", "0x95,\n", "0x96,\n", "0x97,\n",
    "0x98,\n", "0x99,\n", "0x9a,\n", "0x9b,\n", "0x9c,\n", "0x9d,\n", "0x9e,\n", "0x9f,\n",
    "0xa0,\n", "0xa1,\n", "0xa2,\n", "0xa3,\n", "0xa4,\n", "0xa5,\n", "0xa6,\n", "0xa7,\n",
    "0xa8,\n", "0xa9,\n", "0xaa,\n", "0xab,\n", "0xac,\n", "0xad,\n", "0xae,\n", "0xaf,\n",
    "0xb0,\n", "0xb1,\n", "0xb2,\n", "0xb3,\n", "0xb4,\n", "0xb5,\n", "0xb6,\n", "0xb7,\n",
    "0xb8,\n", "0xb9,\n", "0xba,\n", "0xbb,\n", "0xbc,\n", "0xbd,\n", "0xbe,\n", "0xbf,\n",
    "0xc0,\n", "0xc1,\n", "0xc2,\n", "0xc3,\n", "0xc4,\n", "0xc5,\n", "0xc6,\n", "0xc7,\n",
    "0xc8,\n", "0xc9,\n", "0xca,\n", "0xcb,\n", "0xcc,\n", "0xcd,\n", "0xce,\n", "0xcf,\n",
    "0xd0,\n", "0xd1,\n", "0xd2,\n", "0xd3,\n", "0xd4,\n", "0xd5,\n", "0xd6,\n", "0xd7,\n",
    "0xd8,\n", "0xd9,\n", "0xda,\n", "0xdb,\n", "0xdc,\n", "0xdd,\n", "0xde,\n", "0xdf,\n",
    "0xe0,\n", "0xe1,\n", "0xe2,\n", "0xe3,\n", "0xe4,\n", "0xe5,\n", "0xe6,\n", "0xe7,\n",
    "0xe8,\n", "0xe9,\n", "0xea,\n", "0xeb,\n", "0xec,\n", "0xed,\n", "0xee,\n", "0xef,\n",
    "0xf0,\n", "0xf1,\n", "0xf2,\n", "0xf3,\n", "0xf4,\n", "0xf5,\n", "0xf6,\n", "0xf7,\n",
    "0xf8,\n", "0xf9,\n", "0xfa,\n", "0xfb,\n", "0xfc,\n", "0xfd,\n", "0xfe,\n", "0xff,\n"};

/* Global variables for original function pointers */
static orig_open_t     orig_open     = NULL;
static orig_openat_t   orig_openat   = NULL;
static orig_close_t    orig_close    = NULL;
static orig_read_t     orig_read     = NULL;
static orig_fopen_t    orig_fopen    = NULL;
static orig_fclose_t   orig_fclose   = NULL;
static orig_fread_t    orig_fread    = NULL;
static orig_fseek_t    orig_fseek    = NULL;
static orig_ftell_t    orig_ftell    = NULL;
static orig_lseek_t    orig_lseek    = NULL;
static orig_rewind_t   orig_rewind   = NULL;
static orig_fgetpos_t  orig_fgetpos  = NULL;
static orig_fsetpos_t  orig_fsetpos  = NULL;
static orig_fgetc_t    orig_fgetc    = NULL;
static orig_fgets_t    orig_fgets    = NULL;
static orig_getc_t     orig_getc     = NULL;
static orig_ungetc_t   orig_ungetc   = NULL;
static orig_feof_t     orig_feof     = NULL;
static orig_ferror_t   orig_ferror   = NULL;
static orig_clearerr_t orig_clearerr = NULL;
static orig_fileno_t   orig_fileno   = NULL;
static orig_stat_t     orig_stat     = NULL;
static orig_fstat_t    orig_fstat    = NULL;
static orig_fstatat_t  orig_fstatat  = NULL;

typedef ssize_t (*orig_copy_file_range_t)(int fd_in, off64_t *off_in, int fd_out, off64_t *off_out,
                                          size_t len, unsigned int flags);
static orig_copy_file_range_t orig_copy_file_range = NULL;
typedef ssize_t (*orig_splice_t)(int fd_in, off64_t *off_in, int fd_out, off64_t *off_out,
                                 size_t len, unsigned int flags);
static orig_splice_t orig_splice = NULL;
typedef int (*orig_statx_t)(int dirfd, const char *pathname, int flags, unsigned int mask,
                            struct statx *statxbuf);
static orig_statx_t orig_statx = NULL;

/* Debug logging flag */
static int debug_enabled = 0;

/* Simple override flag - return '!' for every character */
static int simple_override = 0;

/* .fex file tracking */
static fex_file_entry_t *fex_files_head  = NULL;
static pthread_mutex_t   fex_files_mutex = PTHREAD_MUTEX_INITIALIZER;

/* Directory file descriptor tracking for openat() */
typedef struct directory_fd_mapping {
    int                          fd;
    char                        *dirpath;
    struct directory_fd_mapping *next;
} directory_fd_mapping_t;

static directory_fd_mapping_t *directory_fd_mappings_head = NULL;
static pthread_mutex_t         directory_mappings_mutex   = PTHREAD_MUTEX_INITIALIZER;

/* Directory tracking functions */
static int add_directory_fd_mapping(int fd, const char *dirpath)
{
    if (fd < 0 || !dirpath) {
        return -1;
    }

    pthread_mutex_lock(&directory_mappings_mutex);

    directory_fd_mapping_t *new_mapping = malloc(sizeof(directory_fd_mapping_t));
    if (!new_mapping) {
        pthread_mutex_unlock(&directory_mappings_mutex);
        return -1;
    }

    new_mapping->fd      = fd;
    new_mapping->dirpath = strdup(dirpath);
    if (!new_mapping->dirpath) {
        free(new_mapping);
        pthread_mutex_unlock(&directory_mappings_mutex);
        return -1;
    }

    new_mapping->next          = directory_fd_mappings_head;
    directory_fd_mappings_head = new_mapping;

    pthread_mutex_unlock(&directory_mappings_mutex);

    fex_log("Added directory mapping: fd %d -> %s\n", fd, dirpath);
    return 0;
}

/* Note: caller must not free/modify returned pointer; intended for single-use
   resolution. A copy of dirpath should be made if it must outlive the call. */
static directory_fd_mapping_t *find_directory_fd_mapping(int fd)
{
    if (fd < 0) {
        return NULL;
    }

    pthread_mutex_lock(&directory_mappings_mutex);

    directory_fd_mapping_t *current = directory_fd_mappings_head;
    while (current) {
        if (current->fd == fd) {
            /* Return while holding lock? To avoid use-after-free, copy needed. */
            pthread_mutex_unlock(&directory_mappings_mutex);
            /* Returning pointer is inherently racy; keep behavior for compatibility.
             */
            return current;
        }
        current = current->next;
    }

    pthread_mutex_unlock(&directory_mappings_mutex);
    return NULL;
}

static void remove_directory_fd_mapping(int fd)
{
    if (fd < 0) {
        return;
    }

    pthread_mutex_lock(&directory_mappings_mutex);

    directory_fd_mapping_t *current = directory_fd_mappings_head;
    directory_fd_mapping_t *prev    = NULL;

    while (current) {
        if (current->fd == fd) {
            if (prev) {
                prev->next = current->next;
            } else {
                directory_fd_mappings_head = current->next;
            }

            free(current->dirpath);
            free(current);
            pthread_mutex_unlock(&directory_mappings_mutex);
            return;
        }
        prev    = current;
        current = current->next;
    }

    pthread_mutex_unlock(&directory_mappings_mutex);
}

/* Read a boolean environment variable. Unset, empty, "0", "false", "no" and
 * "off" (any case) mean off; any other value means on. */
static bool env_flag_enabled(const char *name)
{
    const char *value = getenv(name);
    if (!value || *value == '\0')
        return false;
    return strcmp(value, "0") != 0 && strcasecmp(value, "false") != 0 &&
           strcasecmp(value, "no") != 0 && strcasecmp(value, "off") != 0;
}

/* Initialization function (thread-safe wrapper installed below) */
static void fex_init_impl(void)
{

    /* Check if debug logging is enabled */
    debug_enabled = env_flag_enabled("FEX_DEBUG");

    /* Check if simple override is enabled */
    simple_override = env_flag_enabled("FEX_SIMPLE");
    if (simple_override) {
        fex_log("Simple override mode enabled\n");
    }

    /* Check if status should be printed on exit */
    if (env_flag_enabled("FEX_SHOW_STATUS")) {
        atexit(print_fex_files_status);
    }

    /* Load original function pointers */
    orig_open     = (orig_open_t)dlsym(RTLD_NEXT, "open");
    orig_openat   = (orig_openat_t)dlsym(RTLD_NEXT, "openat");
    orig_close    = (orig_close_t)dlsym(RTLD_NEXT, "close");
    orig_read     = (orig_read_t)dlsym(RTLD_NEXT, "read");
    orig_fopen    = (orig_fopen_t)dlsym(RTLD_NEXT, "fopen");
    orig_fclose   = (orig_fclose_t)dlsym(RTLD_NEXT, "fclose");
    orig_fread    = (orig_fread_t)dlsym(RTLD_NEXT, "fread");
    orig_fseek    = (orig_fseek_t)dlsym(RTLD_NEXT, "fseek");
    orig_ftell    = (orig_ftell_t)dlsym(RTLD_NEXT, "ftell");
    orig_lseek    = (orig_lseek_t)dlsym(RTLD_NEXT, "lseek");
    orig_rewind   = (orig_rewind_t)dlsym(RTLD_NEXT, "rewind");
    orig_fgetpos  = (orig_fgetpos_t)dlsym(RTLD_NEXT, "fgetpos");
    orig_fsetpos  = (orig_fsetpos_t)dlsym(RTLD_NEXT, "fsetpos");
    orig_fgetc    = (orig_fgetc_t)dlsym(RTLD_NEXT, "fgetc");
    orig_fgets    = (orig_fgets_t)dlsym(RTLD_NEXT, "fgets");
    orig_getc     = (orig_getc_t)dlsym(RTLD_NEXT, "getc");
    orig_ungetc   = (orig_ungetc_t)dlsym(RTLD_NEXT, "ungetc");
    orig_feof     = (orig_feof_t)dlsym(RTLD_NEXT, "feof");
    orig_ferror   = (orig_ferror_t)dlsym(RTLD_NEXT, "ferror");
    orig_clearerr = (orig_clearerr_t)dlsym(RTLD_NEXT, "clearerr");
    orig_fileno   = (orig_fileno_t)dlsym(RTLD_NEXT, "fileno");
    orig_stat     = (orig_stat_t)dlsym(RTLD_NEXT, "stat");
    orig_fstat    = (orig_fstat_t)dlsym(RTLD_NEXT, "fstat");
    orig_fstatat  = (orig_fstatat_t)dlsym(RTLD_NEXT, "fstatat");

    orig_copy_file_range = (orig_copy_file_range_t)dlsym(RTLD_NEXT, "copy_file_range");
    orig_splice          = (orig_splice_t)dlsym(RTLD_NEXT, "splice");
    orig_statx           = (orig_statx_t)dlsym(RTLD_NEXT, "statx");

    fex_log("FEX library initialized\n");
}

static pthread_once_t fex_init_once = PTHREAD_ONCE_INIT;

void fex_init(void) { pthread_once(&fex_init_once, fex_init_impl); }

/* Debug logging function */
void fex_log(const char *format, ...)
{
    if (!debug_enabled)
        return;

    va_list args;
    va_start(args, format);
    fprintf(stderr, "[FEX] ");
    vfprintf(stderr, format, args);
    va_end(args);
}

/* Status output for FEX_SHOW_STATUS: always printed, unlike fex_log() */
static void fex_status_print(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    fprintf(stderr, "[FEX] ");
    vfprintf(stderr, format, args);
    va_end(args);
}

/* Get configurable block size from environment variable */
size_t get_fex_block_size(void)
{
    const char *block_size_str = getenv("FEX_BLOCK_SIZE");
    if (block_size_str) {
        char         *endptr;
        unsigned long size = strtoul(block_size_str, &endptr, 10);

        /* Validate the input */
        if (*endptr == '\0' && size >= 1024 && size <= 1024 * 1024) {
            /* Valid size between 1KB and 1MB */
            fex_log("Using custom block size: %lu bytes\n", size);
            return (size_t)size;
        } else {
            fex_log("Invalid FEX_BLOCK_SIZE value '%s', using default %d bytes\n", block_size_str,
                    FEX_DEFAULT_BLOCK_SIZE);
        }
    }

    return FEX_DEFAULT_BLOCK_SIZE;
}
/* Lock-free path caching for performance optimization */
typedef struct path_cache_entry {
    char                              *path;
    char                              *resolved_path;
    _Atomic(int)                       ref_count;
    _Atomic(struct path_cache_entry *) next;
    _Atomic(uint64_t)                  generation; /* ABA prevention counter */
} path_cache_entry_t;

#define PATH_CACHE_SIZE 128
static _Atomic(path_cache_entry_t *) path_cache_atomic[PATH_CACHE_SIZE];
static _Atomic(uint64_t)             global_generation;

/* ========== .FEX FILE TRACKING FUNCTIONS ========== */
/* Lock-free path caching implementation for performance optimization */
static void init_path_cache(void)
{
    /* Initialize atomic generation counter */
    atomic_store(&global_generation, 1);

    /* Initialize all atomic pointers to NULL */
    for (int i = 0; i < PATH_CACHE_SIZE; i++) {
        atomic_store(&path_cache_atomic[i], NULL);
    }
}

static void cleanup_path_cache(void)
{
    /* Lock-free cleanup - we don't need synchronization during shutdown */
    for (int i = 0; i < PATH_CACHE_SIZE; i++) {
        path_cache_entry_t *entry = atomic_load(&path_cache_atomic[i]);
        while (entry) {
            path_cache_entry_t *next = atomic_load(&entry->next);
            free(entry->path);
            free(entry->resolved_path);
            free(entry);
            entry = next;
        }
        atomic_store(&path_cache_atomic[i], NULL);
    }
}

static unsigned int hash_path(const char *path)
{
    unsigned int hash = 5381;
    int          c;

    while ((c = *path++)) {
        hash = ((hash << 5) + hash) + c; /* hash * 33 + c */
    }

    return hash % PATH_CACHE_SIZE;
}

static char *get_cached_path(const char *path)
{
    if (!path)
        return NULL;

    unsigned int hash = hash_path(path);

    /* Lock-free traversal of the linked list */
    path_cache_entry_t *entry =
        atomic_load_explicit(&path_cache_atomic[hash], memory_order_acquire);

    while (entry) {
        /* Check if this entry matches our path */
        if (strcmp(entry->path, path) == 0) {
            /* Atomically increment reference count */
            atomic_fetch_add_explicit(&entry->ref_count, 1, memory_order_relaxed);

            /* Return a copy of the resolved path */
            char *result = strdup(entry->resolved_path);

            fex_log("Cache hit for path: %s\n", path);

            return result;
        }

        /* Move to next entry atomically */
        entry = atomic_load_explicit(&entry->next, memory_order_acquire);
    }

    fex_log("Cache miss for path: %s\n", path);

    return NULL;
}

static void cache_path(const char *path, const char *resolved_path)
{
    if (!path || !resolved_path)
        return;

    unsigned int hash = hash_path(path);

    /* First, check if the entry already exists (lock-free read) */
    path_cache_entry_t *current_head =
        atomic_load_explicit(&path_cache_atomic[hash], memory_order_acquire);
    path_cache_entry_t *entry = current_head;

    while (entry) {
        if (strcmp(entry->path, path) == 0) {
            /* Entry already exists, no need to add */
            fex_log("Path already cached: %s\n", path);
            return;
        }
        entry = atomic_load_explicit(&entry->next, memory_order_acquire);
    }

    /* Create new entry */
    path_cache_entry_t *new_entry = malloc(sizeof(path_cache_entry_t));
    if (!new_entry) {
        fex_log("Failed to allocate memory for cache entry\n");
        return;
    }

    /* Initialize the new entry */
    new_entry->path          = strdup(path);
    new_entry->resolved_path = strdup(resolved_path);
    if (!new_entry->path || !new_entry->resolved_path) {
        free(new_entry->path);
        free(new_entry->resolved_path);
        free(new_entry);
        return;
    }

    atomic_store(&new_entry->ref_count, 1);
    atomic_store(&new_entry->generation, atomic_fetch_add(&global_generation, 1));

    /* Lock-free insertion using Compare-And-Swap (CAS) */
    do {
        current_head = atomic_load_explicit(&path_cache_atomic[hash], memory_order_acquire);
        atomic_store_explicit(&new_entry->next, current_head, memory_order_relaxed);

        /* Try to insert at head of list */
    } while (!atomic_compare_exchange_weak_explicit(&path_cache_atomic[hash], &current_head,
                                                    new_entry,
                                                    memory_order_release, /* Success ordering */
                                                    memory_order_acquire  /* Failure ordering */
                                                    ));

    fex_log("Successfully cached path: %s -> %s\n", path, resolved_path);
}

/* Check if a file has .fex extension */
int should_process_as_fex(const char *pathname)
{
    if (!pathname)
        return 0;

    const char *ext = strrchr(pathname, '.');
    return (ext && strcmp(ext, ".fex") == 0);
}

size_t read_bytes_from_buffer(fex_file_entry_t *entry, unsigned char *buffer, size_t size);

/* Create a temporary file containing the generated C code for a FEX file.
 * The content comes from read_bytes_from_buffer(), the same code that serves
 * read()/fread() on files opened with open()/fopen(), so openat() returns
 * exactly the same bytes and size. */
int create_fex_temp_file(const char *fex_path)
{
    if (!fex_path) {
        return -1;
    }

    struct stat st;
    if (orig_stat(fex_path, &st) != 0) {
        fex_log("Failed to stat FEX file: %s\n", fex_path);
        return -1;
    }

    /* A short-lived tracking entry, never added to the tracked list */
    fex_file_entry_t entry;
    memset(&entry, 0, sizeof(entry));
    entry.fd                = -1;
    entry.original_filename = strdup(fex_path);
    entry.original_size     = st.st_size;
    entry.current_block     = -1;
    if (!entry.original_filename) {
        return -1;
    }

    int temp_fd = -1;
    if (generate_fex_code_data(fex_path, st.st_size, &entry.header_string, &entry.footer_string,
                               &entry.simulated_size, &entry.header_len, &entry.data_len,
                               &entry.footer_start) != 0) {
        goto out;
    }

    initialize_fex_buffer(&entry);
    if (!entry.buffer || !entry.original_fp) {
        fex_log("Failed to open FEX file: %s\n", fex_path);
        goto out;
    }

    char temp_template[] = "/tmp/fex_XXXXXX";
    int  write_fd        = mkstemp(temp_template);
    if (write_fd == -1) {
        goto out;
    }

    /* Stream the generated content into the temporary file */
    unsigned char chunk[8192];
    bool          ok = true;
    while (entry.simulated_position < entry.simulated_size) {
        size_t n = read_bytes_from_buffer(&entry, chunk, sizeof(chunk));
        if (n == 0) {
            break;
        }
        for (size_t written = 0; written < n;) {
            ssize_t w = write(write_fd, chunk + written, n - written);
            if (w < 0) {
                if (errno == EINTR)
                    continue;
                ok = false;
                break;
            }
            written += (size_t)w;
        }
        if (!ok) {
            break;
        }
    }

    if (ok) {
        /* Reopen read-only; the file stays accessible through the fd after unlink */
        temp_fd = orig_open(temp_template, O_RDONLY);
    }
    orig_close(write_fd);
    unlink(temp_template);

out:
    free_fex_buffer(&entry);
    free(entry.original_filename);
    free(entry.header_string);
    free(entry.footer_string);
    return temp_fd;
}

/* Resolve full pathname for openat/fstatat operations */
char *resolve_openat_path(int dirfd, const char *pathname)
{
    if (!pathname)
        return NULL;

    fex_log("resolve_openat_path: dirfd=%d, pathname=\"%s\"\n", dirfd, pathname);

    /* Create cache key for this combination */
    char cache_key[512];
    snprintf(cache_key, sizeof(cache_key), "%d:%s", dirfd, pathname);

    /* Check path cache first */
    char *cached_result = get_cached_path(cache_key);
    if (cached_result) {
        return cached_result;
    }

    /* If pathname is absolute, use as-is */
    if (pathname[0] == '/') {
        fex_log("Absolute path detected, ignoring dirfd\n");
        char *result = strdup(pathname);
        if (result) {
            cache_path(cache_key, result);
        }
        return result;
    }

    /* If dirfd is AT_FDCWD, use current working directory */
    if (dirfd == AT_FDCWD) {
        fex_log("Using AT_FDCWD\n");
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof(cwd))) {
            size_t full_len      = strlen(cwd) + 1 + strlen(pathname) + 1;
            char  *full_pathname = malloc(full_len);
            if (full_pathname) {
                snprintf(full_pathname, full_len, "%s/%s", cwd, pathname);
                cache_path(cache_key, full_pathname);
                return full_pathname;
            }
        }
        /* Fallback to relative path if getcwd fails */
        char *fallback = strdup(pathname);
        if (fallback) {
            cache_path(cache_key, fallback);
        }
        return fallback; /* Fallback */
    }

    /* Look up the directory path for this fd using directory tracking */
    directory_fd_mapping_t *dir_mapping = find_directory_fd_mapping(dirfd);
    if (dir_mapping && dir_mapping->dirpath) {
        fex_log("Found directory mapping: fd %d -> \"%s\"\n", dirfd, dir_mapping->dirpath);

        char *full_pathname = malloc(strlen(dir_mapping->dirpath) + strlen(pathname) + 2);
        if (full_pathname) {
            /* Check if directory path already ends with slash */
            size_t dir_len             = strlen(dir_mapping->dirpath);
            int    dir_ends_with_slash = (dir_len > 0 && dir_mapping->dirpath[dir_len - 1] == '/');

            if (dir_ends_with_slash) {
                snprintf(full_pathname, strlen(dir_mapping->dirpath) + strlen(pathname) + 2, "%s%s",
                         dir_mapping->dirpath, pathname);
            } else {
                snprintf(full_pathname, strlen(dir_mapping->dirpath) + strlen(pathname) + 2,
                         "%s/%s", dir_mapping->dirpath, pathname);
            }
            cache_path(cache_key, full_pathname);
            return full_pathname;
        }
    } else {
        fex_log("No directory mapping found for fd %d\n", dirfd);
    }

#if 0
  /* Fallback: try /proc/self/fd/ approach */
  char dirpath[PATH_MAX];
  char fdpath[64];
  snprintf(fdpath, sizeof(fdpath), "/proc/self/fd/%d", dirfd);

  ssize_t len = readlink(fdpath, dirpath, sizeof(dirpath) - 1);
  if (len == -1) {
    /* If we can't resolve the directory, construct relative to cwd */
    fex_log("Failed to resolve directory for fd %d, trying relative to cwd\n",
            dirfd);
    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd))) {
      size_t full_len = strlen(cwd) + 1 + strlen(pathname) + 1;
      char *full_pathname = malloc(full_len);
      if (full_pathname) {
        snprintf(full_pathname, full_len, "%s/%s", cwd, pathname);
        return full_pathname;
      }
    }
    return strdup(pathname);
  }
  dirpath[len] = '\0';

  /* Construct full pathname */
  size_t full_len =
      len + 1 + strlen(pathname) + 1; /* dir + '/' + file + '\0' */
  char *full_pathname = malloc(full_len);
  if (!full_pathname)
    return NULL;

  snprintf(full_pathname, full_len, "%s/%s", dirpath, pathname);
  return full_pathname;
#else
    char *fallback = strdup(pathname);
    if (fallback) {
        cache_path(cache_key, fallback);
    }
    return fallback;
#endif
}

/* Generate C variable name from filename (without extension) */
char *generate_c_variable_name(const char *filename)
{
    if (!filename)
        return NULL;

    /* Find the base filename (after last slash) */
    const char *base = strrchr(filename, '/');
    if (base) {
        base++; /* Skip the slash */
    } else {
        base = filename;
    }

    /* Find the extension and calculate length without it */
    const char *ext = strrchr(base, '.');
    size_t      len = ext ? (size_t)(ext - base) : strlen(base);

    /* Allocate memory for the variable name */
    char *var_name = malloc(len + 1);
    if (!var_name)
        return NULL;

    /* Copy and sanitize the name */
    for (size_t i = 0; i < len; i++) {
        char c = base[i];
        /* Replace invalid characters with underscores */
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '_') {
            var_name[i] = c;
        } else {
            var_name[i] = '_';
        }
    }
    var_name[len] = '\0';

    /* Ensure it doesn't start with a digit */
    if (len > 0 && var_name[0] >= '0' && var_name[0] <= '9') {
        /* Prepend underscore by shifting and adding */
        char *new_name = malloc(len + 2);
        if (new_name) {
            new_name[0] = '_';
            strcpy(new_name + 1, var_name);
            free(var_name);
            var_name = new_name;
        }
    }

    return var_name;
}

/* Generate C code strings and calculate simulated size for a .fex file */
int generate_fex_code_data(const char *filename, off_t original_size, char **header_string,
                           char **footer_string, off_t *simulated_size, off_t *header_len,
                           off_t *data_len, off_t *footer_start)
{
    if (!filename || !header_string || !footer_string || !simulated_size || !header_len ||
        !data_len || !footer_start) {
        return -1;
    }

    /* Initialize output parameters */
    *header_string  = NULL;
    *footer_string  = NULL;
    *simulated_size = 0;
    *header_len     = 0;
    *data_len       = 0;
    *footer_start   = 0;

    /* Generate C variable name */
    char *var_name = generate_c_variable_name(filename);
    if (!var_name) {
        return -1;
    }

    /* Generate header string */
    size_t header_buf_len = strlen(var_name) + 50; /* Buffer for "unsigned char []= {" */
    *header_string        = malloc(header_buf_len);
    if (!*header_string) {
        free(var_name);
        return -1;
    }
    snprintf(*header_string, header_buf_len, "unsigned char %s[] = {\n", var_name);

    /* Generate footer string */
    size_t footer_buf_len =
        strlen(var_name) + 100; /* Buffer for "};\nunsigned long _SIZE = <number>;" */
    *footer_string = malloc(footer_buf_len);
    if (!*footer_string) {
        free(var_name);
        free(*header_string);
        *header_string = NULL;
        return -1;
    }
    snprintf(*footer_string, footer_buf_len, "\n};\n\nunsigned long %s_SIZE = %ld;\n", var_name,
             original_size);

    /* Calculate all size components */
    *header_len     = strlen(*header_string);
    *data_len       = strlen(hex_table[0]) * original_size; /* 6 chars per byte in C array format */
    *footer_start   = *header_len + *data_len;
    *simulated_size = *header_len + *data_len + strlen(*footer_string);

    fex_log("Generated C code for %s:\n", filename);
    fex_log("Header: %s\n", *header_string);
    fex_log("Footer: %s\n", *footer_string);
    fex_log("Simulated size: %ld bytes (header=%ld, data=%ld, footer=%ld)\n", *simulated_size,
            *header_len, *data_len, strlen(*footer_string));

    free(var_name);
    return 0;
}

/* Find a tracked .fex file by file descriptor */
fex_file_entry_t *find_fex_file_by_fd(int fd)
{
    pthread_mutex_lock(&fex_files_mutex);
    fex_file_entry_t *current = fex_files_head;
    while (current) {
        if (current->fd == fd) {
            pthread_mutex_unlock(&fex_files_mutex);
            return current;
        }
        current = current->next;
    }
    pthread_mutex_unlock(&fex_files_mutex);
    return NULL;
}

/* Find a tracked .fex file by FILE pointer */
fex_file_entry_t *find_fex_file_by_fp(FILE *fp)
{
    pthread_mutex_lock(&fex_files_mutex);
    fex_file_entry_t *current = fex_files_head;
    while (current) {
        if (current->fp == fp) {
            pthread_mutex_unlock(&fex_files_mutex);
            return current;
        }
        current = current->next;
    }
    pthread_mutex_unlock(&fex_files_mutex);
    return NULL;
}

/* Track a .fex file opened with file descriptor */
void track_fex_file_fd(int fd, const char *pathname, int flags)
{
    if (!should_process_as_fex(pathname) || fd < 0)
        return;

    /* Don't track files opened for write operations */
    if (flags & (O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND)) {
        fex_log("Skipping .fex file tracking (opened for write): fd=%d, "
                "filename=%s, flags=0x%x\n",
                fd, pathname, flags);
        return;
    }

    pthread_mutex_lock(&fex_files_mutex);

    /* Get file size */
    struct stat st;
    off_t       file_size = 0;
    if (orig_fstat(fd, &st) == 0) {
        file_size = st.st_size;
    }

    /* Create new entry */
    fex_file_entry_t *entry = malloc(sizeof(fex_file_entry_t));
    if (entry) {
        entry->fd                 = fd;
        entry->fp                 = NULL;
        entry->original_filename  = strdup(pathname);
        entry->original_size      = file_size;
        entry->simulated_position = 0;

        /* Generate C code strings and calculate simulated size */
        if (generate_fex_code_data(pathname, file_size, &entry->header_string,
                                   &entry->footer_string, &entry->simulated_size,
                                   &entry->header_len, &entry->data_len,
                                   &entry->footer_start) != 0) {
            /* Failed to generate code data */
            entry->header_string  = NULL;
            entry->footer_string  = NULL;
            entry->simulated_size = 0;
            entry->header_len     = 0;
            entry->data_len       = 0;
            entry->footer_start   = 0;
        }

        /* Initialize buffer fields */
        entry->buffer        = NULL;
        entry->block_size    = 0;
        entry->current_block = -1;
        entry->original_fp   = NULL;

        /* Initialize buffer with simulated content */
        initialize_fex_buffer(entry);

        entry->next    = fex_files_head;
        fex_files_head = entry;

        fex_log("Tracking .fex file: fd=%d, filename=%s, size=%ld\n", fd, pathname, file_size);
    }

    pthread_mutex_unlock(&fex_files_mutex);
}

/* Track a .fex file opened with FILE pointer */
void track_fex_file_fp(FILE *fp, const char *pathname, const char *mode)
{
    if (!should_process_as_fex(pathname) || !fp)
        return;

    /* Don't track files opened for write operations */
    if (mode &&
        (strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+') || strstr(mode, "r+"))) {
        fex_log("Skipping .fex file tracking (opened for write): fp=%p, "
                "filename=%s, mode=%s\n",
                fp, pathname, mode);
        return;
    }

    pthread_mutex_lock(&fex_files_mutex);

    int fd = orig_fileno(fp);

    /* Reuse an existing tracking entry created by an intercepted open() for the
     * same underlying file descriptor, instead of creating a duplicate. */
    fex_file_entry_t *existing = fex_files_head;
    while (existing) {
        if (fd >= 0 && existing->fd == fd && existing->fp == NULL) {
            existing->fp = fp;
            pthread_mutex_unlock(&fex_files_mutex);
            fex_log("Reusing tracked .fex entry for fp=%p (fd=%d): %s\n", fp, fd,
                    existing->original_filename);
            return;
        }
        existing = existing->next;
    }

    /* Get file size via fileno */
    struct stat st;
    off_t       file_size = 0;
    if (fd >= 0 && orig_fstat(fd, &st) == 0) {
        file_size = st.st_size;
    }

    /* Create new entry */
    fex_file_entry_t *entry = malloc(sizeof(fex_file_entry_t));
    if (entry) {
        entry->fd                 = fd;
        entry->fp                 = fp;
        entry->original_filename  = strdup(pathname);
        entry->original_size      = file_size;
        entry->simulated_position = 0;

        /* Generate C code strings and calculate simulated size */
        if (generate_fex_code_data(pathname, file_size, &entry->header_string,
                                   &entry->footer_string, &entry->simulated_size,
                                   &entry->header_len, &entry->data_len,
                                   &entry->footer_start) != 0) {
            /* Failed to generate code data */
            entry->header_string  = NULL;
            entry->footer_string  = NULL;
            entry->simulated_size = 0;
            entry->header_len     = 0;
            entry->data_len       = 0;
            entry->footer_start   = 0;
        }

        /* Initialize buffer fields */
        entry->buffer        = NULL;
        entry->block_size    = 0;
        entry->current_block = -1;
        entry->original_fp   = NULL;

        /* Initialize buffer with simulated content */
        initialize_fex_buffer(entry);

        entry->next    = fex_files_head;
        fex_files_head = entry;

        fex_log("Tracking .fex file: fp=%p, fd=%d, filename=%s, size=%ld\n", fp, fd, pathname,
                file_size);
    }

    pthread_mutex_unlock(&fex_files_mutex);
}

/* Remove tracking for a file descriptor */
void untrack_fex_file_fd(int fd)
{
    pthread_mutex_lock(&fex_files_mutex);

    fex_file_entry_t **current = &fex_files_head;
    while (*current) {
        fex_file_entry_t *entry = *current;
        if (entry->fd == fd) {
            if (entry->fp != NULL) {
                /* FILE* still references this entry (shared tracking); keep it. */
                entry->fd = -1;
                fex_log("Detached FD from tracked .fex file: fd=%d, fp=%p, "
                        "filename=%s\n",
                        fd, entry->fp, entry->original_filename);
            } else {
                *current = entry->next;
                fex_log("Untracking .fex file: fd=%d, filename=%s\n", entry->fd,
                        entry->original_filename);
                free_fex_buffer(entry);
                free(entry->original_filename);
                free(entry->header_string);
                free(entry->footer_string);
                free(entry);
            }
            break;
        } else {
            current = &(entry->next);
        }
    }

    pthread_mutex_unlock(&fex_files_mutex);
}

/* Remove tracking for a FILE pointer */
void untrack_fex_file_fp(FILE *fp)
{
    pthread_mutex_lock(&fex_files_mutex);

    fex_file_entry_t **current = &fex_files_head;
    while (*current) {
        fex_file_entry_t *entry = *current;
        if (entry->fp == fp) {
            /* fclose() also closes the stream's file descriptor, inside libc and
             * without going through our close() hook. Drop the whole entry: keeping
             * it would leak it and make a later file that reuses the same fd
             * number read back as .fex content. */
            *current = entry->next;
            fex_log("Untracking .fex file: fp=%p, fd=%d, filename=%s\n", entry->fp, entry->fd,
                    entry->original_filename);
            free_fex_buffer(entry);
            free(entry->original_filename);
            free(entry->header_string);
            free(entry->footer_string);
            free(entry);
            break;
        } else {
            current = &(entry->next);
        }
    }

    pthread_mutex_unlock(&fex_files_mutex);
}

/* Print status of all tracked .fex files */
void print_fex_files_status(void)
{
    pthread_mutex_lock(&fex_files_mutex);

    fex_status_print("=== Currently tracked .fex files ===\n");
    fex_file_entry_t *current = fex_files_head;
    int               count   = 0;

    while (current) {
        fex_status_print("  [%d] %s (fd=%d, fp=%p, original_size=%ld, simulated_size=%ld)\n",
                         ++count, current->original_filename, current->fd, current->fp,
                         current->original_size, current->simulated_size);
        fex_status_print("      Buffer: %p (block_size=%zu, current_block=%ld)\n", current->buffer,
                         current->block_size, current->current_block);
        if (current->header_string) {
            fex_status_print("      Header: %s\n", current->header_string);
        }
        if (current->footer_string) {
            fex_status_print("      Footer: %s\n", current->footer_string);
        }
        current = current->next;
    }

    if (count == 0) {
        fex_status_print("  No .fex files currently tracked\n");
    }
    fex_status_print("=== End of .fex files status ===\n");

    pthread_mutex_unlock(&fex_files_mutex);
}

/* Load specific block into buffer */
size_t load_block_into_buffer(fex_file_entry_t *entry, off_t block_number)
{
    if (!entry || !entry->original_fp || !entry->buffer) {
        return -1;
    }

    off_t block_start_pos = block_number * entry->block_size;

    /* Seek to the block position in the original file */
    if (orig_fseek(entry->original_fp, block_start_pos, SEEK_SET) != 0) {
        fex_log("Failed to seek to block %ld position %ld in original file %s\n", block_number,
                block_start_pos, entry->original_filename);
        return -1;
    }

    /* Read the block into buffer */
    size_t bytes_read = orig_fread(entry->buffer, 1, entry->block_size, entry->original_fp);

    /* Update tracking information */
    entry->current_block = block_number;

    fex_log("Loaded block %ld (%zu bytes) from position %ld for .fex file %s\n", block_number,
            bytes_read, block_start_pos, entry->original_filename);
    fex_log("Bytes: %02x %02x %02x \n", entry->buffer[0] & 255, entry->buffer[1] & 255,
            entry->buffer[2] & 255);
    return bytes_read;
}

/* Initialize buffer for .fex file entry */
void initialize_fex_buffer(fex_file_entry_t *entry)
{
    if (!entry) {
        return;
    }

    /* Use a configurable block size (4KB default) */
    entry->block_size = get_fex_block_size();

    /* Allocate buffer */
    entry->buffer = malloc(entry->block_size);
    if (!entry->buffer) {
        fex_log("Failed to allocate buffer of size %zu for .fex file %s\n", entry->block_size,
                entry->original_filename);
        return;
    }

    /* Open original file for buffer operations */
    entry->original_fp = orig_fopen(entry->original_filename, "rb");
    if (!entry->original_fp) {
        fex_log("Failed to open original file %s for buffer operations\n",
                entry->original_filename);
    } else {
        fex_log("Keeping original file %s open for buffer operations\n", entry->original_filename);
    }

    fex_log("Initialized buffer for .fex file %s: block_size=%zu, "
            "current_block=%ld\n",
            entry->original_filename, entry->block_size, entry->current_block);
}

/* Free buffer for .fex file entry */
void free_fex_buffer(fex_file_entry_t *entry)
{
    if (!entry) {
        return;
    }

    if (entry->buffer) {
        fex_log("Freeing buffer for .fex file %s\n", entry->original_filename);
        free(entry->buffer);
        entry->buffer = NULL;
    }

    /* Close the original file if it's open */
    if (entry->original_fp) {
        fex_log("Closing original file %s\n", entry->original_filename);
        orig_fclose(entry->original_fp);
        entry->original_fp = NULL;
    }

    entry->block_size = 0;
}

size_t read_bytes_from_buffer(fex_file_entry_t *entry, unsigned char *buffer, size_t size)
{
    if (!entry || !entry->header_string || !entry->footer_string) {
        return 0;
    }

    size_t bytes_read     = 0;
    off_t  start_position = entry->simulated_position;
    size                  = MIN(size, entry->simulated_size - entry->simulated_position);
    while (size) {
        size_t added = 0;

        /* Use pre-calculated values from the structure */
        if (entry->simulated_position < entry->header_len) {
            added = MIN(size, entry->header_len - entry->simulated_position);
            memcpy(buffer, entry->header_string + entry->simulated_position, added);
        } else if (entry->simulated_position < entry->footer_start) {
            /* Simple override mode - just fill with '!' characters */
            if (simple_override) {
                off_t remaining_data = entry->footer_start - entry->simulated_position;
                if (remaining_data < 0)
                    remaining_data = 0;
                size_t to_fill = (size_t)MIN((off_t)size, remaining_data);
                if (to_fill == 0) {
                    /* Shouldn't happen, but avoid infinite loop */
                    to_fill = 1;
                }
                /* Clamp to actual request and simulated region */
                if (to_fill > size)
                    to_fill = size;
                memset(buffer, '!', to_fill);
                fex_log("read_bytes_from_buffer: simple override: filled %zu bytes with "
                        "'!'\n",
                        to_fill);
                added = to_fill;
            } else { /* Calculate the real position in the original file */
                off_t data_offset   = entry->simulated_position - entry->header_len;
                off_t real_position = data_offset / strlen(hex_table[0]);
                off_t block_number  = real_position / entry->block_size;
                /* Load the block if it's not currently loaded */
                if (block_number != entry->current_block) {
                    entry->current_block = block_number;
                    size_t bytes_read    = load_block_into_buffer(entry, block_number);
                    if (bytes_read == (size_t)-1) {
                        fex_log("read_bytes_into_buffer() failed to load block %ld for .fex "
                                "file %s\n",
                                block_number, entry->original_filename);
                    }
                }
                int  which_char     = data_offset % strlen(hex_table[0]);
                bool end_of_sixteen = ((real_position % 16) == 15);
                fex_log("Hmm read_bytes_from_buffer: data_offset=%ld, "
                        "real_position=%ld, block_number=%ld, which_char=%d, "
                        "end_of_sixteen=%d\n",
                        data_offset, real_position, block_number, which_char, end_of_sixteen);
                const char *hex_value;
                if (end_of_sixteen) {
                    hex_value = hex_tableCR[entry->buffer[real_position % entry->block_size] & 255];
                } else {
                    hex_value = hex_table[entry->buffer[real_position % entry->block_size] & 255];
                }
                added = MIN(size, strlen(hex_table[0]) - which_char);
                memcpy(buffer, hex_value + which_char, added);
            }
        } else {
            off_t  pos        = entry->simulated_position - entry->footer_start;
            size_t footer_len = strlen(entry->footer_string);
            if (pos >= footer_len) {
                added = 0; /* Beyond footer */
            } else {
                added = MIN(size, footer_len - pos);
                memcpy(buffer, entry->footer_string + pos, added);
            }
        }

        if (added == 0) {
            break;
        }

        buffer += added;
        entry->simulated_position += added;
        bytes_read += added;
        size -= added;
    }

    fex_log("fgetc() read at position %ld, %d bytes for .fex file %s\n", start_position, bytes_read,
            entry->original_filename);

    return bytes_read;
}

/* Constructor - called when library is loaded */
__attribute__((constructor)) void fex_constructor(void)
{
    fex_init();
    init_path_cache();
}

/* ========== FILE DESCRIPTOR FUNCTIONS ========== */

int open(const char *pathname, int flags, ...)
{
    fex_init();

    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list args;
        va_start(args, flags);
        mode = va_arg(args, mode_t);
        va_end(args);
    }

    fex_log("open(%s, %d, %o)\n", pathname, flags, mode);

    int result = orig_open(pathname, flags, mode);
    fex_log("open() returned %d\n", result);

    /* Track .fex files and directories */
    if (result >= 0) {
        track_fex_file_fd(result, pathname, flags);

        /* Check if this is a directory and add to directory mapping for openat()
         * support */
        struct stat file_stat;
        if (orig_stat(pathname, &file_stat) == 0) {
            if (S_ISDIR(file_stat.st_mode)) {
                if (add_directory_fd_mapping(result, pathname) == 0) {
                    fex_log("Added directory mapping: fd %d -> \"%s\"\n", result, pathname);
                }
            }
        }
    }

    return result;
}

int openat(int dirfd, const char *pathname, int flags, ...)
{
    fex_init();

    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list args;
        va_start(args, flags);
        mode = va_arg(args, mode_t);
        va_end(args);
    }

    /* Resolve the full path taking dirfd into account */
    char *resolved_path = resolve_openat_path(dirfd, pathname);
    if (!resolved_path) {
        errno = ENOMEM;
        return -1;
    }

    fex_log("openat(%d, %s, %d, %o) -> resolved path: \"%s\"\n", dirfd, pathname, flags, mode,
            resolved_path);

    /* Check if this is a FEX file using the resolved path */
    if (should_process_as_fex(resolved_path)) {
        fex_log("Processing FEX file: %s\n", resolved_path);

        /* For FEX files, only allow read-only operations */
        if (flags & (O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND)) {
            /* Write operation requested on FEX file - return error */
            free(resolved_path);
            errno = EACCES; /* Permission denied */
            return -1;
        }

        /* Create a temporary file to serve the FEX content */
        int temp_fd = create_fex_temp_file(resolved_path);
        if (temp_fd >= 0) {
            fex_log("Created temporary FEX file: %s (fd %d)\n", resolved_path, temp_fd);
            free(resolved_path);
            return temp_fd;
        } else {
            /* Fallback to original openat if temp file creation failed */
            fex_log("Failed to create temp file for FEX, falling back to original\n");
            int result;
            if (flags & O_CREAT) {
                result = orig_openat(dirfd, pathname, flags, mode);
            } else {
                result = orig_openat(dirfd, pathname, flags);
            }
            free(resolved_path);
            return result;
        }
    }

    /* Handle non-FEX files normally */
    int fd;
    if (flags & O_CREAT) {
        fd = orig_openat(dirfd, pathname, flags, mode);
    } else {
        fd = orig_openat(dirfd, pathname, flags);
    }

    fex_log("openat(%d, %s, %d) = %d\n", dirfd, pathname, flags, fd);

    /* Track directories for future openat() calls */
    if (fd >= 0) {
        struct stat file_stat;
        if (orig_fstatat(dirfd, pathname, &file_stat, 0) == 0) {
            if (S_ISDIR(file_stat.st_mode)) {
                add_directory_fd_mapping(fd, resolved_path);
                fex_log("Added directory mapping via openat: fd %d -> \"%s\"\n", fd, resolved_path);
            }
        }
    }

    free(resolved_path);
    return fd;
}

int close(int fd)
{
    fex_init();
    fex_log("close(%d)\n", fd);

    /* Check if this is a directory file descriptor and remove mapping */
    directory_fd_mapping_t *dir_mapping = find_directory_fd_mapping(fd);
    if (dir_mapping) {
        fex_log("Closing directory fd %d\n", fd);
        remove_directory_fd_mapping(fd);
    }

    /* Untrack .fex files before closing */
    untrack_fex_file_fd(fd);

    int result = orig_close(fd);
    fex_log("close() returned %d\n", result);
    return result;
}

ssize_t read(int fd, void *buf, size_t count)
{
    fex_init();
    fex_log("read(%d, %p, %zu)\n", fd, buf, count);

    fex_file_entry_t *entry = find_fex_file_by_fd(fd);
    if (entry) {
        size_t bytes_read = read_bytes_from_buffer(entry, buf, count);
        fex_log("read() simulated read %zu bytes (%zu elements) for .fex file %s\n", bytes_read,
                bytes_read, entry->original_filename);
        return bytes_read;
    }

    ssize_t result = orig_read(fd, buf, count);
    fex_log("read() returned %zd\n", result);
    return result;
}

off_t lseek(int fd, off_t offset, int whence)
{
    fex_init();
    fex_log("lseek(%d, %ld, %d)\n", fd, offset, whence);

    /* Check if this is a tracked .fex file */
    fex_file_entry_t *entry = find_fex_file_by_fd(fd);
    if (entry) {
        /* Always simulate for tracked .fex files */
        off_t simulated_size = entry->simulated_size;
        off_t new_position;

        if (whence == SEEK_END) {
            /* Seeking from end */
            new_position = simulated_size + offset;
        } else if (whence == SEEK_SET) {
            /* Seeking from beginning */
            new_position = offset;
        } else if (whence == SEEK_CUR) {
            /* Seeking from current position */
            new_position = entry->simulated_position + offset;
        } else {
            /* Invalid whence value */
            errno = EINVAL;
            return -1;
        }

        /* Validate the new position */
        if (new_position < 0) {
            fex_log("lseek() invalid position %ld (negative) for .fex file %s\n", new_position,
                    entry->original_filename);
            errno = EINVAL;
            return -1;
        }

        /* Allow seeking beyond end - this is standard POSIX behavior */
        entry->simulated_position = new_position;

        fex_log("lseek() simulated seek (whence=%d): position=%ld for .fex file %s "
                "(simulated size: %ld)\n",
                whence, entry->simulated_position, entry->original_filename, simulated_size);
        return entry->simulated_position;
    }

    off_t result = orig_lseek(fd, offset, whence);
    fex_log("lseek() returned %ld\n", result);
    return result;
} /* ========== FILE STREAM FUNCTIONS ========== */

FILE *fopen(const char *pathname, const char *mode)
{
    fex_init();
    fex_log("fopen(%s, %s)\n", pathname, mode);

    FILE *result = orig_fopen(pathname, mode);
    fex_log("fopen() returned %p\n", result);

    /* Track .fex files */
    if (result) {
        track_fex_file_fp(result, pathname, mode);
    }

    return result;
}

int fclose(FILE *stream)
{
    fex_init();
    fex_log("fclose(%p)\n", stream);

    /* Untrack .fex files before closing */
    untrack_fex_file_fp(stream);

    int result = orig_fclose(stream);
    fex_log("fclose() returned %d\n", result);
    return result;
}

size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream)
{
    fex_init();
    fex_log("fread(%p, %zu, %zu, %p)\n", ptr, size, nmemb, stream);

    fex_file_entry_t *entry = find_fex_file_by_fp(stream);
    if (entry) {
        if (size == 0) {
            return 0;
        }
        size_t total_bytes = size * nmemb;
        size_t bytes_read  = read_bytes_from_buffer(entry, ptr, total_bytes);
        size_t result      = bytes_read / size;
        fex_log("fread() simulated read %zu bytes (%zu elements) for .fex file %s\n", bytes_read,
                result, entry->original_filename);
        return result;
    }

    size_t result = orig_fread(ptr, size, nmemb, stream);
    fex_log("fread() returned %zu\n", result);
    return result;
}

int fseek(FILE *stream, long offset, int whence)
{
    fex_init();
    fex_log("fseek(%p, %ld, %d)\n", stream, offset, whence);

    /* Check if this is a tracked .fex file */
    fex_file_entry_t *entry = find_fex_file_by_fp(stream);
    if (entry) {
        /* Always simulate for tracked .fex files */
        off_t simulated_size = entry->simulated_size;
        off_t new_position;

        if (whence == SEEK_END) {
            /* Seeking from end */
            new_position = simulated_size + offset;
        } else if (whence == SEEK_SET) {
            /* Seeking from beginning */
            new_position = offset;
        } else if (whence == SEEK_CUR) {
            /* Seeking from current position */
            new_position = entry->simulated_position + offset;
        } else {
            /* Invalid whence value */
            errno = EINVAL;
            return -1;
        }

        /* Validate the new position */
        if (new_position < 0) {
            fex_log("fseek() invalid position %ld (negative) for .fex file %s\n", new_position,
                    entry->original_filename);
            errno = EINVAL;
            return -1;
        }

        /* Allow seeking beyond end - this is standard POSIX behavior */
        entry->simulated_position = new_position;

        fex_log("fseek() simulated seek (whence=%d): position=%ld for .fex file %s "
                "(simulated size: %ld)\n",
                whence, entry->simulated_position, entry->original_filename, simulated_size);
        return 0; /* Success */
    }

    int result = orig_fseek(stream, offset, whence);
    fex_log("fseek() returned %d\n", result);
    return result;
}
long ftell(FILE *stream)
{
    fex_init();
    fex_log("ftell(%p)\n", stream);

    /* Check if this is a tracked .fex file */
    fex_file_entry_t *entry = find_fex_file_by_fp(stream);
    if (entry) {
        fex_log("ftell() returning simulated position %ld for .fex file %s\n",
                entry->simulated_position, entry->original_filename);
        return entry->simulated_position;
    }

    long result = orig_ftell(stream);
    fex_log("ftell() returned %ld\n", result);
    return result;
}

void rewind(FILE *stream)
{
    fex_init();
    fex_log("rewind(%p)\n", stream);

    /* Check if this is a tracked .fex file */
    fex_file_entry_t *entry = find_fex_file_by_fp(stream);
    if (entry) {
        entry->simulated_position = 0;

        fex_log("rewind() reset simulated position to 0 and invalidated block for "
                ".fex file %s\n",
                entry->original_filename);
        return;
    }

    orig_rewind(stream);
    fex_log("rewind() completed\n");
}

int fgetpos(FILE *stream, fpos_t *pos)
{
    fex_init();
    fex_log("fgetpos(%p, %p)\n", stream, pos);

    /* Check if this is a tracked .fex file */
    fex_file_entry_t *entry = find_fex_file_by_fp(stream);
    if (entry) {
        /* For .fex files, we need to get the original position and modify it */
        int result = orig_fgetpos(stream, pos);
        if (result == 0 && pos) {
            /* Store our simulated position in the fpos_t structure
             * Note: This is implementation-specific but works for most glibc systems
             */
            memcpy(pos, &entry->simulated_position, sizeof(off_t));
        }
        fex_log("fgetpos() returning simulated position %ld for .fex file %s\n",
                entry->simulated_position, entry->original_filename);
        return result;
    }

    int result = orig_fgetpos(stream, pos);
    fex_log("fgetpos() returned %d\n", result);
    return result;
}

int fsetpos(FILE *stream, const fpos_t *pos)
{
    fex_init();
    fex_log("fsetpos(%p, %p)\n", stream, pos);

    /* Check if this is a tracked .fex file */
    fex_file_entry_t *entry = find_fex_file_by_fp(stream);
    if (entry) {
        /* For .fex files, extract the position from fpos_t and set our simulated
         * position */
        if (pos) {
            off_t new_position;
            memcpy(&new_position, pos, sizeof(off_t));

            /* Validate position is within simulated file bounds */
            off_t simulated_size = entry->simulated_size;
            if (new_position < 0) {
                fex_log("fsetpos() invalid position %ld (negative) for .fex file %s\n",
                        new_position, entry->original_filename);
                errno = EINVAL;
                return -1; /* Error */
            }
            if (new_position > simulated_size) {
                fex_log("fsetpos() position %ld exceeds simulated size %ld for .fex "
                        "file %s\n",
                        new_position, simulated_size, entry->original_filename);
                /* Allow seeking beyond end - this is typically allowed in POSIX */
            }

            entry->simulated_position = new_position;

            fex_log("fsetpos() set simulated position to %ld for .fex file %s "
                    "(simulated size: %ld)\n",
                    entry->simulated_position, entry->original_filename, simulated_size);
        }
        return 0; /* Success */
    }

    int result = orig_fsetpos(stream, pos);
    fex_log("fsetpos() returned %d\n", result);
    return result;
}

int fgetc(FILE *stream)
{
    fex_init();
    fex_log("fgetc(%p)\n", stream);

    /* Check if this is a tracked .fex file */
    fex_file_entry_t *entry = find_fex_file_by_fp(stream);
    if (entry) {
        /* For .fex files, check if we're reading from original content or simulated
         * format */
        if (entry->simulated_position >= entry->simulated_size) {
            /* At or beyond end of simulated file */
            fex_log("fgetc() at end of simulated file (pos=%ld, size=%ld) for .fex "
                    "file %s\n",
                    entry->simulated_position, entry->simulated_size, entry->original_filename);
            return EOF;
        }

        unsigned char the_char;
        size_t        bytes_read = read_bytes_from_buffer(entry, &the_char, 1);

        if (bytes_read == 0) {
            /* No bytes read - end of file or error */
            fex_log("fgetc() no bytes read at position %ld for .fex file %s\n",
                    entry->simulated_position, entry->original_filename);
            return EOF;
        }

        return (int)the_char;
    }

    int result = orig_fgetc(stream);
    fex_log("fgetc() returned %d\n", result);
    return result;
}

char *fgets(char *s, int size, FILE *stream)
{
    fex_init();
    fex_log("fgets(%p, %d, %p)\n", s, size, stream);

    fex_file_entry_t *entry = find_fex_file_by_fp(stream);
    if (entry && s && size > 0) {
        int chars = 0;
        while (chars < size - 1) {
            int c = fgetc(stream);
            if (c == EOF) {
                break;
            }
            s[chars++] = (char)c;
            if (c == '\n') {
                break;
            }
        }
        s[chars] = '\0';
        if (chars == 0) {
            fex_log("fgets() returned NULL (no data read) for .fex file %s\n",
                    entry->original_filename);
            return NULL;
        }
        fex_log("fgets() simulated read %d bytes for .fex file %s\n", chars,
                entry->original_filename);
        return s;
    }

    char *result = orig_fgets(s, size, stream);
    fex_log("fgets() returned %p\n", result);
    return result;
}

/* ========== _FORTIFY_SOURCE VARIANTS ==========
 * With _FORTIFY_SOURCE (on by default in optimized builds on many distros) the
 * compiler turns read(), fread() and fgets() calls into these checked variants
 * when it can't prove the destination buffer is large enough. Without hooks,
 * such programs would bypass libfex and see the raw file bytes. Each wrapper
 * performs glibc's buffer-size check, aborting via __chk_fail() on overflow,
 * then goes through the normal hook. */

extern void __chk_fail(void) __attribute__((noreturn));

ssize_t __read_chk(int fd, void *buf, size_t nbytes, size_t buflen)
{
    if (nbytes > buflen)
        __chk_fail();
    return read(fd, buf, nbytes);
}

size_t __fread_chk(void *__restrict ptr, size_t ptrlen, size_t size, size_t nmemb,
                   FILE *__restrict stream)
{
    size_t bytes_requested;
    if (__builtin_mul_overflow(size, nmemb, &bytes_requested) || bytes_requested > ptrlen)
        __chk_fail();
    return fread(ptr, size, nmemb, stream);
}

char *__fgets_chk(char *__restrict s, size_t size, int n, FILE *__restrict stream)
{
    if ((size_t)n > size)
        __chk_fail();
    return fgets(s, n, stream);
}

int getc(FILE *stream)
{
    fex_init();
    fex_log("getc(%p)\n", stream);

    /* Check if this is a tracked .fex file */
    fex_file_entry_t *entry = find_fex_file_by_fp(stream);
    if (entry) {
        if (entry->simulated_position >= entry->simulated_size) {
            /* At or beyond end of simulated file */
            fex_log("getc() at end of simulated file (pos=%ld, size=%ld) for .fex "
                    "file %s\n",
                    entry->simulated_position, entry->simulated_size, entry->original_filename);
            return EOF;
        }

        /* Read character from original content buffer or simulated content */
        unsigned char character;
        (void)read_bytes_from_buffer(entry, &character, 1);

        return (int)character;
    }

    int result = orig_getc(stream);
    fex_log("getc() returned %d\n", result);

    return result;
}

int ungetc(int c, FILE *stream)
{
    fex_init();
    fex_log("ungetc(%d, %p)\n", c, stream);

    /* Check if this is a tracked .fex file */
    fex_file_entry_t *entry = find_fex_file_by_fp(stream);
    if (entry) {
        /* For .fex files, we simulate ungetc by moving position back one place */
        if (entry->simulated_position > 0) {
            entry->simulated_position--;
            fex_log("ungetc() moved simulated position back to %ld for .fex file %s\n",
                    entry->simulated_position, entry->original_filename);
            return c; /* Return the character as if successfully pushed back */
        } else {
            /* Can't unget at position 0 */
            fex_log("ungetc() failed - already at position 0 for .fex file %s\n",
                    entry->original_filename);
            return EOF;
        }
    }

    int result = orig_ungetc(c, stream);
    fex_log("ungetc() returned %d\n", result);
    return result;
}

/* ========== FILE STATUS FUNCTIONS ========== */

int feof(FILE *stream)
{
    fex_init();
    fex_log("feof(%p)\n", stream);

    /* Check if this is a tracked .fex file */
    fex_file_entry_t *entry = find_fex_file_by_fp(stream);
    if (entry) {
        /* For .fex files, check if we're at or past the simulated file end */
        off_t simulated_size = entry->simulated_size;
        int   is_eof         = (entry->simulated_position >= simulated_size) ? 1 : 0;

        fex_log("feof() simulated check: position=%ld, size=%ld, EOF=%d for .fex "
                "file %s\n",
                entry->simulated_position, simulated_size, is_eof, entry->original_filename);

        return is_eof;
    }

    int result = orig_feof(stream);
    fex_log("feof() returned %d\n", result);
    return result;
}

int ferror(FILE *stream)
{
    fex_init();
    fex_log("ferror(%p)\n", stream);

    int result = orig_ferror(stream);
    fex_log("ferror() returned %d\n", result);
    return result;
}

void clearerr(FILE *stream)
{
    fex_init();
    fex_log("clearerr(%p)\n", stream);

    orig_clearerr(stream);
    fex_log("clearerr() completed\n");
}

int fileno(FILE *stream)
{
    fex_init();
    fex_log("fileno(%p)\n", stream);

    int result = orig_fileno(stream);
    fex_log("fileno() returned %d\n", result);
    return result;
}

/* ========== FILE STAT FUNCTIONS ========== */

int stat(const char *pathname, struct stat *statbuf)
{
    fex_init();
    fex_log("stat(%s, %p)\n", pathname, statbuf);

    int result = orig_stat(pathname, statbuf);

    /* If this is a .fex file and stat succeeded, modify the size-related fields
     */
    if (result == 0 && should_process_as_fex(pathname) && statbuf) {
        /* Calculate simulated size for .fex file */
        off_t original_size  = statbuf->st_size;
        char *header_string  = NULL;
        char *footer_string  = NULL;
        off_t simulated_size = 0;
        off_t header_len     = 0;
        off_t data_len       = 0;
        off_t footer_start   = 0;

        if (generate_fex_code_data(pathname, original_size, &header_string, &footer_string,
                                   &simulated_size, &header_len, &data_len, &footer_start) == 0 &&
            simulated_size > 0) {
            /* Update stat buffer with simulated values */
            statbuf->st_size    = simulated_size;
            statbuf->st_blksize = get_fex_block_size(); /* Configurable block size */
            statbuf->st_blocks  = (simulated_size + (statbuf->st_blksize - 1)) /
                                 statbuf->st_blksize; /* Round up to blocks */

            fex_log("stat() modified .fex file stats: original_size=%ld, "
                    "simulated_size=%ld, blocks=%ld\n",
                    original_size, simulated_size, statbuf->st_blocks);
        }

        free(header_string);
        free(footer_string);
    }

    fex_log("stat() returned %d\n", result);
    return result;
}

int fstat(int fd, struct stat *statbuf)
{
    fex_init();
    fex_log("fstat(%d, %p)\n", fd, statbuf);

    int result = orig_fstat(fd, statbuf);

    /* Check if this file descriptor corresponds to a tracked .fex file */
    if (result == 0 && statbuf) {
        fex_file_entry_t *entry = find_fex_file_by_fd(fd);
        if (entry) {
            /* Update stat buffer with simulated values from tracked entry */
            statbuf->st_size    = entry->simulated_size;
            statbuf->st_blksize = get_fex_block_size(); /* Configurable block size */
            statbuf->st_blocks  = (entry->simulated_size + (statbuf->st_blksize - 1)) /
                                 statbuf->st_blksize; /* Round up to blocks */

            fex_log("fstat() modified tracked .fex file stats: original_size=%ld, "
                    "simulated_size=%ld, blocks=%ld\n",
                    entry->original_size, entry->simulated_size, statbuf->st_blocks);
        }
    }

    fex_log("fstat() returned %d\n", result);
    return result;
}

int fstatat(int dirfd, const char *pathname, struct stat *statbuf, int flags)
{
    fex_init();
    fex_log("fstatat(%d, %s, %p, %d)\n", dirfd, pathname, statbuf, flags);

    if (pathname && should_process_as_fex(pathname)) {
        /* Resolve the path relative to dirfd */
        char *resolved_path = resolve_openat_path(dirfd, pathname);
        if (resolved_path) {
            /* Get original file stats first using resolved path */
            int result = orig_stat(resolved_path, statbuf);
            if (result == 0) {
                /* Calculate simulated size for .fex file */
                off_t original_size  = statbuf->st_size;
                char *header_string  = NULL;
                char *footer_string  = NULL;
                off_t simulated_size = 0;
                off_t header_len     = 0;
                off_t data_len       = 0;
                off_t footer_start   = 0;

                if (generate_fex_code_data(resolved_path, original_size, &header_string,
                                           &footer_string, &simulated_size, &header_len, &data_len,
                                           &footer_start) == 0 &&
                    simulated_size > 0) {
                    /* Update stat buffer with simulated values */
                    statbuf->st_size    = simulated_size;
                    statbuf->st_blksize = get_fex_block_size(); /* Configurable block size */
                    statbuf->st_blocks  = (simulated_size + (statbuf->st_blksize - 1)) /
                                         statbuf->st_blksize; /* Round up to blocks */

                    fex_log("fstatat() modified .fex file stats: original_size=%ld, "
                            "simulated_size=%ld, blocks=%ld\n",
                            original_size, simulated_size, statbuf->st_blocks);
                }

                free(header_string);
                free(footer_string);
            }
            free(resolved_path);
            return result;
        }
    }
    int result = orig_fstatat(dirfd, pathname, statbuf, flags);

    fex_log("fstatat() returned %d\n", result);
    return result;
}

/* ========== LARGE-FILE (64-BIT) VARIANTS ==========
 * Programs built with _FILE_OFFSET_BITS=64, and many runtimes (Python, Rust),
 * call these instead of open(), stat() and so on. On 64-bit glibc they are
 * separate symbols with the same behavior and struct layouts, so each simply
 * goes through the corresponding hook. */
#if __WORDSIZE == 64
_Static_assert(sizeof(struct stat) == sizeof(struct stat64), "struct stat64 layout differs");
_Static_assert(sizeof(off_t) == sizeof(off64_t), "off64_t differs from off_t");

int open64(const char *pathname, int flags, ...)
{
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list args;
        va_start(args, flags);
        mode = va_arg(args, mode_t);
        va_end(args);
    }
    return open(pathname, flags, mode);
}

int openat64(int dirfd, const char *pathname, int flags, ...)
{
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list args;
        va_start(args, flags);
        mode = va_arg(args, mode_t);
        va_end(args);
    }
    return openat(dirfd, pathname, flags, mode);
}

FILE *fopen64(const char *pathname, const char *mode) { return fopen(pathname, mode); }

off64_t lseek64(int fd, off64_t offset, int whence) { return lseek(fd, offset, whence); }

int stat64(const char *pathname, struct stat64 *statbuf)
{
    return stat(pathname, (struct stat *)statbuf);
}

int fstat64(int fd, struct stat64 *statbuf) { return fstat(fd, (struct stat *)statbuf); }

int fstatat64(int dirfd, const char *pathname, struct stat64 *statbuf, int flags)
{
    return fstatat(dirfd, pathname, (struct stat *)statbuf, flags);
}
#endif

/* ========== copy_file_range AND splice ==========
 * These copy between file descriptors inside the kernel, so the generated .fex
 * content would never be seen: GNU cat and cp use copy_file_range() when
 * writing to a regular file, and uutils cat uses splice() through a pipe. For
 * a tracked .fex source, copy the generated content with write()/pwrite()
 * instead, following the same offset rules as the real calls: with off_in the
 * source's file position is left unchanged and *off_in is advanced. */

/* Copy up to len bytes of an entry's generated content to fd_out */
static ssize_t fex_copy_generated(fex_file_entry_t *entry, off64_t *off_in, int fd_out,
                                  off64_t *off_out, size_t len)
{
    off_t saved_position = entry->simulated_position;
    if (off_in) {
        entry->simulated_position = *off_in;
    }

    unsigned char chunk[8192];
    size_t        total     = 0;
    int           saved_err = 0;
    while (total < len) {
        size_t n = read_bytes_from_buffer(entry, chunk, MIN(sizeof(chunk), len - total));
        if (n == 0) {
            break;
        }
        size_t written = 0;
        while (written < n) {
            ssize_t w = off_out ? pwrite(fd_out, chunk + written, n - written, *off_out)
                                : write(fd_out, chunk + written, n - written);
            if (w < 0) {
                if (errno == EINTR)
                    continue;
                saved_err = errno;
                break;
            }
            written += (size_t)w;
            if (off_out)
                *off_out += w;
        }
        total += written;
        if (written < n) {
            /* Un-read the part that was not written */
            entry->simulated_position -= (off_t)(n - written);
            break;
        }
    }

    if (off_in) {
        *off_in                   = entry->simulated_position;
        entry->simulated_position = saved_position;
    }

    fex_log("Simulated copy of %zu bytes from .fex file %s to fd %d\n", total,
            entry->original_filename, fd_out);
    if (total == 0 && saved_err != 0) {
        errno = saved_err;
        return -1;
    }
    return (ssize_t)total;
}

ssize_t copy_file_range(int fd_in, off64_t *off_in, int fd_out, off64_t *off_out, size_t len,
                        unsigned int flags)
{
    fex_init();
    fex_log("copy_file_range(%d, %p, %d, %p, %zu, %u)\n", fd_in, (void *)off_in, fd_out,
            (void *)off_out, len, flags);

    fex_file_entry_t *entry = find_fex_file_by_fd(fd_in);
    if (!entry) {
        if (!orig_copy_file_range) {
            errno = ENOSYS;
            return -1;
        }
        return orig_copy_file_range(fd_in, off_in, fd_out, off_out, len, flags);
    }

    if (flags != 0 || (off_in && *off_in < 0) || (off_out && *off_out < 0)) {
        errno = EINVAL;
        return -1;
    }
    return fex_copy_generated(entry, off_in, fd_out, off_out, len);
}

ssize_t splice(int fd_in, off64_t *off_in, int fd_out, off64_t *off_out, size_t len,
               unsigned int flags)
{
    fex_init();
    fex_log("splice(%d, %p, %d, %p, %zu, %u)\n", fd_in, (void *)off_in, fd_out, (void *)off_out,
            len, flags);

    fex_file_entry_t *entry = find_fex_file_by_fd(fd_in);
    if (!entry) {
        if (!orig_splice) {
            errno = ENOSYS;
            return -1;
        }
        return orig_splice(fd_in, off_in, fd_out, off_out, len, flags);
    }

    /* With a file as the source, the destination must be a pipe, and a pipe
     * takes no offset: the same errors the kernel gives. */
    struct stat out_st;
    if (orig_fstat(fd_out, &out_st) != 0) {
        return -1;
    }
    if (!S_ISFIFO(out_st.st_mode)) {
        errno = EINVAL;
        return -1;
    }
    if (off_out) {
        errno = ESPIPE;
        return -1;
    }
    if (off_in && *off_in < 0) {
        errno = EINVAL;
        return -1;
    }

    /* Like the kernel, move no more than the pipe has room for. Callers often
     * read the other end of the pipe themselves after splice() returns, so
     * blocking on a full pipe here would deadlock them. The estimate is
     * conservative: queued data may occupy partly used pages. */
    long pipe_size = fcntl(fd_out, F_GETPIPE_SZ);
    int  queued    = 0;
    if (pipe_size > 0 && ioctl(fd_out, FIONREAD, &queued) == 0) {
        long page = sysconf(_SC_PAGESIZE);
        long used = queued > 0 ? ((queued + page - 1) / page + 1) * page : 0;
        long room = pipe_size - used;
        if (room < (long)PIPE_BUF)
            room = PIPE_BUF; /* blocks if the pipe is full, as splice() would */
        len = MIN(len, (size_t)room);
    } else {
        len = MIN(len, (size_t)PIPE_BUF);
    }

    return fex_copy_generated(entry, off_in, fd_out, NULL, len);
}

/* ========== statx ==========
 * statx() reports sizes like stat(), so report the generated size for .fex
 * files: by path, or by descriptor with AT_EMPTY_PATH. */
int statx(int dirfd, const char *pathname, int flags, unsigned int mask, struct statx *statxbuf)
{
    fex_init();
    fex_log("statx(%d, %s, %d, 0x%x, %p)\n", dirfd, pathname ? pathname : "(null)", flags, mask,
            (void *)statxbuf);

    if (!orig_statx) {
        errno = ENOSYS;
        return -1;
    }
    int result = orig_statx(dirfd, pathname, flags, mask, statxbuf);
    if (result != 0 || !statxbuf || !(statxbuf->stx_mask & STATX_SIZE) ||
        !S_ISREG(statxbuf->stx_mode)) {
        return result;
    }

    off_t simulated_size = -1;
    if ((flags & AT_EMPTY_PATH) && pathname && pathname[0] == '\0') {
        /* By descriptor: a tracked .fex fd (openat() fds are real temp files
         * that already have the right size) */
        fex_file_entry_t *entry = find_fex_file_by_fd(dirfd);
        if (entry) {
            simulated_size = entry->simulated_size;
        }
    } else if (pathname && should_process_as_fex(pathname)) {
        char *header_string = NULL, *footer_string = NULL;
        off_t header_len = 0, data_len = 0, footer_start = 0;
        if (generate_fex_code_data(pathname, (off_t)statxbuf->stx_size, &header_string,
                                   &footer_string, &simulated_size, &header_len, &data_len,
                                   &footer_start) != 0) {
            simulated_size = -1;
        }
        free(header_string);
        free(footer_string);
    }

    if (simulated_size > 0) {
        statxbuf->stx_size = (uint64_t)simulated_size;
        if (statxbuf->stx_mask & STATX_BLOCKS) {
            /* st_blocks counts 512-byte units */
            statxbuf->stx_blocks = ((uint64_t)simulated_size + 511) / 512;
        }
        fex_log("statx() reported simulated size %ld for .fex file\n", simulated_size);
    }
    return result;
}
/* ========== ADDITIONAL PUBLIC API (header compatibility) ========== */

int is_fex_file(const char *pathname) { return should_process_as_fex(pathname); }

char *resolve_pathname_at(int dirfd, const char *pathname)
{
    return resolve_openat_path(dirfd, pathname);
}

off_t get_real_file_position(fex_file_entry_t *entry, off_t simulated_position)
{
    if (!entry || !entry->header_string || !entry->footer_string) {
        return -1;
    }
    if (simulated_position < entry->header_len) {
        return -1; /* no single real position for header */
    }
    if (simulated_position >= entry->footer_start) {
        return -1; /* no real position for footer */
    }
    off_t data_offset = simulated_position - entry->header_len;
    return data_offset / (off_t)strlen(hex_table[0]);
}

int get_simulated_character(fex_file_entry_t *entry, off_t position)
{
    if (!entry || !entry->header_string || !entry->footer_string) {
        return -1;
    }
    if (position < 0 || position >= entry->simulated_size) {
        return -1;
    }
    if (position < entry->header_len) {
        return (unsigned char)entry->header_string[position];
    }
    if (position >= entry->footer_start) {
        off_t  pos        = position - entry->footer_start;
        size_t footer_len = strlen(entry->footer_string);
        if (pos >= (off_t)footer_len) {
            return -1;
        }
        return (unsigned char)entry->footer_string[pos];
    }
    /* Data region: reconstruct the hex digit at this position. */
    off_t       data_offset    = position - entry->header_len;
    off_t       real_position  = data_offset / (off_t)strlen(hex_table[0]);
    int         which_char     = (int)(data_offset % (off_t)strlen(hex_table[0]));
    bool        end_of_sixteen = ((real_position % 16) == 15);
    const char *hex_value;
    if (entry->original_fp == NULL || entry->buffer == NULL) {
        hex_value = end_of_sixteen ? hex_tableCR[0] : hex_table[0];
        return which_char < (int)strlen(hex_table[0]) ? (unsigned char)hex_value[which_char] : -1;
    }
    unsigned char byte = entry->buffer[real_position % entry->block_size];
    if (end_of_sixteen) {
        hex_value = hex_tableCR[byte & 255];
    } else {
        hex_value = hex_table[byte & 255];
    }
    if (which_char < 0 || which_char >= (int)strlen(hex_table[0])) {
        return -1;
    }
    return (unsigned char)hex_value[which_char];
}
