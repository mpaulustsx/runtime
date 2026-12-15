#!/bin/sh
# memory_limit.sh <kilobytes> <command> [arguments...]
# Runs the command with its virtual memory limited (ulimit -v), so that a
# test can catch memory that grows without bound.
limit="$1"
shift
ulimit -v "$limit" || exit 1
exec "$@"
