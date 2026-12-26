# Compiler cache and linker (Linux and cloud builds)

Since 2026-12-24 a Linux build (Ninja or Makefiles, GCC or Clang) compiles through
[ccache](https://ccache.dev) when it is on `PATH`, and links with lld when the compiler accepts `-fuse-ld=lld`.
The Windows builds with the Visual Studio generator (the Release workflow, `tools\package.ps1`, the presets) are unchanged:
that generator ignores compiler launchers, and the linker switch is skipped for MSVC. The `Windows build` workflow
(`.github/workflows/windows.yml`, since 2026-12-24) builds with Ninja and MSVC instead, so `cmake/Ccache.cmake` puts
ccache in front of `cl` there; it keeps the cache between runs with `actions/cache` and configures with
`WH40K_TEST_PCH=OFF`, as ccache caches no MSVC precompiled header.

| CMake file | Option | What it does |
|---|---|---|
| `cmake/Ccache.cmake` | `WH40K_CCACHE` (ON) | every C and C++ compile goes through ccache, if found; a `CMAKE_CXX_COMPILER_LAUNCHER` given on the command line is kept |
| `cmake/FastLinker.cmake` | `WH40K_LLD` (ON) | `-fuse-ld=lld`, if the compiler accepts it |

## What the cache does

A file compiled before with the same compiler, flags and preprocessed input is copied from the cache instead of
compiled again. It doesn't make the first build in an empty cache faster. It does make these fast:

- a rebuild after switching branches and back, or after a change that touches a shared header and is then reverted;
- a second build directory of the same configuration: a wiped `build/linux`, or a second checkout of `main` beside the
  branch (a comparison build for the arena), since paths under the checkout's parent folder are hashed relative to the
  build directory (`CCACHE_BASEDIR`) and Debug info names the build directory as `.` (`-fdebug-prefix-map`; a
  debugger then reads source paths relative to where it runs). Across checkouts only the libraries share (the engine,
  the client logic, the bot and the dependencies): the test programs, the client and the arena have the checkout's
  absolute path in their flags (`WH40K_REPO_ROOT`), so each checkout compiles its own;
- a fresh container, once the cache is carried over (below).

The test targets' precompiled headers (`cmake/TestPch.cmake`) are not taken from the cache (since 2026-12-26, D-290):
`cmake/ccache_launch.sh`, the launcher, compiles an output named `*.gch` without ccache, as GCC wrongly reads a cached
`.gch` written where the headers had other modification times ("redefinition of ..." in the files that read it). The
files that read a `.gch` are cached: the launcher sets ccache's
`sloppiness` to `pch_defines,time_macros,include_file_mtime,include_file_ctime`, which GCC's precompiled headers need.
Every compile of the build is cacheable (checked with `ccache -s`: 100% cacheable calls, 0 uncacheable).

The cache is safe to share: ccache's key hashes the compiler (its size and modification time), every flag and the
input after preprocessing (in direct mode, each included file's contents), so any change misses; a hit is always the
object the same compile would have produced. Debug and Release, or a `-D` option, are different flags and keep
separate entries.

## Measured (2026-12-24, a 4-core, 15 GB cloud container, GCC 13.3, Debug, `ninja -j3`)

`wh40k_ai_tests` and what it needs (the engine, the client logic, the bot and 82 test files: 311 compiles):

| | Time |
|---|---|
| empty cache (fills it) | 36 min, then GNU ld was killed for lack of memory at the link |
| wiped build folder, warm cache | 2.5 min (303 of 303 compiles from the cache) |
| warm cache after restoring it from the shared folder | the engine, client logic and bot (218 compiles) in 2 min |
| the link with lld | 26 s |

The cache held 1.2 GB (ccache compresses) for those files; the objects themselves are about 13 GB, one test file's up
to 600 MB, because the engine's templates come with full debug info. That is why GNU ld runs out of memory linking the
Debug test programs here and lld (which maps its inputs instead) doesn't. A full Debug build's cache is expected to be
a few GB, a full Release build's about 4.5 GB (D-290); `tools/build_cache.sh` sets ccache's maximum to 6 GB
(`BUILD_CACHE_MAX_SIZE`). A save is as large as the cache (ccache's files are compressed already): at the old 12 GB
maximum a container that had built several branches saved 13 GB (D-292).

## Fresh containers: `tools/build_cache.sh`

Each milestone runs in a fresh container, whose cache starts empty and is lost when the container goes. The script
carries it through the project's shared folder (`/mnt/project-files/build_cache/`, `BUILD_CACHE_DIR`):

```bash
tools/build_cache.sh restore   # at the start: installs ccache if missing (apt), unpacks the last saved cache
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/linux -j4
tools/build_cache.sh save      # after a build: packs the cache into the shared folder
tools/build_cache.sh stats     # hits, misses and size
```

The shared folder takes files of up to about 500 MB, so a save is a tar split into 400 MB parts in a folder of its own
(`save-<time>-<pid>/`, with a file `complete` once it is whole), and `latest` names the last one published. A save
(D-292):

- first deletes the complete saves but the two newest and the one `latest` names, and the saves that died: a folder
  without `complete` in which nothing was written for 30 minutes (a save in progress writes a part every few seconds,
  so another thread's save is never taken for a dead one). There is no lock (the shared folder is a network mount);
  a restore running meanwhile reads a kept save.
- is not made when the saves already there and this cache would hold more than 25 GB together
  (`BUILD_CACHE_BUDGET_GB`; the project's files have a 50 GB limit that other threads' files share): it says so and
  exits with 1, and the previous save stays. A save in progress counts at the size it reserved first (`reserved` in
  its folder), so two saves at once can't both pass the budget once each sees the other's folder;
- takes each part's checksum as it is written and reads every part back, then waits for the mount (rclone) to
  upload every part before writing `complete`: rclone uploads a closed file in the background and gives it the store's
  modification time once it is uploaded (whole microseconds, so a part already uploaded when its time was noted counts too), so a part whose time never changes was not kept (15 minutes at most,
  `BUILD_CACHE_UPLOAD_WAIT`). A store that is full can accept a write and not keep it, and such a save looked whole. A
  save that fails is deleted. This is what the mount shows; nothing reads the store past rclone's cache.

Should `latest` ever name a folder that is gone, `restore` reads the newest complete save. A saved cache from a
container with a different compiler simply misses.

Configure only after `restore` (or after installing ccache): CMake looks for ccache when it configures, so a build
folder configured without it keeps compiling without it until it is reconfigured.

The environment's setup script can install ccache and the X11/GL packages for every new container (`apt-get install -y
ccache libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl1-mesa-dev`); `restore` installs ccache itself
when it is missing.
