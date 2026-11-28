/* Regression test: the large-file (64-bit) variants open64(), openat64(),
 * fopen64(), lseek64(), stat64(), fstat64() and fstatat64() must behave like
 * the plain functions on a .fex file. Python, Rust programs and anything built
 * with _FILE_OFFSET_BITS=64 call these instead of open(), stat() and so on. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static ssize_t read_all(int fd, char *buf, size_t cap)
{
    size_t len = 0;
    for (;;) {
        ssize_t n = read(fd, buf + len, cap - len);
        if (n < 0)
            return -1;
        if (n == 0)
            return (ssize_t)len;
        len += (size_t)n;
        if (len == cap)
            return (ssize_t)len;
    }
}

static int failed = 0;

static void expect(int ok, const char *what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        failed++;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s <file.fex>\n", argv[0]);
        return 2;
    }
    const char *path = argv[1];
    static char want[65536], got[65536];

    /* Baseline: what open() + read() return */
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        perror("open");
        return 2;
    }
    ssize_t want_len = read_all(fd, want, sizeof(want));
    close(fd);
    if (want_len <= 0 || strncmp(want, "unsigned char ", 14) != 0) {
        printf("FAIL baseline: open()+read() did not return generated .fex content\n");
        return 1;
    }

    fd = open64(path, O_RDONLY);
    expect(fd >= 0 && read_all(fd, got, sizeof(got)) == want_len &&
               memcmp(got, want, (size_t)want_len) == 0,
           "open64() reads the same content as open()");
    expect(fd >= 0 && lseek64(fd, 0, SEEK_END) == want_len,
           "lseek64(SEEK_END) is the generated size");
    struct stat64 st;
    expect(fd >= 0 && fstat64(fd, &st) == 0 && st.st_size == want_len,
           "fstat64() reports the generated size");
    if (fd >= 0)
        close(fd);

    fd = openat64(AT_FDCWD, path, O_RDONLY);
    expect(fd >= 0 && read_all(fd, got, sizeof(got)) == want_len &&
               memcmp(got, want, (size_t)want_len) == 0,
           "openat64() reads the same content as open()");
    if (fd >= 0)
        close(fd);

    FILE  *fp = fopen64(path, "r");
    size_t n  = fp ? fread(got, 1, sizeof(got), fp) : 0;
    expect(fp && n == (size_t)want_len && memcmp(got, want, n) == 0,
           "fopen64() + fread() read the same content as open()");
    if (fp)
        fclose(fp);

    expect(stat64(path, &st) == 0 && st.st_size == want_len, "stat64() reports the generated size");
    expect(fstatat64(AT_FDCWD, path, &st, 0) == 0 && st.st_size == want_len,
           "fstatat64() reports the generated size");

    return failed ? 1 : 0;
}
