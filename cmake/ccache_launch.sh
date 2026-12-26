#!/bin/sh
# The compiler launcher of cmake/Ccache.cmake: "ccache_launch.sh <ccache> <compiler> <args...>". A precompiled header
# (an output named *.gch) is compiled without ccache: GCC checks the headers a .gch saw as "#pragma once" against their
# modification times, so a .gch from the cache, written where those files had other times (another container, another
# checkout), includes each of them a second time in every file that reads it ("redefinition of ..."; 2026-12-26, D-290).
ccache="$1"
shift
for arg in "$@"; do
    case "$arg" in
        *.gch) exec "$@" ;;
    esac
done
exec "$ccache" "$@"
