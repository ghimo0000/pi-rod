#!/bin/bash
# Injects a message into a stopped lane's session and resumes it, waiting for the end of the turn.
# usage: reply.sh <lane> <message-file>
#   - the message starts with "REPLY Hn" or with "CORRECTION"
#   - one message can answer several requests: every line starting with "REPLY Hn" marks Hn as answered
set -u
source "$(dirname "$0")/_common.sh"
lane=$1; msg=$2

if lane_alive "$lane"; then
  echo "ERROR: lane $lane is still running: wait for its turn to end." >&2; exit 2
fi
if ! ls "$workdir/sessions/"*"_$lane.jsonl" >/dev/null 2>&1; then
  echo "ERROR: no session for lane $lane in $workdir/sessions." >&2; exit 2
fi
mkdir -p "$workdir/help/$lane"
grep -oE '^REPLY H[0-9]+' "$msg" | grep -oE 'H[0-9]+' >> "$workdir/help/$lane/.answered"

run_pi "$lane" "RESUME : $(head -1 "$msg")" "$(cat "$msg")"
