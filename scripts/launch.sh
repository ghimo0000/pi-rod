#!/bin/bash
# Starts a pi lane in -p mode with a named session and waits for the end of the turn.
# usage: launch.sh <lane> <brief-file> [common-file]
#   - the lane's first message is: common context + brief. A copy is kept in tmp/pi-rod/sent/<lane>.md
#   - system prompt: the skill's pi/executor-prompt.md + tmp/pi-rod/project.md (required)
#   - configuration: ~/.config/pi-rod/config.sh (PI_MODEL, PI_THINKING, PI_LIMIT, PI_AGENT_DIR)
set -u
source "$(dirname "$0")/_common.sh"
lane=$1; brief=$2; common=${3:-}

if lane_alive "$lane"; then
  echo "ERROR: lane $lane is already running." >&2; exit 2
fi
if ls "$workdir/sessions/"*"_$lane.jsonl" >/dev/null 2>&1; then
  echo "ERROR: lane $lane already has a session in $workdir/sessions. A new lane needs a new name (the next letter); to continue lane $lane use reply.sh." >&2
  exit 2
fi
message="${common:+$(cat "$common")

}$(cat "$brief")"
# copy of the first message: the lane can reread it from "$BRIEF" if pi has compacted the session
mkdir -p "$workdir/sent"
printf '%s\n' "$message" > "$workdir/sent/$lane.md"
run_pi "$lane" "START" "$message"
