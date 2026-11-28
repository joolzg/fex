# TODO

Known gaps and issues, roughly in priority order within each section. Functions are in `src/fex_preload.c` unless noted.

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
