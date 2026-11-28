/* Regression test: openat() on a .fex file must return exactly the same bytes,
 * and report the same size, as open() on the same file.
 *
 * openat() serves .fex files from a generated temporary file while open() and
 * fopen() generate the content on the fly; the two used to format the C array
 * differently. Files of several sizes are checked: empty, around the 16-bytes-
 * per-line boundary, and larger than the 4 KB read block. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Read a whole fd into a malloc'd buffer; returns length, or -1 on error */
static ssize_t read_all(int fd, char **out)
{
    size_t cap = 4096, len = 0;
    char  *buf = malloc(cap);
    if (!buf)
        return -1;
    for (;;) {
        if (len == cap) {
            cap *= 2;
            char *grown = realloc(buf, cap);
            if (!grown) {
                free(buf);
                return -1;
            }
            buf = grown;
        }
        ssize_t n = read(fd, buf + len, cap - len);
        if (n < 0) {
            free(buf);
            return -1;
        }
        if (n == 0)
            break;
        len += (size_t)n;
    }
    *out = buf;
    return (ssize_t)len;
}

/* Returns 0 if open() and openat() agree for a .fex file of `size` bytes */
static int check_size(size_t size)
{
    char path[] = "/tmp/fex_openat_test_XXXXXX.fex";
    int  fd     = mkstemps(path, 4);
    if (fd < 0) {
        perror("mkstemps");
        return 1;
    }
    for (size_t i = 0; i < size; i++) {
        unsigned char byte = (unsigned char)(i * 37 + 11);
        if (write(fd, &byte, 1) != 1) {
            perror("write");
            close(fd);
            unlink(path);
            return 1;
        }
    }
    close(fd);

    int         rc       = 1;
    char       *via_open = NULL, *via_openat = NULL;
    struct stat st_open, st_openat, st_path;

    int fd_open   = open(path, O_RDONLY);
    int fd_openat = openat(AT_FDCWD, path, O_RDONLY);
    if (fd_open < 0 || fd_openat < 0) {
        perror("open/openat");
        goto out;
    }
    if (fstat(fd_open, &st_open) != 0 || fstat(fd_openat, &st_openat) != 0 ||
        stat(path, &st_path) != 0) {
        perror("stat");
        goto out;
    }
    ssize_t len_open   = read_all(fd_open, &via_open);
    ssize_t len_openat = read_all(fd_openat, &via_openat);
    if (len_open < 0 || len_openat < 0) {
        perror("read");
        goto out;
    }

    if (len_open != len_openat || memcmp(via_open, via_openat, (size_t)len_open) != 0) {
        printf("FAIL size=%zu: open() read %zd bytes, openat() read %zd bytes, contents differ\n",
               size, len_open, len_openat);
        goto out;
    }
    if (st_open.st_size != len_open || st_openat.st_size != len_open ||
        st_path.st_size != len_open) {
        printf("FAIL size=%zu: read %zd bytes but fstat(open)=%ld fstat(openat)=%ld stat=%ld\n",
               size, len_open, (long)st_open.st_size, (long)st_openat.st_size,
               (long)st_path.st_size);
        goto out;
    }
    printf("ok   size=%zu: %zd bytes identical, sizes agree\n", size, len_open);
    rc = 0;

out:
    if (fd_open >= 0)
        close(fd_open);
    if (fd_openat >= 0)
        close(fd_openat);
    free(via_open);
    free(via_openat);
    unlink(path);
    return rc;
}

int main(void)
{
    const size_t sizes[] = {0, 1, 15, 16, 17, 4095, 4096, 4097, 10000};
    int          failed  = 0;
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        failed += check_size(sizes[i]);
    }
    return failed ? 1 : 0;
}
