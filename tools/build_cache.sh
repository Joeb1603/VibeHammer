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

# The complete saves' folder names, newest first; nothing (and success) when there are none.
complete_saves() {
    local marker
    for marker in "$shared"/save-*/complete; do
        [[ -f "$marker" ]] && basename "$(dirname "$marker")"
    done | sort -r
    return 0
}

case "${1:-}" in
    restore)
        ensure_ccache
        saved=""
        [[ -f "$shared/latest" ]] && saved="$shared/$(cat "$shared/latest")"
        # Should "latest" name a folder that is gone, the newest complete save is read instead.
        if [[ -z "$saved" || ! -f "$saved/complete" ]]; then
            newest="$(complete_saves | head -n 1)"
            saved="${newest:+$shared/$newest}"
        fi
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
        # The maximum is set here too: a container whose ccache came from its setup script (no 'restore') has ccache's
        # default maximum, and the cleanup would trim the cache to it before packing.
        ccache --max-size "$max_size" >/dev/null
        ccache --cleanup >/dev/null   # trim to max_size before packing
        mkdir -p "$shared"
        start=$SECONDS
        name="save-$(date -u +%Y%m%dT%H%M%SZ)-$$"
        mkdir "$shared/$name"
        # A new folder, named in "latest" only once it is whole (its file "complete"): a restore running meanwhile reads
        # the previous save, which this save keeps.
        tar -cf - -C "$dir" --exclude='./tmp' --exclude='*.lock' . | split -b "$part_size" -d -a 3 - "$shared/$name/ccache.tar."
        touch "$shared/$name/complete"
        # Published through a temporary file of its own, so two saves at once never move each other's.
        echo "$name" > "$shared/latest.$name"
        mv -f "$shared/latest.$name" "$shared/latest"
        # Cleanup without a lock (the shared folder is a network mount): the three newest complete saves stay, so another
        # container's save that finished meanwhile, and the one a running restore may be reading, are kept; so does the
        # one "latest" names now. A folder without "complete" is a save in progress: it stays unless it is over six hours
        # old (its save died).
        keep=" $(cat "$shared/latest" 2>/dev/null) "
        keep+="$(complete_saves | head -n 3 | tr '\n' ' ')"
        for old in "$shared"/save-*; do
            [[ -d "$old" ]] || continue
            [[ "$keep" == *" $(basename "$old") "* ]] && continue
            if [[ -f "$old/complete" ]] || [[ -n "$(find "$old" -maxdepth 0 -mmin +360)" ]]; then
                rm -rf "$old"
            fi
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
