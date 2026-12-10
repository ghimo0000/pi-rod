#!/bin/bash
# Run by the pi lane to send a request to the supervisor. The text comes from stdin:
#   "$ASK" <<'END'
#   Step: …
#   Question: …
#   Evidence: …
#   Meanwhile: STOPPING or PROCEEDING ASSUMING …
#   END
# Numbers the requests itself (H1, H2, …) and writes them atomically to the lane's mailbox.
set -u
mailbox=${PI_ROD_HELP:-}
if [ -z "$mailbox" ]; then
  echo "ERROR: PI_ROD_HELP is not set. This command only works inside a lane started by launch.sh." >&2
  exit 2
fi
mkdir -p "$mailbox"
text=$(cat)
if [ -z "${text//[[:space:]]/}" ]; then
  echo "Empty request: not sent. Run the command again, writing the Step, Question, Evidence and Meanwhile lines." >&2
  exit 1
fi
n=1
while [ -e "$mailbox/H$n.md" ] || [ -e "$mailbox/H$n.tmp" ]; do n=$((n + 1)); done
printf 'HELP H%s\n%s\n' "$n" "$text" > "$mailbox/H$n.tmp" && mv "$mailbox/H$n.tmp" "$mailbox/H$n.md"

echo "Request H${n} sent. The reply will arrive as a message starting with: REPLY H${n}"
if grep -qi 'stopping' <<<"$text"; then
  echo "You wrote STOPPING: make no further attempts on the blocked point. End the turn with the REPORT (Status: AWAITING REPLY)."
elif grep -qi 'proceeding' <<<"$text"; then
  echo "Complete the work with the assumption you stated. In the REPORT write Status: AWAITING REPLY and list the assumption under: Assumptions made."
else
  echo "If you cannot complete the task without the reply, end the turn with the REPORT. Otherwise complete the work and list in the REPORT the assumption you carried on with. In both cases Status: AWAITING REPLY."
fi
