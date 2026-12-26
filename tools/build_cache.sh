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
part_size="${BUILD_CACHE_PART_SIZE:-400M}"
# ccache's maximum: a full Release build's cache is about 4.5 GB (D-290); a larger cache only keeps other branches'
# objects, and a save is as large as the cache (ccache's files are compressed already). 13 GB saves came from 12G.
max_size="${BUILD_CACHE_MAX_SIZE:-6G}"
# The most the shared folder's saves may hold together, in GB: a save that would take them over it is not made (the
# project's files have a 50 GB limit, and other threads' files share it).
budget_gb="${BUILD_CACHE_BUDGET_GB:-25}"
# A folder without "complete" whose newest file is older than this, in minutes, is a save that died: a save in
# progress writes a part every few seconds, and touches its folder before reading its parts back.
abandoned_minutes=30
# How long a save waits for the mount to finish uploading its parts, in seconds (BUILD_CACHE_UPLOAD_WAIT).
upload_wait="${BUILD_CACHE_UPLOAD_WAIT:-900}"
# The complete saves kept: the newest (the one "restore" reads) and the one before (a restore may still be reading it).
keep_complete=2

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

# Size in whole MB (rounded up) of a file or folder.
size_mb() { du -smD "$1" | cut -f1; }  # -D: a symlinked folder is measured whole

# The MB the saves in progress have reserved (their cache's size, in "reserved") and not yet written.
unwritten_reservations_mb() {
    local old reserved total=0
    for old in "$shared"/save-*; do
        [[ -d "$old" && ! -f "$old/complete" && -f "$old/reserved" ]] || continue
        reserved="$(cat "$old/reserved" 2>/dev/null)"
        [[ "$reserved" =~ ^[0-9]+$ ]] || continue
        (( reserved > $(size_mb "$old") )) && total=$(( total + reserved - $(size_mb "$old") ))
    done
    echo "$total"
}

# Deletes the older complete saves (all but the newest $keep_complete and the one "latest" names) and the saves that
# died ($abandoned_minutes without a write and no "complete"). There is no lock (the shared folder is a network mount):
# a save in progress keeps writing and so is never taken for a dead one, and a running restore reads a kept save.
prune() {
    local keep old
    keep=" $(cat "$shared/latest" 2>/dev/null) $(complete_saves | head -n "$keep_complete" | tr '\n' ' ') "
    for old in "$shared"/save-*; do
        [[ -d "$old" ]] || continue
        [[ "$keep" == *" $(basename "$old") "* ]] && continue
        if [[ -f "$old/complete" ]]; then
            rm -rf "$old"
        elif [[ -z "$(find "$old" -mmin "-$abandoned_minutes" -print -quit)" ]]; then
            echo "build_cache: deleting $(basename "$old"), a save that stopped before it was complete"
            rm -rf "$old"
        fi
    done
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
        prune
        # The budget: what the shared folder holds now and this cache must fit in it, or nothing is written (a write
        # that doesn't fit in a full store can look written and not be kept).
        need_mb=$(( $(size_mb "$dir") + $(size_mb "$shared") ))
        if (( need_mb > budget_gb * 1024 )); then
            echo "build_cache: not saved: the saves would hold $((need_mb / 1024)) GB, over the ${budget_gb} GB budget" \
                 "(BUILD_CACHE_BUDGET_GB); the previous save stays" >&2
            exit 1
        fi
        start=$SECONDS
        name="save-$(date -u +%Y%m%dT%H%M%SZ)-$$"
        mkdir "$shared/$name"
        sums="$(mktemp)"
        written="$(mktemp)"
        # Whatever stops this save before it is complete (a write refused, a part that doesn't read back), its folder goes.
        trap 'rm -f "$sums" "$written"; [[ -f "$shared/$name/complete" ]] || rm -rf "$shared/${name:?}"' EXIT
        # The budget: what the shared folder holds and what every save in progress has reserved, this one's included,
        # must fit in it, or nothing is written (a write that doesn't fit in a full store can look written and not be
        # kept). The reservation is written before the check, so of two saves at once at least the later one counts
        # the other's; both may withdraw, never both go over.
        size_mb "$dir" > "$shared/$name/reserved"
        need_mb=$(( $(size_mb "$shared") + $(unwritten_reservations_mb) ))
        if (( need_mb > budget_gb * 1024 )); then
            echo "build_cache: not saved: the saves would hold $((need_mb / 1024)) GB, over the ${budget_gb} GB budget" \
                 "(BUILD_CACHE_BUDGET_GB); the previous save stays" >&2
            exit 1
        fi
        # A new folder, named in "latest" only once it is whole (its file "complete"): a restore running meanwhile reads
        # the previous save, which this save keeps. Each part's checksum is taken from the stream as it is written, and
        # its modification time noted as it is closed.
        tar -cf - -C "$dir" --exclude='./tmp' --exclude='*.lock' . |
            SUMS="$sums" WRITTEN="$written" split -b "$part_size" -d -a 3 \
                --filter='tee "$FILE" | sha256sum | sed "s|-\$|$(basename "$FILE")|" >> "$SUMS";
                          printf "%s\t%s\n" "$(basename "$FILE")" "$(stat -c %y "$FILE")" >> "$WRITTEN"' \
                - "$shared/$name/ccache.tar."
        # Read every part back before marking the save complete: a part the store didn't keep whole fails here.
        touch "$shared/$name"
        if ! (cd "$shared/$name" && sha256sum --quiet -c "$sums") ||
           [[ "$(ls "$shared/$name"/ccache.tar.* | wc -l)" -ne "$(wc -l < "$sums")" ]]; then
            echo "build_cache: not saved: the parts written to $shared/$name did not read back whole" >&2
            exit 1
        fi
        # The shared folder (an rclone mount) uploads a closed file in the background, and the read-back above may read
        # its local copy. Once a part is uploaded, its modification time becomes the store's: a save waits for every
        # part's time to change before it is complete (a part the store doesn't keep never changes), touching its folder
        # meanwhile so that no other save takes it for a dead one. Another file system writes in place: nothing to wait for.
        deadline=$((SECONDS + upload_wait))
        while [[ "$(findmnt -n -o FSTYPE --target "$shared" 2>/dev/null)" == fuse.rclone ]]; do
            pending=0
            # A part's name and time are tab-separated; a part that can't be read counts as not uploaded.
            while IFS=$'\t' read -r part when; do
                now="$(stat -c %y "$shared/$name/$part" 2>/dev/null)" || now=""
                # Uploaded: the time changed, or it already had the store's precision (whole microseconds) when it was
                # noted, an upload that finished before the note (a local time ends in 000 ns one time in a thousand).
                if [[ -z "$now" ]] || [[ "$now" == "$when" && ! "$when" =~ \.[0-9]{6}000\  ]]; then
                    pending=$((pending + 1))
                fi
            done < "$written"
            (( pending == 0 )) && break
            if (( SECONDS > deadline )); then
                echo "build_cache: not saved: $pending parts were not uploaded within $upload_wait s" >&2
                exit 1
            fi
            touch "$shared/$name"
            sleep 5
        done
        touch "$shared/$name/complete"
        # Published through a temporary file of its own, so two saves at once never move each other's.
        echo "$name" > "$shared/latest.$name"
        mv -f "$shared/latest.$name" "$shared/latest"
        prune
        echo "build_cache: saved $(du -sh "$shared/$name" | cut -f1) to $shared/$name in $((SECONDS - start)) s" \
             "(the saves hold $(du -sh "$shared" | cut -f1))"
        ;;
    stats)
        ccache --show-stats
        ;;
    *)
        echo "usage: $0 restore|save|stats" >&2
        exit 2
        ;;
esac
