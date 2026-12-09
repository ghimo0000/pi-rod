#!/bin/bash
# Checks that pi and the configured model respond. Prints OK or the error.
# usage: check-model.sh [max-seconds=90]
set -u
source "$(dirname "$0")/_common.sh"
require_model
command -v pi >/dev/null || { echo "ERROR: pi is not installed or not in the PATH." >&2; exit 2; }
limit=${1:-90}
out=$(mktemp); trap 'rm -f "$out"' EXIT
pi_args
pi "${args[@]}" -p --no-session "Reply with the word OK and nothing else." > "$out" 2>&1 < /dev/null &
pid=$!
dog=$(watchdog "$pid" "$limit" "$out")
wait "$pid"; status=$?
stop_watchdog "$dog"
echo "model: $PI_MODEL · thinking: $PI_THINKING · pi $(pi --version 2>/dev/null)"
if [ "$status" -eq 0 ] && grep -q 'OK' "$out"; then
  echo "OK"
else
  echo "ERROR (exit $status):"; tail -5 "$out"; exit 1
fi
