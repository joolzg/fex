/* Regression test: statx() must report the generated size of a .fex file, like
 * stat() does: by path, without following symlinks, and by descriptor with
 * AT_EMPTY_PATH. uutils stat and Rust's std::fs::metadata() use statx(). */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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

    struct stat st;
    if (stat(path, &st) != 0) {
        perror("stat");
        return 2;
    }
    const off_t generated = st.st_size;

    /* The real size, which stat() must not be reporting */
    int  fd = open(path, O_RDONLY);
    char buf[65536];
    if (fd < 0 || generated <= 0) {
        printf("FAIL baseline: stat() failed or reported no size\n");
        return 1;
    }
    ssize_t n = read(fd, buf, sizeof(buf));
    close(fd);
    if (n != generated || strncmp(buf, "unsigned char ", 14) != 0) {
        printf("FAIL baseline: stat() size doesn't match the generated content\n");
        return 1;
    }

    struct statx stx;
    expect(statx(AT_FDCWD, path, 0, STATX_BASIC_STATS, &stx) == 0 &&
               (off_t)stx.stx_size == generated,
           "statx() by path reports the generated size");
    expect(statx(AT_FDCWD, path, AT_SYMLINK_NOFOLLOW, STATX_BASIC_STATS, &stx) == 0 &&
               (off_t)stx.stx_size == generated,
           "statx(AT_SYMLINK_NOFOLLOW) reports the generated size");

    fd = open(path, O_RDONLY);
    expect(fd >= 0 && statx(fd, "", AT_EMPTY_PATH, STATX_BASIC_STATS, &stx) == 0 &&
               (off_t)stx.stx_size == generated,
           "statx(AT_EMPTY_PATH) on an open() descriptor reports the generated size");
    close(fd);

    /* Regular (non-.fex) files are unchanged */
    char plain[] = "/tmp/fex_statx_plain_XXXXXX";
    int  pfd     = mkstemp(plain);
    if (write(pfd, "12345", 5) != 5)
        return 2;
    close(pfd);
    expect(statx(AT_FDCWD, plain, 0, STATX_BASIC_STATS, &stx) == 0 && stx.stx_size == 5,
           "regular files report their real size");
    unlink(plain);

    return failed ? 1 : 0;
}
