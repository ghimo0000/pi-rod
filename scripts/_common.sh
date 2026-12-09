# Shared parts of the pi-rod scripts. Include with: source "$(dirname "$0")/_common.sh"
root=$(git rev-parse --show-toplevel 2>/dev/null || pwd)
workdir=${PI_ROD_DIR:-$root/tmp/pi-rod}
skill=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)

# Local configuration, outside the skill (see README and config.example.sh).
# Variables already set in the environment take precedence.
config=${PI_ROD_CONFIG:-$HOME/.config/pi-rod/config.sh}
# shellcheck disable=SC1090
[ -f "$config" ] && source "$config"
PI_THINKING=${PI_THINKING:-high}
PI_LIMIT=${PI_LIMIT:-45}

require_model() {
  if [ -z "${PI_MODEL:-}" ]; then
    echo "ERROR: PI_MODEL is not set. Create $config from $skill/config.example.sh (see README)." >&2
    exit 2
  fi
}

# pi arguments shared by every call: no skills, extensions or repo context files
# (AGENTS.md, CLAUDE.md); the executor prompt and the counter come from the skill.
pi_args() {
  args=()
  [ -n "${PI_AGENT_DIR:-}" ] && args+=(--agent-dir "$PI_AGENT_DIR")
  args+=(--no-skills --no-extensions --no-context-files
         --model "$PI_MODEL" --thinking "$PI_THINKING"
         --append-system-prompt "$skill/executor-prompt.md"
         -e "$skill/extensions/counter.ts")
}

# pi renames its own process to "pi", so its arguments can't be seen with pgrep -f.
# A lane's state is read from the pid file that run_pi writes at startup.
lane_alive() {
  local f="$workdir/pid/$1"
  [ -f "$f" ] && kill -0 "$(cat "$f")" 2>/dev/null
}

lanes_alive() {
  local f
  for f in "$workdir"/pid/*; do
    [ -e "$f" ] && lane_alive "$(basename "$f")" && basename "$f"
  done
}

# watchdog <pid> <seconds> <log-file>: if the process is still alive when time runs out, stops it and notes it in the log.
# Prints the watchdog's pid, to be stopped with stop_watchdog when the process ends on its own.
watchdog() {
  ( sleep "$2" & s=$!; trap 'kill $s 2>/dev/null; exit 0' TERM; wait $s
    if kill -0 "$1" 2>/dev/null; then
      echo "=== TIME LIMIT EXCEEDED ($2 s): process stopped ===" >> "$3"
      kill "$1"
    fi ) >/dev/null 2>&1 &
  echo $!
}
stop_watchdog() { kill "$1" 2>/dev/null; wait "$1" 2>/dev/null; }

# run_pi <lane> <log-label> <message>
# Starts or resumes the lane's session and waits for the end of the turn (at most PI_LIMIT minutes).
run_pi() {
  local lane=$1 label=$2 message=$3 log status pid dog
  require_model
  if [ ! -f "$workdir/project.md" ]; then
    echo "ERROR: $workdir/project.md is missing (project notes for pi, see SKILL.md §1)." >&2
    return 2
  fi
  mkdir -p "$workdir/log" "$workdir/sessions" "$workdir/pid" "$workdir/sent" "$workdir/help/$lane"
  log="$workdir/log/$lane.log"
  # variables the lane uses to ask for help and to reread the brief (see executor-prompt.md)
  export PI_ROD_HELP="$workdir/help/$lane" ASK="$skill/scripts/ask.sh" BRIEF="$workdir/sent/$lane.md"
  # for the counter (extensions/counter.ts): start of the turn and limit in minutes
  export PI_ROD_START=$(date +%s) PI_LIMIT
  cd "$root" || return 1
  pi_args
  echo "=== $label $(date '+%F %T') ===" >> "$log"
  pi "${args[@]}" --append-system-prompt "$workdir/project.md" \
     -p --session-dir "$workdir/sessions" --session-id "$lane" \
     -- "$message" >> "$log" 2>&1 < /dev/null &
  pid=$!
  echo "$pid" > "$workdir/pid/$lane"
  dog=$(watchdog "$pid" $(( PI_LIMIT * 60 )) "$log")
  wait "$pid"; status=$?
  stop_watchdog "$dog"
  rm -f "$workdir/pid/$lane"
  echo "=== EXIT $status $(date '+%F %T') ===" >> "$log"
  return $status
}
