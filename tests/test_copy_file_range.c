/* Regression test: copy_file_range() from a .fex file must copy the generated
 * C code, not the raw file. GNU cat and cp copy this way when the output is a
 * regular file. Also checks the off_in/off_out rules and that copies from
 * regular files still work. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char want[65536];
static int  failed = 0;

static void expect(int ok, const char *what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        failed++;
}

static ssize_t read_all(int fd, char *buf, size_t cap)
{
    size_t len = 0;
    for (;;) {
        ssize_t n = read(fd, buf + len, cap - len);
        if (n < 0)
            return -1;
        if (n == 0 || len + (size_t)n == cap)
            return (ssize_t)(len + (size_t)n);
        len += (size_t)n;
    }
}

/* Create an empty temporary output file; returns its fd, path in `path` */
static int make_temp(char *path)
{
    strcpy(path, "/tmp/fex_cfr_test_XXXXXX");
    return mkstemp(path);
}

/* Read back a temporary file's contents */
static ssize_t read_back(const char *path, char *buf, size_t cap)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    ssize_t n = read_all(fd, buf, cap);
    close(fd);
    return n;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s <file.fex>\n", argv[0]);
        return 2;
    }
    const char *fex = argv[1];
    static char got[65536];
    char        out_path[64];

    /* Baseline: what open() + read() return */
    int fd = open(fex, O_RDONLY);
    if (fd < 0) {
        perror("open");
        return 2;
    }
    ssize_t want_len = read_all(fd, want, sizeof(want));
    close(fd);
    if (want_len < 40 || strncmp(want, "unsigned char ", 14) != 0) {
        printf("FAIL baseline: open()+read() did not return generated .fex content\n");
        return 1;
    }

    /* 1. Whole file, using and advancing the file positions */
    int     in    = open(fex, O_RDONLY);
    int     out   = make_temp(out_path);
    ssize_t total = 0, n;
    while ((n = copy_file_range(in, NULL, out, NULL, 1 << 20, 0)) > 0)
        total += n;
    close(in);
    close(out);
    ssize_t got_len = read_back(out_path, got, sizeof(got));
    unlink(out_path);
    expect(n == 0 && total == want_len && got_len == want_len &&
               memcmp(got, want, (size_t)want_len) == 0,
           "copies the generated content, then returns 0 at end of file");

    /* 2. off_in: copy 20 bytes from offset 10; the file position stays put */
    in             = open(fex, O_RDONLY);
    out            = make_temp(out_path);
    off64_t off_in = 10;
    n              = copy_file_range(in, &off_in, out, NULL, 20, 0);
    off_t pos      = lseek(in, 0, SEEK_CUR);
    close(in);
    close(out);
    got_len = read_back(out_path, got, sizeof(got));
    unlink(out_path);
    expect(n == 20 && off_in == 30 && pos == 0 && got_len == 20 && memcmp(got, want + 10, 20) == 0,
           "off_in: copies from the offset, advances *off_in, keeps the file position");

    /* 3. off_out: write at offset 5 of the output */
    in              = open(fex, O_RDONLY);
    out             = make_temp(out_path);
    off64_t off_out = 5;
    n               = copy_file_range(in, NULL, out, &off_out, 8, 0);
    close(in);
    close(out);
    got_len = read_back(out_path, got, sizeof(got));
    unlink(out_path);
    expect(n == 8 && off_out == 13 && got_len == 13 && memcmp(got + 5, want, 8) == 0,
           "off_out: writes at the offset and advances *off_out");

    /* 4. Regular (non-.fex) source files still go to the kernel unchanged */
    char src_path[64];
    int  src = make_temp(src_path);
    if (write(src, "plain bytes\n", 12) != 12)
        return 2;
    lseek(src, 0, SEEK_SET);
    out = make_temp(out_path);
    n   = copy_file_range(src, NULL, out, NULL, 100, 0);
    close(src);
    close(out);
    got_len = read_back(out_path, got, sizeof(got));
    unlink(src_path);
    unlink(out_path);
    expect(n == 12 && got_len == 12 && memcmp(got, "plain bytes\n", 12) == 0,
           "regular source files are copied unchanged");

    return failed ? 1 : 0;
}
