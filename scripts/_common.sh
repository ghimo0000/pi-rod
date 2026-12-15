# Shared parts of the pi-rod scripts. Include with: source "$(dirname "$0")/_common.sh"
# The repository: the one rod set for a lane, else the current one, also when called from a lane's clone.
root=${ROD_ROOT:-$(git rev-parse --show-toplevel 2>/dev/null || pwd)}
root=${root%%/tmp/pi-rod/lanes/*}
workdir=${ROD_DIR:-$root/tmp/pi-rod}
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
# (AGENTS.md, CLAUDE.md, …); the executor prompt and the counter come from the skill.
pi_args() {
  args=()
  [ -n "${PI_AGENT_DIR:-}" ] && args+=(--agent-dir "$PI_AGENT_DIR")
  args+=(--no-skills --no-extensions --no-context-files
         --model "$PI_MODEL" --thinking "$PI_THINKING"
         --append-system-prompt "$skill/pi/executor-prompt.md"
         -e "$skill/pi/meter.ts")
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
