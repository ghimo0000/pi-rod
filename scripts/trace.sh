#!/bin/bash
# What the lanes did, read from pi's session files (tmp/pi-rod/sessions/), which pi
# updates at every step. Prints one line per event and writes nothing:
#   HH:MM:SS <lane> ══ message received (brief, REPLY, CORRECTION)
#   HH:MM:SS <lane> [step] > command           « text written by the model
#   HH:MM:SS <lane> [step] ✗ failed command    -- compaction, turn aborted
# The step is the one in the lane's [counter] line.
# usage: trace.sh [-n lines] [-t] [lane...]
#   no lane: all lanes in time order   -n: only the last N lines   -t: also the model's reasoning
set -u
source "$(dirname "$0")/_common.sh"
last=0; thinking=0
while getopts "n:t" opt; do
  case $opt in
    n) last=$OPTARG ;;
    t) thinking=1 ;;
    *) echo "usage: trace.sh [-n lines] [-t] [lane...]" >&2; exit 2 ;;
  esac
done
shift $((OPTIND - 1))
ls "$workdir"/sessions/*.jsonl >/dev/null 2>&1 || { echo "no sessions in $workdir/sessions"; exit 0; }

node - "$workdir/sessions" "$last" "$thinking" "$@" <<'EOF'
const fs = require("fs"), path = require("path");
const [dir, last, thinking, ...lanes] = process.argv.slice(2);
const line = (s, max = 200) => {
  s = String(s ?? "").replace(/\s+/g, " ").trim();
  return s.length > max ? s.slice(0, max - 1) + "…" : s;
};
const texts = (content) =>
  typeof content === "string" ? content
    : (content ?? []).filter((p) => p.type === "text").map((p) => p.text).join("\n");
const time = (ts) => new Date(ts).toTimeString().slice(0, 8);

function call(c) {
  const a = c.arguments ?? {};
  switch (c.name) {
    case "bash": return `bash: ${line(a.command)}`;
    case "read": return `read: ${a.path}${a.offset ? ` :${a.offset}` : ""}${a.limit ? `+${a.limit}` : ""}`;
    case "edit": return `edit: ${a.path} (${(a.edits ?? []).length} edits)`;
    case "write": return `write: ${a.path} (${String(a.content ?? "").split("\n").length} lines)`;
    default: return `${c.name}: ${line(JSON.stringify(a))}`;
  }
}

function failure(m) {
  const rows = texts(m.content).replace(/\n\[counter\].*$/s, "").split("\n").map((r) => r.trim()).filter(Boolean);
  const exit = rows.length && rows[rows.length - 1].match(/exited with code (\d+)/);
  if (exit) {
    rows.pop();
    return `exit ${exit[1]}${rows.length ? ": " + line(rows[rows.length - 1], 160) : ""}`;
  }
  return line(rows[0] ?? m.toolName, 160);
}

const events = [];
for (const file of fs.readdirSync(dir).filter((f) => f.endsWith(".jsonl")).sort()) {
  let lane = null, step = 0;
  for (const raw of fs.readFileSync(path.join(dir, file), "utf8").split("\n")) {
    let e;
    try { e = JSON.parse(raw); } catch { continue; } // the last line may still be half written
    if (e.type === "session") { lane = e.id; continue; }
    if (!lane || (lanes.length && !lanes.includes(lane))) break;
    const out = (mark, text, s = step) =>
      events.push({ ts: e.timestamp, text: `${time(e.timestamp)} ${lane} ${s ? `[${s}] ` : ""}${mark} ${text}` });
    if (e.type === "compaction") { out("--", `compaction (${e.tokensBefore} tokens before)`); continue; }
    if (e.type !== "message") continue;
    const m = e.message;
    if (m.role === "user") { step = 0; out("══", line(texts(m.content).split("\n").find((r) => r.trim()), 120)); }
    else if (m.role === "assistant") {
      step += 1;
      for (const p of m.content ?? []) {
        if (p.type === "thinking" && thinking === "1" && p.thinking?.trim()) out("…", line(p.thinking));
        if (p.type === "text" && p.text.trim()) out("«", line(p.text));
        if (p.type === "toolCall") out(">", call(p));
      }
      if (m.stopReason === "aborted" || m.stopReason === "error")
        out("--", `turn ${m.stopReason}${m.errorMessage ? ": " + line(m.errorMessage, 160) : ""}`);
    } else if (m.role === "toolResult" && m.isError) out("✗", failure(m));
  }
}
events.sort((a, b) => (a.ts < b.ts ? -1 : a.ts > b.ts ? 1 : 0));
const shown = Number(last) > 0 ? events.slice(-Number(last)) : events;
console.log(shown.map((e) => e.text).join("\n") || "no events");
EOF
