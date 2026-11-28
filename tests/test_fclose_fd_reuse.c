/* Regression test: after fopen()/fclose() of a .fex file, a regular file that
 * reuses the same file descriptor number must read back its real contents.
 *
 * fclose() closes the stream's fd inside libc, bypassing the close() hook, so
 * the library has to drop its tracking entry in fclose(). If it doesn't, read()
 * on the reused fd is served generated .fex content instead. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char plain_content[] = "plain text, not a .fex file\n";

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s <file.fex>\n", argv[0]);
        return 2;
    }

    /* Create a regular (non-.fex) file with known contents. */
    char plain_path[] = "/tmp/fex_fclose_test_XXXXXX";
    int  plain_fd     = mkstemp(plain_path);
    if (plain_fd < 0) {
        perror("mkstemp");
        return 2;
    }
    if (write(plain_fd, plain_content, strlen(plain_content)) != (ssize_t)strlen(plain_content)) {
        perror("write");
        unlink(plain_path);
        return 2;
    }
    close(plain_fd);

    /* Open, read and close the .fex file through stdio. */
    FILE *fex = fopen(argv[1], "r");
    if (!fex) {
        perror("fopen");
        unlink(plain_path);
        return 2;
    }
    int  fex_fd = fileno(fex);
    char buf[256];
    if (fread(buf, 1, 16, fex) == 0) {
        fprintf(stderr, "fread on .fex file returned nothing\n");
        fclose(fex);
        unlink(plain_path);
        return 1;
    }
    fclose(fex);

    /* The lowest free fd is reused, so this normally gets fex_fd back. */
    plain_fd = open(plain_path, O_RDONLY);
    unlink(plain_path);
    if (plain_fd < 0) {
        perror("open");
        return 2;
    }
    printf(".fex fd was %d, regular file fd is %d\n", fex_fd, plain_fd);

    ssize_t n = read(plain_fd, buf, sizeof(buf) - 1);
    close(plain_fd);
    buf[n > 0 ? n : 0] = '\0';

    if (strcmp(buf, plain_content) != 0) {
        printf("FAIL: regular file read back as:\n%s\n", buf);
        return 1;
    }
    printf("PASS: regular file read back its real contents\n");
    return 0;
}
