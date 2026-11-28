/* Regression test: splice() from a .fex file into a pipe must move the
 * generated C code, not the raw file. uutils cat copies this way: it splices
 * the file into its own pipe, then drains that pipe itself, all in one thread.
 * The file used here is much larger than a pipe's buffer, so this also checks
 * that a splice() never blocks on a full pipe (which would deadlock). */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failed = 0;

static void expect(int ok, const char *what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        failed++;
}

/* Read a whole fd into a malloc'd buffer; returns its length */
static ssize_t read_all(int fd, char **out)
{
    size_t cap = 1 << 16, len = 0;
    char  *buf = malloc(cap);
    for (;;) {
        if (len == cap)
            buf = realloc(buf, cap *= 2);
        ssize_t n = read(fd, buf + len, cap - len);
        if (n <= 0)
            break;
        len += (size_t)n;
    }
    *out = buf;
    return (ssize_t)len;
}

int main(void)
{
    alarm(30); /* fail rather than hang if splice() deadlocks */

    /* A .fex file several times larger than the default 64 KB pipe buffer */
    char path[] = "/tmp/fex_splice_test_XXXXXX.fex";
    int  fd     = mkstemps(path, 4);
    if (fd < 0) {
        perror("mkstemps");
        return 2;
    }
    for (int i = 0; i < 300000; i++) {
        unsigned char b = (unsigned char)(i * 31 + 7);
        if (write(fd, &b, 1) != 1)
            return 2;
    }
    close(fd);

    /* Baseline: what open() + read() return */
    char   *want;
    int     in       = open(path, O_RDONLY);
    ssize_t want_len = read_all(in, &want);
    close(in);
    if (want_len < 1000000 || strncmp(want, "unsigned char ", 14) != 0) {
        printf("FAIL baseline: open()+read() did not return generated .fex content\n");
        unlink(path);
        return 1;
    }

    /* 1. splice the whole file through a pipe, draining it in the same thread */
    int pipefd[2];
    if (pipe(pipefd) != 0)
        return 2;
    char   *got     = malloc((size_t)want_len + 1);
    ssize_t got_len = 0, n;
    in              = open(path, O_RDONLY);
    while ((n = splice(in, NULL, pipefd[1], NULL, 1 << 20, 0)) > 0) {
        while (n > 0) {
            ssize_t r = read(pipefd[0], got + got_len, (size_t)n);
            if (r <= 0)
                break;
            got_len += r;
            n -= r;
        }
    }
    close(in);
    expect(n == 0 && got_len == want_len && memcmp(got, want, (size_t)want_len) == 0,
           "splices the generated content through a pipe without blocking");

    /* 2. off_in: 20 bytes from offset 10; the file position stays put */
    in             = open(path, O_RDONLY);
    off64_t off_in = 10;
    n              = splice(in, &off_in, pipefd[1], NULL, 20, 0);
    off_t   pos    = lseek(in, 0, SEEK_CUR);
    char    part[20];
    ssize_t r = read(pipefd[0], part, sizeof(part));
    expect(n == 20 && off_in == 30 && pos == 0 && r == 20 && memcmp(part, want + 10, 20) == 0,
           "off_in: splices from the offset, advances *off_in, keeps the file position");

    /* 3. The kernel's errors: destination not a pipe, or an offset for a pipe */
    int     not_pipe = open("/dev/null", O_WRONLY);
    off64_t off_out  = 0;
    errno            = 0;
    n                = splice(in, NULL, not_pipe, NULL, 10, 0);
    expect(n == -1 && errno == EINVAL, "a destination that isn't a pipe gives EINVAL");
    errno = 0;
    n     = splice(in, NULL, pipefd[1], &off_out, 10, 0);
    expect(n == -1 && errno == ESPIPE, "an offset for the pipe gives ESPIPE");
    close(not_pipe);
    close(in);

    /* 4. Regular (non-.fex) source files still go to the kernel unchanged */
    char plain[] = "/tmp/fex_splice_plain_XXXXXX";
    int  src     = mkstemp(plain);
    if (write(src, "plain bytes\n", 12) != 12)
        return 2;
    lseek(src, 0, SEEK_SET);
    n = splice(src, NULL, pipefd[1], NULL, 100, 0);
    r = read(pipefd[0], part, sizeof(part));
    close(src);
    unlink(plain);
    expect(n == 12 && r == 12 && memcmp(part, "plain bytes\n", 12) == 0,
           "regular source files are spliced unchanged");

    close(pipefd[0]);
    close(pipefd[1]);
    free(want);
    free(got);
    unlink(path);
    return failed ? 1 : 0;
}
