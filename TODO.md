# TODO

Known gaps and issues, roughly in priority order within each section. Functions are in `src/fex_preload.c` unless noted.

## Refactoring

Do these before the bug fixes below: once the code is split, each of those bugs is confined to one file.

- [ ] **Split `src/fex_preload.c` (about 2,300 lines) into files with one job each.** The core files (`init`, `paths`, `codegen`, `tracking`) never call the intercepting functions; the `hooks_*` files are thin layers on top of them.

  | File | Contents |
  |---|---|
  | `src/fex_internal.h` | Private header: pointers to the real glibc functions, shared settings and the tracked-file list, `MIN`, and declarations for everything below |
  | `src/init.c` | Setup on load, loading the real glibc functions, the `FEX_*` settings, `fex_log`, `fex_status_print` |
  | `src/paths.c` | The directory fd map, the path cache, `resolve_openat_path`, `should_process_as_fex` |
  | `src/codegen.c` | The hex tables, `generate_c_variable_name`, `generate_fex_code_data`, `read_bytes_from_buffer`, `create_fex_temp_file` |
  | `src/tracking.c` | The tracked-file list (find, track, untrack, status report) and block buffering |
  | `src/hooks_fd.c` | `open`, `openat`, `close`, `read`, `lseek`, their `64` versions, `__read_chk` |
  | `src/hooks_stdio.c` | `fopen` through `fileno`, `fopen64`, `__fread_chk`, `__fgets_chk` |
  | `src/hooks_stat.c` | `stat`, `fstat`, `fstatat`, their `64` versions, `statx` |
  | `src/hooks_copy.c` | `copy_file_range`, `splice` and `fex_copy_generated()` |

  Move the code without changing any logic, in a commit of its own, so it can be reviewed with `git diff --color-moved`. Afterwards, update the project layout table in the README and the file references in this TODO.
- [ ] **Stop exporting internal functions.** `libfex.so` exports 23 internal functions besides `fex_init` and the intercepting functions, such as `track_fex_file_fd`, `read_bytes_from_buffer` and `fex_log`. Fex is loaded into every program, so a program with its own function of the same name would clash with Fex's. Build with `-fvisibility=hidden` and mark only the intercepting functions and `fex_init` for export. Check that the exported list loses nothing but those 23 names.
- [ ] **Share one setup function for tracking entries.** `track_fex_file_fd()` and `track_fex_file_fp()` set up a new entry with the same 34 lines of code, differing only in whether `fp` is set. Move that into one function.
- [ ] **Share one simulated-size calculation.** `generate_fex_code_data()` is called in 7 places, several only to get the generated size for `stat()`-style results, each freeing the header and footer strings afterwards. Add a `fex_simulated_size()` helper.

## Interception gaps

Programs that read `.fex` files these ways still see the raw file or its original size.

- [ ] **`pread`, `pread64`, `preadv`, `readv`.** Not hooked, so reads at an offset or into several buffers return raw bytes for files opened with `open()`/`fopen()`. Python's `os.pread()` and Rust's `FileExt::read_at()` use them. They could be served by `read_bytes_from_buffer()` at the requested position without moving the file position, like the `off_in` handling in `fex_copy_generated()`.
- [ ] **`sendfile`, `sendfile64`.** Not hooked, so copies with these return raw bytes for `.fex` sources (Python's `shutil.copyfile` uses them). They could be emulated with `fex_copy_generated()`, like `copy_file_range`.
- [ ] **`mmap`, `mmap64`.** Not hooked, so a memory-mapped `.fex` file opened with `open()` shows the raw bytes. A fix could map the file served for `openat()` instead (see `create_fex_temp_file()`). Files opened with `openat()` already work, because they are real temporary files.
- [ ] **Python's `os.stat()` reports the original size.** Python calls glibc's old `__xstat`, `__fxstat`, `__lxstat` and `__fxstatat` functions (and their `64` versions), which Fex doesn't hook. Their extra first argument is a version number; after that they work like `stat()`.
- [ ] **The `*_unlocked` stdio functions.** `fread_unlocked`, `fgets_unlocked` and `getc_unlocked` aren't hooked, and neither are their `_chk` variants.
- [ ] **Raw system calls.** Programs that make system calls directly, without going through glibc, can't be intercepted with `LD_PRELOAD`. Document only; no fix planned.

## Bugs

- [ ] **Tracking entries are used without the lock.** `find_fex_file_by_fd()` and `find_fex_file_by_fp()` take `fex_files_mutex` only while searching, then return a pointer to the entry. If another thread calls `close()` or `fclose()` on the same file meanwhile, the entry is freed while still in use. `read()`, `fread()`, `lseek()` and the other hooks also update `simulated_position` without the lock. Fix with a reference count on each entry, or by holding the lock for the whole operation.
- [ ] **`open()` and `openat()` treat write flags differently.** `openat()` refuses to open a `.fex` file for writing and fails with `EACCES`. `open()` opens the real file for writing and simply doesn't track it. Pick one behavior for both; the README currently describes the `openat()` one.
- [ ] **`stat()` and `statx()` report different block counts.** `stat()`, `fstat()` and `fstatat()` count blocks in `st_blksize` units (4 KB by default), but `st_blocks` should be in 512-byte units, which is what `statx()` uses. Sizes match; only block counts differ. Change the `stat` family to 512-byte units.
- [ ] **`O_TMPFILE` loses its file mode.** `open()`, `openat()`, `open64()` and `openat64()` read the mode argument only when `O_CREAT` is set. With `O_TMPFILE` they pass mode `0`, so a file later given a name with `linkat()` has no permissions. Also read the mode when `(flags & O_TMPFILE) == O_TMPFILE`.

## Cleanup

- [ ] **Remove the unused `#include <zlib.h>`.** Nothing uses zlib, but the include makes the zlib headers a build requirement.
- [ ] **Fix the Debug-build warnings.** There are 36: 27 `-Wpedantic` warnings from casting `dlsym()` results to function pointers, 5 `-Wsign-compare`, 3 `-Wnonnull-compare` and 1 `-Wunused-function` (`cleanup_path_cache`). The `dlsym()` casts can be silenced with the documented `*(void **)(&fn) = dlsym(...)` form.
- [ ] **Build or delete `tests/test_memory_corruption.c`.** It isn't listed in `tests/CMakeLists.txt`, so it never runs. Its notes are in `tests/README_corruption_tests.md`.
- [ ] **Update `FEX_PROJECT_BREAKDOWN_AND_SECURITY.md`.** It describes `test_loading.c` as the only test and reports "1/1 tests passed". There are now 10 tests, and many more functions are hooked.
- [ ] **Turn `test_openat` and `test_ascii_reader` into real tests.** They only fail if the file can't be opened; neither checks the content it reads.
- [ ] **Review `demo_final.sh`.** It overlaps with `demo.sh` and isn't mentioned in the README.
