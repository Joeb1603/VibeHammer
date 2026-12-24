#!/usr/bin/env bash
# Carries the compiler cache (ccache, cmake/Ccache.cmake) between cloud containers through the project's shared folder.
# Each milestone runs in a fresh container, whose cache starts empty; restoring the last saved cache lets the first
# build reuse every file a container compiled before with the same compiler, flags and input.
#
#   tools/build_cache.sh restore   # at the start of a session: install ccache if missing, unpack the saved cache
#   tools/build_cache.sh save      # after a build: pack the cache into the shared folder (the last save wins)
#   tools/build_cache.sh stats     # ccache's hit counts and size
#
# A cache from another container is safe to use: ccache's key is a hash of the compiler (its size and modification
# time), the flags and the preprocessed input, so a changed compiler or header misses, never hits stale code.
# The shared folder is BUILD_CACHE_DIR (default /mnt/project-files/build_cache); docs/dev/compiler_cache.md has more.
set -euo pipefail

shared="${BUILD_CACHE_DIR:-/mnt/project-files/build_cache}"
# The shared folder takes files of up to about 500 MB, so the archive is split into parts in a folder of its own, and
# the file "latest" names the folder of the last complete save.
part_size=400M
max_size="${BUILD_CACHE_MAX_SIZE:-12G}"

ensure_ccache() {
    if ! command -v ccache >/dev/null 2>&1; then
        echo "build_cache: installing ccache"
        apt-get install -y ccache >/dev/null 2>&1 || { apt-get update >/dev/null && apt-get install -y ccache >/dev/null; }
    fi
    ccache --max-size "$max_size" >/dev/null
}

cache_dir() { ccache --get-config cache_dir; }

case "${1:-}" in
    restore)
        ensure_ccache
        saved=""
        [[ -f "$shared/latest" ]] && saved="$shared/$(cat "$shared/latest")"
        if [[ -n "$saved" && -d "$saved" ]]; then
            dir="$(cache_dir)"
            mkdir -p "$dir"
            start=$SECONDS
            cat "$saved"/ccache.tar.* | tar -xf - -C "$dir"
            echo "build_cache: restored $(du -sh "$dir" | cut -f1) into $dir in $((SECONDS - start)) s"
        else
            echo "build_cache: no saved cache in $shared (the first build fills one; save it with 'save')"
        fi
        ccache --zero-stats >/dev/null
        ;;
    save)
        command -v ccache >/dev/null 2>&1 || { echo "build_cache: ccache is not installed" >&2; exit 1; }
        dir="$(cache_dir)"
        [[ -d "$dir" ]] || { echo "build_cache: no cache at $dir" >&2; exit 1; }
        ccache --cleanup >/dev/null   # trim to max_size before packing
        mkdir -p "$shared"
        start=$SECONDS
        name="save-$(date -u +%Y%m%dT%H%M%SZ)-$$"
        mkdir "$shared/$name"
        # A new folder, named in "latest" only once it is whole: a restore running meanwhile reads the previous save.
        tar -cf - -C "$dir" --exclude='./tmp' --exclude='*.lock' . | split -b "$part_size" -d -a 3 - "$shared/$name/ccache.tar."
        echo "$name" > "$shared/latest.tmp"
        mv -f "$shared/latest.tmp" "$shared/latest"
        # Older saves go, except the one just written (another container's save may finish later: the last one wins).
        for old in "$shared"/save-*; do
            [[ "$old" == "$shared/$name" ]] || rm -rf "$old"
        done
        echo "build_cache: saved $(du -sh "$shared/$name" | cut -f1) to $shared/$name in $((SECONDS - start)) s"
        ;;
    stats)
        ccache --show-stats
        ;;
    *)
        echo "usage: $0 restore|save|stats" >&2
        exit 2
        ;;
esac
