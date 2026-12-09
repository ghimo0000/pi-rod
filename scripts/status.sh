#!/bin/bash
# Compact overview of all lanes: running or stopped, status declared in the last report,
# help requests, tail of the log.
# usage: status.sh [log-lines=8]
set -u
source "$(dirname "$0")/_common.sh"
lines=${1:-8}
for log in "$workdir"/log/*.log; do
  [ -e "$log" ] || { echo "no lanes"; exit 0; }
  lane=$(basename "$log" .log)
  if lane_alive "$lane"; then
    st="RUNNING"
  else
    st="stopped ($(grep -o 'EXIT [0-9]*' "$log" | tail -1))"
  fi
  # status declared in the report of the last turn, i.e. after the last START or RESUME line
  declared=$(awk '/^=== (START|RESUME)/{s=""} /^\**Status:/{s=$0} END{print s}' "$log" | sed -E 's/^\**Status:\** *//')
  echo "### $lane — $st — report: ${declared:-not written yet}"
  for f in "$workdir/help/$lane"/H*.md; do
    [ -e "$f" ] || continue
    id=$(basename "$f" .md)
    if grep -qx "$id" "$workdir/help/$lane/.answered" 2>/dev/null; then
      echo "  $id answered"
    else
      echo "  $id PENDING: $f"
    fi
  done
  tail -n "$lines" "$log" | sed 's/^/  | /'
done
