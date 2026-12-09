#!/bin/bash
# Event-driven wait: exits on the first new help request or the first lane that stops,
# then prints the status.sh overview. Run it in the background: its completion notice is the event.
# usage: wait.sh [timeout-seconds=1800]
# Each help request is notified only once: if it comes from a lane that is still running,
# wait.sh can be restarted to wait for the end of that lane's turn without exiting again at once.
set -u
source "$(dirname "$0")/_common.sh"
limit=${1:-1800}; t=0

new_requests() {
  local f id d
  for f in "$workdir"/help/*/H*.md; do
    [ -e "$f" ] || continue
    id=$(basename "$f" .md); d=$(dirname "$f")
    grep -qx "$id" "$d/.answered" "$d/.notified" 2>/dev/null || echo "$f"
  done
}
mark_notified() {
  local f
  for f in $1; do basename "$f" .md >> "$(dirname "$f")/.notified"; done
}
finish() { echo "$1"; echo; "$(dirname "$0")/status.sh" 6; exit 0; }

# the lanes start together with this script: wait for their pid files to appear
waited=0
while [ -z "$(lanes_alive)" ] && [ $waited -lt 15 ]; do sleep 1; waited=$((waited + 1)); done
started=$(lanes_alive | tr '\n' ' ')
[ -z "$started" ] && [ -z "$(new_requests)" ] && finish "NO LANES RUNNING"

while [ $t -lt "$limit" ]; do
  r=$(new_requests)
  if [ -n "$r" ]; then mark_notified "$r"; finish "HELP: $(echo $r)"; fi
  stopped=""
  for lane in $started; do lane_alive "$lane" || stopped="$stopped $lane"; done
  [ -n "$stopped" ] && finish "LANE STOPPED:$stopped"
  sleep 10; t=$((t + 10))
done
finish "TIMEOUT ${limit}s — still running: $(lanes_alive | tr '\n' ' ')"
