/* Regression test: the _FORTIFY_SOURCE variants of read(), fread() and fgets()
 * must return generated .fex content, like the plain functions.
 *
 * Optimized builds with _FORTIFY_SOURCE call __read_chk(), __fread_chk() and
 * __fgets_chk() instead of the plain functions. Whether the compiler does that
 * depends on its defaults, so this test calls them directly. It also checks
 * that an oversized request still aborts, as glibc's versions do. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

ssize_t __read_chk(int fd, void *buf, size_t nbytes, size_t buflen);
size_t  __fread_chk(void *ptr, size_t ptrlen, size_t size, size_t nmemb, FILE *stream);
char   *__fgets_chk(char *s, size_t size, int n, FILE *stream);

/* The first line libfex generates for tests/fixtures/test.fex */
static const char expected_header[] = "unsigned char test[] = {\n";

static int check(const char *name, const char *got)
{
    if (strncmp(got, expected_header, strlen(expected_header)) != 0) {
        printf("FAIL %s: expected generated .fex content, got:\n%.40s\n", name, got);
        return 1;
    }
    printf("ok   %s\n", name);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s <tests/fixtures/test.fex>\n", argv[0]);
        return 2;
    }
    int  failed = 0;
    char buf[64];

    /* __read_chk */
    memset(buf, 0, sizeof(buf));
    int fd = open(argv[1], O_RDONLY);
    if (fd < 0) {
        perror("open");
        return 2;
    }
    (void)__read_chk(fd, buf, sizeof(buf) - 1, sizeof(buf));
    close(fd);
    failed += check("__read_chk", buf);

    /* __fread_chk */
    memset(buf, 0, sizeof(buf));
    FILE *fp = fopen(argv[1], "r");
    if (!fp) {
        perror("fopen");
        return 2;
    }
    (void)__fread_chk(buf, sizeof(buf), 1, sizeof(buf) - 1, fp);
    fclose(fp);
    failed += check("__fread_chk", buf);

    /* __fgets_chk: reads exactly the first line */
    memset(buf, 0, sizeof(buf));
    fp = fopen(argv[1], "r");
    if (!fp) {
        perror("fopen");
        return 2;
    }
    if (!__fgets_chk(buf, sizeof(buf), (int)sizeof(buf), fp) || strcmp(buf, expected_header) != 0) {
        printf("FAIL __fgets_chk: got \"%s\"\n", buf);
        failed++;
    } else {
        printf("ok   __fgets_chk\n");
    }
    fclose(fp);

    /* An oversized __read_chk must still abort (the hardening is kept) */
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        dup2(devnull, STDERR_FILENO); /* hide the "buffer overflow detected" message */
        int child_fd = open(argv[1], O_RDONLY);
        (void)__read_chk(child_fd, buf, sizeof(buf) + 1, sizeof(buf));
        _exit(0); /* only reached if the check did not fire */
    }
    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT) {
        printf("ok   oversized __read_chk aborts\n");
    } else {
        printf("FAIL oversized __read_chk did not abort\n");
        failed++;
    }

    return failed ? 1 : 0;
}
