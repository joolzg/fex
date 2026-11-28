# Fex

Fex is an `LD_PRELOAD` library for Linux that makes any file ending in `.fex` read as **C source code containing that file's bytes as an array**. Nothing on disk changes: the C code is generated as programs read the file.

This lets you embed binary data in a C program without a code-generation step. Rename (or link) the data file to `.fex` and `#include` it:

```bash
printf 'Hi!' > greeting.fex
```

```c
/* main.c */
#include <stdio.h>
#include "greeting.fex"

int main(void)
{
    printf("%lu bytes: %.*s\n", greeting_SIZE, (int)greeting_SIZE, greeting);
    return 0;
}
```

```bash
LD_PRELOAD=/path/to/libfex.so gcc -o greet main.c
./greet    # 3 bytes: Hi!
```

With Fex loaded, the compiler, and any other supported reader, sees `greeting.fex` as:

```c
unsigned char greeting[] = {
0x48, 0x69, 0x21, 
};

unsigned long greeting_SIZE = 3;
```

## Building

You need CMake 3.16+ and a C11 compiler on Linux (glibc).

```bash
cmake -S . -B build
```

```bash
cmake --build build
```

This produces `build/src/libfex.so`, plus a demo program, `build/src/test_app`.

## Usage

Preload the library into any command:

```bash
LD_PRELOAD=$PWD/build/src/libfex.so xxd data.fex
```

Or use the wrapper script, which finds the library in `build/` for you:

```bash
./fex_run.sh gcc -c main.c
```

`fex_run.sh -d` turns on debug logging and `fex_run.sh -s` prints the files Fex is tracking when the program exits. `./demo.sh` runs `test_app` with and without Fex.

### Generated code

- **Variable name:** the file name without its directory or last extension. Any character that isn't a letter, digit or `_` becomes `_`, and a leading digit gets a `_` prefix. For example, `assets/2nd-file.v1.fex` becomes `_2nd_file_v1`.
- **Array:** `unsigned char NAME[]`, 16 hex values per line.
- **Size:** `unsigned long NAME_SIZE`, the original file size in bytes.

`stat()` and `fstat()` report the size of the generated code, so programs that size a buffer before reading get the right amount. `.fex` files are read-only through Fex: `openat()` with write flags fails with `EACCES`.

### Environment variables

| Variable | Effect |
|---|---|
| `FEX_DEBUG` | Log every intercepted call to stderr, prefixed with `[FEX]`. |
| `FEX_SHOW_STATUS` | At exit, print the `.fex` files that are still open. |
| `FEX_SIMPLE` | Replace the data with `!` characters instead of hex values (for testing). |
| `FEX_BLOCK_SIZE` | Bytes of the original file read at a time: 1024 to 1048576, default 4096. |

The on/off settings count as off when unset, empty, or set to `0`, `false`, `no` or `off` (any case). Any other value turns them on.

## How it works

`libfex.so` defines its own versions of the libc file functions. `LD_PRELOAD` makes the dynamic linker use them ahead of glibc's. Each one checks whether the file is a `.fex` file. If it isn't, the call goes straight to the real glibc function, found with `dlsym(RTLD_NEXT, ...)`.

- **`open()` and `fopen()`:** Fex tracks the open file and generates the C code on the fly as it is read. Each byte becomes six characters (`0x41, `), so any position in the generated text maps back to one byte of the original file. The original file is read in blocks of `FEX_BLOCK_SIZE`.
- **`openat()`:** Fex writes the same generated code to an unlinked temporary file in `/tmp` and returns a descriptor for that. The output is identical to the `open()` path, and calls Fex doesn't intercept, such as `mmap()` and `pread()`, also see the generated code.

The intercepted functions are:

- `open`, `openat`, `close`, `read`, `lseek`
- `fopen`, `fclose`, `fread`, `fgets`, `fgetc`, `getc`, `ungetc`, `fseek`, `ftell`, `rewind`, `fgetpos`, `fsetpos`, `feof`, `ferror`, `clearerr`, `fileno`
- `stat`, `fstat`, `fstatat`
- `open64`, `openat64`, `fopen64`, `lseek64`, `stat64`, `fstat64`, `fstatat64`, the large-file variants that Python, Rust programs and `_FILE_OFFSET_BITS=64` builds call
- `copy_file_range` and `splice`, which Fex emulates for `.fex` files by writing the generated code to the destination
- `statx`
- `__read_chk`, `__fread_chk`, `__fgets_chk`, the variants that optimized builds with `_FORTIFY_SOURCE` call

## Limitations

Fex only works for programs that read files through the functions listed above. Programs that use other calls see the raw file:

- **For files opened with `open()` or `fopen()`:** `pread`, `readv`, `mmap`, `sendfile`, `fread_unlocked`, `fgets_unlocked` and `getc_unlocked`.
- **For any `.fex` file:** glibc's older `__xstat` functions, which report the original size instead of the generated one.
- **Raw system calls:** programs that make system calls directly, without going through glibc, bypass Fex entirely.

So results vary by tool. GCC, `xxd`, `cat`, `cp`, `wc`, `stat` and Python's file reading all see the generated code, in both the GNU and the Rust-based uutils versions of those commands. One known exception: Python's `os.stat()` reports the original size, because it uses `__xstat`.

Other limitations:

- **Static binaries:** `LD_PRELOAD` has no effect on statically linked programs. It also has no effect on setuid programs.
- **Name matching:** Fex decides which files to convert by name alone (a `.fex` ending). It affects every program it is loaded into.
- **Security:** Fex changes what programs see on disk, so only use it in trusted development environments. [FEX_PROJECT_BREAKDOWN_AND_SECURITY.md](FEX_PROJECT_BREAKDOWN_AND_SECURITY.md) has a fuller risk assessment.

## Testing

```bash
ctest --test-dir build --output-on-failure
```

| Test | Checks |
|---|---|
| `test_loading` | The library loads and `fex_init` can be called. |
| `test_openat` | Smoke test: opens and reads a `.fex` fixture with `openat()`. |
| `test_ascii_reader` | Smoke test: reads a `.fex` fixture with `fopen()` and `fread()`. |
| `test_fclose_fd_reuse` | After `fclose()` on a `.fex` file, a regular file that reuses the fd reads its real contents. |
| `test_openat_matches_open` | `openat()` and `open()` return identical bytes and sizes, for files of 0 to 10,000 bytes. |
| `test_fortified_reads` | The `_chk` variants return generated code and still abort on overflow. |
| `test_largefile_variants` | `open64`, `openat64`, `fopen64`, `lseek64` and the `stat64` family behave like the plain functions. |
| `test_copy_file_range` | `copy_file_range` from a `.fex` file copies the generated code, following the offset rules. |
| `test_splice` | `splice` from a `.fex` file moves the generated code through a pipe without blocking, and gives the kernel's errors. |
| `test_statx` | `statx` reports the generated size by path and by descriptor. |

CI runs these tests on every push and pull request twice: in a normal build, and in a build with AddressSanitizer and UndefinedBehaviorSanitizer, which check for memory errors and undefined behavior (`.github/workflows/`).

## Project layout

| Path | Contents |
|---|---|
| `src/fex_preload.c` | The whole library: the intercepting functions, file tracking and code generation |
| `include/fex.h` | The tracking structure and internal function declarations |
| `src/test_app.c` | Demo program that runs common file I/O calls |
| `tests/` | Tests and `.fex` fixtures |
| `fex_run.sh`, `demo.sh`, `demo_final.sh` | Wrapper and demo scripts |

## License

MIT. See [LICENSE](LICENSE).
